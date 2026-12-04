#pragma once

#include <atomic>
#include <map>
#include <string>
#include <vector>
#include "imgui_internal.h"

enum Font {
    none = 0,
    faSolid = 1 << 0,
    faRegular = 1 << 1,
    faBrands = 1 << 2,
    fontSizeDefault = 1 << 4,
};

struct FontContainer {
    FontContainer() = default;
    FontContainer(FontContainer&&) = default;
    FontContainer& operator=(FontContainer&&) = default;

    ImFont* defaultFont = nullptr;
    bool usingFallbackAtlas = false;
    std::string defaultFontName;
    std::map<std::string, ImFont*> fonts;
    std::vector<std::string> textFontNames;
    std::vector<ImWchar> glyphRanges;
};

class FontManager {
public:
    static void ProcessFont();
    static ImFont* GetFont(ImFontAtlas& atlas, std::string name, float size, const ImFontConfig* font_cfg,
                    const ImWchar* glyph_ranges);
    static void SetFont(Font font);
    static void SetFont(const std::string& name);
    static FontContainer LoadFonts(ImFontAtlas& atlas, float size, int maxTextureSize);
    static FontContainer LoadFallbackFonts(ImFontAtlas& atlas, std::vector<std::string> availableFontNames = {});
    static void RequestAtlasRebuild();
    static bool ConsumeAtlasRebuildRequest();
    static void CleanFontStack();
    static void CleanFont();
    static inline std::map<std::string, FontContainer> fontSizes;
    static inline Font currentFont = Font::fontSizeDefault;
    static inline std::string currentFontName;
    static inline std::atomic_bool atlasRebuildRequested = false;
};

