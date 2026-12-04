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
                if (configuredSize > 0.0f) {
                    return configuredSize;
                }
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

    ImFont* AddEmbeddedFontData(ImGuiIO& io, const std::vector<std::uint8_t>& trueTypeData, const std::string& fontName,
                                float size, const ImFontConfig* fontConfig, const ImWchar* glyphRanges) {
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
        return io.Fonts->AddFontFromMemoryTTF(memory, static_cast<int>(trueTypeData.size()), size, &ownedConfig,
                                              glyphRanges);
    }

    ImFont* AddEmbeddedFont(ImGuiIO& io, const SwfFontReader::FontData& fontData, float size,
                            const ImFontConfig* fontConfig, const ImWchar* glyphRanges) {
        return AddEmbeddedFontData(io, fontData.trueTypeData, fontData.name, size, fontConfig, glyphRanges);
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

        if (fontData.supplementalLanguage != SwfFontReader::SupplementalGlyphLanguage::Japanese) {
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

    ImFont* AddEmbeddedCompositeFont(ImGuiIO& io, const SwfFontReader::FontData& fontData, float size,
                                     const ImFontConfig* fontConfig, const ImWchar* glyphRanges) {
        const auto font = AddEmbeddedFont(io, fontData, size, fontConfig, glyphRanges);
        if (!font || fontData.supplementalTrueTypeData.empty() ||
            !IsSupplementalGlyphLanguageEnabled(fontData.supplementalLanguage)) {
            return font;
        }

        ImFontConfig mergeConfig = fontConfig ? *fontConfig : ImFontConfig();
        mergeConfig.MergeMode = true;
        mergeConfig.PixelSnapH = true;
        const auto mergedFont =
            AddEmbeddedFontData(io, fontData.supplementalTrueTypeData, fontData.supplementalName,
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

FontContainer FontManager::LoadFonts(ImGuiIO& io, float size) {
    auto result = FontContainer();

    SKSE::log::info("FontLoader: Begin loading process for font size {}.", size);

    // Check if a glyph range has already been constructed for this font size.
    if (persistentGlyphRanges.find(size) == persistentGlyphRanges.end()) {
        SKSE::log::info("FontLoader: No cached glyph ranges for size {}. Building new ones...", size);

        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(io.Fonts->GetGlyphRangesDefault());  // Basic English

        if (Config::EnableChinese) builder.AddRanges(io.Fonts->GetGlyphRangesChineseFull());
        if (Config::EnableJapanese) {
            builder.AddRanges(io.Fonts->GetGlyphRangesJapanese());
            builder.AddRanges(JAPANESE_EXTRA_GLYPH_RANGES);
        }
        if (Config::EnableKorean) builder.AddRanges(io.Fonts->GetGlyphRangesKorean());
        if (Config::EnableCyrillic) builder.AddRanges(io.Fonts->GetGlyphRangesCyrillic());
        if (Config::EnableThai) builder.AddRanges(io.Fonts->GetGlyphRangesThai());
        if (Config::EnableTurkish) builder.AddRanges(TURKISH_GLYPH_RANGES);
        if (Config::EnablePolish) builder.AddRanges(POLISH_GLYPH_RANGES);
        if (Config::EnableVietnamese) builder.AddRanges(io.Fonts->GetGlyphRangesVietnamese());

        builder.BuildRanges(&persistentGlyphRanges[size]);

        SKSE::log::info("FontLoader: Glyph ranges for size {} successfully built and cached.", size);
    } else {
        SKSE::log::info("FontLoader: Using cached glyph ranges for size {}.", size);
    }

    // =========================================================================
    //                            Font loading section
    // =========================================================================

    ImFontConfig font_config;
    font_config.PixelSnapH = true;

    if (UsesWideCjkAtlas()) {
        font_config.OversampleH = 1;
        font_config.OversampleV = 1;
        io.Fonts->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
        io.Fonts->TexDesiredWidth = 16384;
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
        result.defaultFont = GetFont(io, result.defaultFontName, GetFontSize(*primaryFile, size), &font_config,
                                     persistentGlyphRanges.at(size).Data);
        RegisterFont(result, *primaryFile, result.defaultFont);
    } else if (primaryEmbedded != embeddedFonts.end()) {
        selectedEmbedded = &*primaryEmbedded;
        result.defaultFontName = primaryEmbedded->name;
        result.defaultFont =
            AddEmbeddedCompositeFont(io, *primaryEmbedded, size, &font_config, persistentGlyphRanges.at(size).Data);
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
                AddEmbeddedFont(io, *englishDefault, size, &font_config, io.Fonts->GetGlyphRangesDefault());
            RegisterEmbeddedFont(result, *englishDefault, result.defaultFont);
        } else {
            SKSE::log::error(
                "Primary font '{}' failed to load and no regular Futura Condensed face was found in "
                "Interface\\fonts_en.swf. Falling back to ImGui's built-in font.",
                Config::PrimaryFont);
            ImFontConfig builtInConfig = font_config;
            builtInConfig.SizePixels = size;
            result.defaultFontName = "ImGui Default";
            result.defaultFont = io.Fonts->AddFontDefault(&builtInConfig);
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
        AddEmbeddedFont(io, *englishDefault, size, &merge_config, io.Fonts->GetGlyphRangesDefault());
    }

    static const ImWchar icons_ranges[] = {ICON_MIN_FA, ICON_MAX_FA, 0};
    GetFont(io, "fa-solid-900.ttf", GetFontSize("fa-solid-900.ttf", size), &merge_config, icons_ranges);
    GetFont(io, "fa-regular-400.ttf", GetFontSize("fa-regular-400.ttf", size), &merge_config, icons_ranges);
    GetFont(io, "fa-brands-400.ttf", GetFontSize("fa-brands-400.ttf", size), &merge_config, icons_ranges);

    auto loadSelectedBase = [&](float fontSize, const ImFontConfig* config, const ImWchar* ranges) -> ImFont* {
        if (selectedEmbedded) {
            return AddEmbeddedCompositeFont(io, *selectedEmbedded, fontSize, config, ranges);
        }
        if (!selectedFile.empty()) {
            return GetFont(io, selectedFile.filename().string(), GetFontSize(selectedFile, fontSize), config, ranges);
        }
        if (useBuiltInDefault) {
            ImFontConfig builtInConfig = config ? *config : ImFontConfig();
            builtInConfig.SizePixels = fontSize;
            return io.Fonts->AddFontDefault(&builtInConfig);
        }
        return nullptr;
    };

    for (const auto& fontData : embeddedFonts) {
        if (result.fonts.contains(NormalizeFontName(fontData.name))) {
            continue;
        }
        const auto font =
            AddEmbeddedCompositeFont(io, fontData, size, &font_config, persistentGlyphRanges.at(size).Data);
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
            font = loadSelectedBase(configuredSize, &font_config, persistentGlyphRanges.at(size).Data);
            if (font) {
                ImFontConfig namedMergeConfig;
                namedMergeConfig.MergeMode = true;
                namedMergeConfig.PixelSnapH = true;
                if (UsesWideCjkAtlas()) {
                    namedMergeConfig.OversampleH = 1;
                    namedMergeConfig.OversampleV = 1;
                }
                GetFont(io, filename, configuredSize, &namedMergeConfig, icons_ranges);
            }
        } else {
            font = GetFont(io, filename, GetFontSize(path, size), &font_config, persistentGlyphRanges.at(size).Data);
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

bool FontManager::ConsumeAtlasRebuildRequest() {
    if (!atlasRebuildRequested.exchange(false)) {
        return false;
    }
    persistentGlyphRanges.clear();
    return true;
}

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
    } else {
        SKSE::log::warn("Font '{}' is not loaded for the selected size.", currentFontName);
    }
}

ImFont* FontManager::GetFont(ImGuiIO& io, std::string name, float size, const ImFontConfig* font_cfg = NULL,
                             const ImWchar* glyph_ranges = NULL) {
    std::string path = "Data/SKSE/Plugins/Fonts/" + name;
    if (std::filesystem::exists(path)) {
        return io.Fonts->AddFontFromFileTTF(path.c_str(), size, font_cfg, glyph_ranges);
    }
    return nullptr;
}
