#include "FontManager.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <ranges>
#include <system_error>
#include <vector>

#include "Config.h"
#include "SwfFontReader.h"
#include "imgui_internal.h"

#define ICON_MIN_FA 0xe005
#define ICON_MAX_FA 0xf8ff

namespace {
    constexpr ImWchar TURKISH_GLYPH_RANGES[] = {
        0x011E, 0x011F,  // G with breve
        0x0130, 0x0131,  // Dotted and dotless I
        0x015E, 0x015F,  // S with cedilla
        0,
    };
    constexpr ImWchar POLISH_GLYPH_RANGES[] = {
        0x00D3, 0x00D3,  // O-acute (caps)
        0x00F3, 0x00F3,  // O-acute (small)
        0x0104, 0x0107,  // A-ogonek (caps/small), C-acute (caps/small)
        0x0118, 0x0119,  // E-ogonek (caps/small)
        0x0141, 0x0144,  // L-stroke (caps/small), N-acute (caps/small)
        0x015A, 0x015B,  // S-acute (caps/small)
        0x0179, 0x017C,  // Z-acute (caps/small), Z-dot (caps/small)
        0,
    };

    // Added on top of ImGui's Japanese table (about 2,900 ideographs) so that every CJK ideograph the font
    // provides can be shown, plus the General Punctuation block (ellipsis, dashes, ...).
    constexpr ImWchar JAPANESE_EXTRA_GLYPH_RANGES[] = {
        0x2000, 0x206F,  // General Punctuation
        0x4E00, 0x9FFF,  // CJK Unified Ideographs
        0,
    };

    constexpr auto FONT_DIRECTORY = "Data/SKSE/Plugins/Fonts";

    // The full CJK ideograph range needs a wide, non power-of-two atlas without oversampling to stay within
    // the maximum texture size.
    bool UsesWideCjkAtlas() { return Config::EnableChinese || Config::EnableJapanese; }

    std::string NormalizeFontName(std::string name) {
        std::ranges::transform(name, name.begin(),
                               [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return name;
    }

    bool IsSupportedFont(const std::filesystem::path& path) {
        const auto extension = NormalizeFontName(path.extension().string());
        return extension == ".ttf" || extension == ".otf";
    }

    bool IsFontAwesome(const std::string& name) {
        const auto normalizedName = NormalizeFontName(std::filesystem::path(name).filename().string());
        return normalizedName == "fa-solid-900.ttf" || normalizedName == "fa-regular-400.ttf" ||
               normalizedName == "fa-brands-400.ttf";
    }

    bool IsValidFontSize(float size) {
        return size >= 1.0f && size < static_cast<float>(std::numeric_limits<int>::max());
    }

    float GetFontSize(const std::filesystem::path& fontPath, float fallback) {
        auto configPath = std::filesystem::path(FONT_DIRECTORY) / fontPath.filename();
        configPath.replace_extension(".json");
        if (!std::filesystem::exists(configPath)) {
            return fallback;
        }

        try {
            std::ifstream stream(configPath);
            const auto config = nlohmann::json::parse(stream);

            const char* sizeName = "fontSize";

            if (sizeName && config.contains(sizeName) && config[sizeName].is_number()) {
                const auto configuredSize = config[sizeName].get<float>();
                if (IsValidFontSize(configuredSize)) {
                    return configuredSize;
                }
                SKSE::log::warn("FontLoader: Invalid font size {} in '{}'. Using {}.", configuredSize,
                                configPath.string(), fallback);
            }
        } catch (const std::exception& exception) {
            SKSE::log::warn("FontLoader: Could not read '{}': {}", configPath.string(), exception.what());
        }

        return fallback;
    }

    void RegisterFont(FontContainer& container, const std::filesystem::path& path, ImFont* font) {
        if (!font) {
            return;
        }

        container.fonts[NormalizeFontName(path.filename().string())] = font;
        container.fonts[NormalizeFontName(path.stem().string())] = font;
        if (!IsFontAwesome(path.filename().string())) {
            container.textFontNames.push_back(path.filename().string());
        }
    }

    ImFont* AddEmbeddedFontData(ImFontAtlas& atlas, const std::vector<std::uint8_t>& trueTypeData,
                                const std::string& fontName, float size, const ImFontConfig* fontConfig,
                                const ImWchar* glyphRanges) {
        if (trueTypeData.empty() || trueTypeData.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            return nullptr;
        }

        const auto memory = ImGui::MemAlloc(trueTypeData.size());
        if (!memory) {
            SKSE::log::error("FontLoader: Could not allocate {} bytes for embedded font '{}'.", trueTypeData.size(),
                             fontName);
            return nullptr;
        }
        std::memcpy(memory, trueTypeData.data(), trueTypeData.size());

        ImFontConfig ownedConfig = fontConfig ? *fontConfig : ImFontConfig();
        ownedConfig.FontDataOwnedByAtlas = true;
        std::snprintf(ownedConfig.Name, sizeof(ownedConfig.Name), "%s", fontName.c_str());
        return atlas.AddFontFromMemoryTTF(memory, static_cast<int>(trueTypeData.size()), size, &ownedConfig, glyphRanges);
    }

    ImFont* AddEmbeddedFont(ImFontAtlas& atlas, const SwfFontReader::FontData& fontData, float size,
                            const ImFontConfig* fontConfig, const ImWchar* glyphRanges) {
        return AddEmbeddedFontData(atlas, fontData.trueTypeData, fontData.name, size, fontConfig, glyphRanges);
    }

    bool IsSupplementalGlyphLanguageEnabled(SwfFontReader::SupplementalGlyphLanguage language) {
        switch (language) {
            case SwfFontReader::SupplementalGlyphLanguage::Chinese:
                return Config::EnableChinese;
            case SwfFontReader::SupplementalGlyphLanguage::Japanese:
                return Config::EnableJapanese;
            case SwfFontReader::SupplementalGlyphLanguage::Configured:
                // The requested glyph ranges already reflect the enabled languages.
                return true;
            case SwfFontReader::SupplementalGlyphLanguage::None:
            default:
                return false;
        }
    }

    // ImGui sizes a face so that its line extent (ascent - descent) equals the requested size. The base Futura
    // face and a supplemental Japanese face have different line extents, so the same size draws them at
    // different em sizes. Scaling the supplemental face by the ratio of the extents gives both faces the same
    // em size, as in the game's own UI. Returns 1.0 when no adjustment applies.
    float GetSupplementalSizeScale(const SwfFontReader::FontData& fontData) {
        constexpr float MIN_SCALE = 0.5f;
        constexpr float MAX_SCALE = 2.0f;

        if (!fontData.matchSupplementalEmSize) {
            return 1.0f;
        }
        if (fontData.lineExtent <= 0 || fontData.supplementalLineExtent <= 0) {
            SKSE::log::warn("FontLoader: Missing line extent for '{}' (base {}, supplemental {}); not scaling '{}'.",
                            fontData.name, fontData.lineExtent, fontData.supplementalLineExtent,
                            fontData.supplementalName);
            return 1.0f;
        }

        const auto scale =
            static_cast<float>(fontData.supplementalLineExtent) / static_cast<float>(fontData.lineExtent);
        if (scale < MIN_SCALE || scale > MAX_SCALE) {
            SKSE::log::warn("FontLoader: Supplemental scale {} for '{}' is out of range; not scaling '{}'.", scale,
                            fontData.name, fontData.supplementalName);
            return 1.0f;
        }
        return scale;
    }

    ImFont* AddEmbeddedCompositeFont(ImFontAtlas& atlas, const SwfFontReader::FontData& fontData, float size,
                                     const ImFontConfig* fontConfig, const ImWchar* glyphRanges) {
        const auto font = AddEmbeddedFont(atlas, fontData, size, fontConfig, glyphRanges);
        if (!font || fontData.supplementalTrueTypeData.empty() ||
            !IsSupplementalGlyphLanguageEnabled(fontData.supplementalLanguage)) {
            return font;
        }

        ImFontConfig mergeConfig = fontConfig ? *fontConfig : ImFontConfig();
        mergeConfig.MergeMode = true;
        mergeConfig.PixelSnapH = true;
        const auto mergedFont =
            AddEmbeddedFontData(atlas, fontData.supplementalTrueTypeData, fontData.supplementalName,
                                size * GetSupplementalSizeScale(fontData), &mergeConfig, glyphRanges);
        if (!mergedFont) {
            SKSE::log::warn("FontLoader: Could not merge localized face '{}' into '{}'.", fontData.supplementalName,
                            fontData.name);
        }
        return font;
    }

    void RegisterEmbeddedFont(FontContainer& container, const SwfFontReader::FontData& fontData, ImFont* font) {
        if (!font) {
            return;
        }

        container.fonts.try_emplace(NormalizeFontName(fontData.name), font);
        for (const auto& alias : fontData.aliases) {
            container.fonts.try_emplace(NormalizeFontName(alias), font);
        }
        container.textFontNames.push_back(fontData.name);
    }

    bool EmbeddedFontMatches(const SwfFontReader::FontData& fontData, const std::string& normalizedName) {
        if (NormalizeFontName(fontData.name) == normalizedName) {
            return true;
        }
        return std::ranges::any_of(
            fontData.aliases, [&](const std::string& alias) { return NormalizeFontName(alias) == normalizedName; });
    }
}

FontContainer FontManager::LoadFonts(ImFontAtlas& atlas, float size, int maxTextureSize) {
    auto result = FontContainer();
    if (!IsValidFontSize(size)) {
        SKSE::log::warn("FontLoader: Invalid font size {}.", size);
        return result;
    }

    SKSE::log::info("FontLoader: Begin loading process for font size {}.", size);

    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(atlas.GetGlyphRangesDefault());
    if (Config::EnableChinese) builder.AddRanges(atlas.GetGlyphRangesChineseFull());
    if (Config::EnableJapanese) {
        builder.AddRanges(atlas.GetGlyphRangesJapanese());
        builder.AddRanges(JAPANESE_EXTRA_GLYPH_RANGES);
    }
    if (Config::EnableKorean) builder.AddRanges(atlas.GetGlyphRangesKorean());
    if (Config::EnableCyrillic) builder.AddRanges(atlas.GetGlyphRangesCyrillic());
    if (Config::EnableThai) builder.AddRanges(atlas.GetGlyphRangesThai());
    if (Config::EnableTurkish) builder.AddRanges(TURKISH_GLYPH_RANGES);
    if (Config::EnablePolish) builder.AddRanges(POLISH_GLYPH_RANGES);
    if (Config::EnableVietnamese) builder.AddRanges(atlas.GetGlyphRangesVietnamese());

    ImVector<ImWchar> ranges;
    builder.BuildRanges(&ranges);
    result.glyphRanges.assign(ranges.begin(), ranges.end());

    ImFontConfig font_config;
    font_config.PixelSnapH = true;

    if (UsesWideCjkAtlas()) {
        font_config.OversampleH = 1;
        font_config.OversampleV = 1;
        atlas.Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
        atlas.TexDesiredWidth = maxTextureSize;
    }

    std::vector<std::filesystem::path> fontFiles;
    std::error_code error;
    for (std::filesystem::directory_iterator iterator(FONT_DIRECTORY, error), end; !error && iterator != end;
         iterator.increment(error)) {
        if (iterator->is_regular_file(error) && IsSupportedFont(iterator->path())) {
            fontFiles.push_back(iterator->path());
        }
    }
    std::ranges::sort(fontFiles);

    if (error) {
        SKSE::log::error("FontLoader: Could not enumerate '{}': {}", FONT_DIRECTORY, error.message());
    }

    const auto embeddedFonts = SwfFontReader::LoadMenuFonts();
    const auto primaryName = NormalizeFontName(Config::PrimaryFont);
    const auto primaryFile = std::ranges::find_if(
        fontFiles, [&](const auto& path) { return NormalizeFontName(path.filename().string()) == primaryName; });
    const auto primaryEmbedded = std::ranges::find_if(
        embeddedFonts, [&](const auto& fontData) { return EmbeddedFontMatches(fontData, primaryName); });
    const auto englishDefault =
        std::ranges::find_if(embeddedFonts, [](const auto& fontData) { return fontData.isVanillaFallback; });

    const SwfFontReader::FontData* selectedEmbedded = nullptr;
    std::filesystem::path selectedFile;
    bool useBuiltInDefault = false;
    if (primaryFile != fontFiles.end()) {
        selectedFile = *primaryFile;
        result.defaultFontName = primaryFile->filename().string();
        result.defaultFont = GetFont(atlas, result.defaultFontName, GetFontSize(*primaryFile, size), &font_config,
                                     result.glyphRanges.data());
        RegisterFont(result, *primaryFile, result.defaultFont);
    } else if (primaryEmbedded != embeddedFonts.end()) {
        selectedEmbedded = &*primaryEmbedded;
        result.defaultFontName = primaryEmbedded->name;
        result.defaultFont =
            AddEmbeddedCompositeFont(atlas, *primaryEmbedded, size, &font_config, result.glyphRanges.data());
        RegisterEmbeddedFont(result, *primaryEmbedded, result.defaultFont);
    }

    if (!result.defaultFont) {
        if (englishDefault != embeddedFonts.end()) {
            SKSE::log::warn("Primary font '{}' failed to load. Falling back to '{}' from Interface\\{}.",
                            Config::PrimaryFont, englishDefault->name, englishDefault->sourceName);
            selectedEmbedded = &*englishDefault;
            selectedFile.clear();
            result.defaultFontName = englishDefault->name;
            result.defaultFont =
                AddEmbeddedFont(atlas, *englishDefault, size, &font_config, atlas.GetGlyphRangesDefault());
            RegisterEmbeddedFont(result, *englishDefault, result.defaultFont);
        } else {
            SKSE::log::error(
                "Primary font '{}' failed to load and no regular Futura Condensed face was found in "
                "Interface\\fonts_en.swf. Falling back to ImGui's built-in font.",
                Config::PrimaryFont);
            ImFontConfig builtInConfig = font_config;
            builtInConfig.SizePixels = size;
            result.defaultFontName = "ImGui Default";
            result.defaultFont = atlas.AddFontDefault(&builtInConfig);
            result.fonts[NormalizeFontName(result.defaultFontName)] = result.defaultFont;
            result.textFontNames.push_back(result.defaultFontName);
            selectedEmbedded = nullptr;
            selectedFile.clear();
            useBuiltInDefault = true;
        }
    }

    ImFontConfig merge_config;
    merge_config.MergeMode = true;
    merge_config.PixelSnapH = true;
    if (UsesWideCjkAtlas()) {
        merge_config.OversampleH = 1;
        merge_config.OversampleV = 1;
    }

    if (englishDefault != embeddedFonts.end() && selectedEmbedded != &*englishDefault) {
        AddEmbeddedFont(atlas, *englishDefault, size, &merge_config, atlas.GetGlyphRangesDefault());
    }

    static const ImWchar icons_ranges[] = {ICON_MIN_FA, ICON_MAX_FA, 0};
    GetFont(atlas, "fa-solid-900.ttf", GetFontSize("fa-solid-900.ttf", size), &merge_config, icons_ranges);
    GetFont(atlas, "fa-regular-400.ttf", GetFontSize("fa-regular-400.ttf", size), &merge_config, icons_ranges);
    GetFont(atlas, "fa-brands-400.ttf", GetFontSize("fa-brands-400.ttf", size), &merge_config, icons_ranges);

    auto loadSelectedBase = [&](float fontSize, const ImFontConfig* config, const ImWchar* ranges) -> ImFont* {
        if (selectedEmbedded) {
            return AddEmbeddedCompositeFont(atlas, *selectedEmbedded, fontSize, config, ranges);
        }
        if (!selectedFile.empty()) {
            return GetFont(atlas, selectedFile.filename().string(), GetFontSize(selectedFile, fontSize), config, ranges);
        }
        if (useBuiltInDefault) {
            ImFontConfig builtInConfig = config ? *config : ImFontConfig();
            builtInConfig.SizePixels = fontSize;
            return atlas.AddFontDefault(&builtInConfig);
        }
        return nullptr;
    };

    for (const auto& fontData : embeddedFonts) {
        if (result.fonts.contains(NormalizeFontName(fontData.name))) {
            continue;
        }
        const auto font =
            AddEmbeddedCompositeFont(atlas, fontData, size, &font_config, result.glyphRanges.data());
        RegisterEmbeddedFont(result, fontData, font);
        if (!font) {
            SKSE::log::warn("FontLoader: Embedded font '{}' from '{}' failed to load at size {}.", fontData.name,
                            fontData.sourceName, size);
        }
    }

    // Every custom font is also loaded as an independently selectable face.
    // Both its filename ("Example.ttf") and stem ("Example") are accepted.
    for (const auto& path : fontFiles) {
        const auto filename = path.filename().string();
        if (result.fonts.contains(NormalizeFontName(filename))) {
            continue;
        }

        ImFont* font = nullptr;
        if (IsFontAwesome(filename)) {
            // Icon fonts do not contain ordinary text. Start a new composite
            // face with the primary text font, then merge only this icon style.
            const auto configuredSize = GetFontSize(path, size);
            font = loadSelectedBase(configuredSize, &font_config, result.glyphRanges.data());
            if (font) {
                ImFontConfig namedMergeConfig;
                namedMergeConfig.MergeMode = true;
                namedMergeConfig.PixelSnapH = true;
                if (UsesWideCjkAtlas()) {
                    namedMergeConfig.OversampleH = 1;
                    namedMergeConfig.OversampleV = 1;
                }
                GetFont(atlas, filename, configuredSize, &namedMergeConfig, icons_ranges);
            }
        } else {
            font = GetFont(atlas, filename, GetFontSize(path, size), &font_config, result.glyphRanges.data());
        }
        RegisterFont(result, path, font);
        if (!font) {
            SKSE::log::warn("FontLoader: '{}' failed to load at size {}.", filename, size);
        }
    }

    std::ranges::sort(result.textFontNames);
    const auto uniqueName = std::ranges::unique(result.textFontNames);
    result.textFontNames.erase(uniqueName.begin(), uniqueName.end());
    SKSE::log::info("Font loading process for size {} completed.", size);
    return result;
}

FontContainer FontManager::LoadFallbackFonts(ImFontAtlas& atlas, std::vector<std::string> availableFontNames) {
    FontContainer result;
    result.usingFallbackAtlas = true;
    result.defaultFontName = "ImGui Default";
    result.defaultFont = atlas.AddFontDefault();
    result.fonts.emplace(NormalizeFontName(result.defaultFontName), result.defaultFont);
    result.textFontNames = std::move(availableFontNames);
    return result;
}

void FontManager::CleanFontStack() {
    auto ctx = ImGui::GetCurrentContext();
    while (ctx->FontStack.size() > 0) {
        ImGui::PopFont();
    }
}
void FontManager::CleanFont() {
    CleanFontStack();
    currentFont = Font::fontSizeDefault;
    currentFontName.clear();
}

void FontManager::RequestAtlasRebuild() { atlasRebuildRequested.store(true); }

bool FontManager::ConsumeAtlasRebuildRequest() { return atlasRebuildRequested.exchange(false); }

void FontManager::SetFont(Font font) {
    currentFont = font;
    ProcessFont();
}

void FontManager::SetFont(const std::string& name) {
    currentFontName = NormalizeFontName(std::filesystem::path(name).filename().string());
    ProcessFont();
}

void FontManager::ProcessFont() {
    auto& container = fontSizes["Default"];
    if (currentFontName.empty()) {
        if (container.defaultFont) {
            ImGui::PushFont(container.defaultFont);
        }
        return;
    }

    auto font = container.fonts.find(currentFontName);
    if (font == container.fonts.end()) {
        font = container.fonts.find(NormalizeFontName(std::filesystem::path(currentFontName).stem().string()));
    }
    if (font != container.fonts.end() && font->second) {
        ImGui::PushFont(font->second);
    } else if (container.usingFallbackAtlas && container.defaultFont) {
        ImGui::PushFont(container.defaultFont);
    } else {
        SKSE::log::warn("Font '{}' is not loaded for the selected size.", currentFontName);
    }
}

ImFont* FontManager::GetFont(ImFontAtlas& atlas, std::string name, float size, const ImFontConfig* font_cfg = NULL,
                             const ImWchar* glyph_ranges = NULL) {
    std::string path = "Data/SKSE/Plugins/Fonts/" + name;
    if (std::filesystem::exists(path)) {
        return atlas.AddFontFromFileTTF(path.c_str(), size, font_cfg, glyph_ranges);
    }
    return nullptr;
}
