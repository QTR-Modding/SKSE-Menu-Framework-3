#include "Config.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "Application.h"
#include "Theme.h"
#include "Utils.h"

namespace {
    Config::FontSettings appliedFontSettings;
}

unsigned int Config::ToggleKey = 0x3B;
uint8_t Config::ToggleMode = 0;
unsigned int Config::ToggleKeyGamePad = 0;
uint8_t Config::ToggleModeGamePad = 0;
std::atomic_bool Config::EnableGamepadNavigation{true};
int Config::DoublePressThreshold = 300;
bool Config::ConsumeToggleKey = false;
bool Config::FreezeTimeOnMenu = true;
int Config::MenuStyle = 0;
std::vector<std::string> Config::MenuStyles;
bool Config::BlurBackgroundOnMenu = true;
std::string Config::PrimaryFont = "Futura Condensed (EN)";
bool Config::EnableChinese = false;
bool Config::EnableJapanese = false;
bool Config::EnableKorean = false;
bool Config::EnableCyrillic = false;
bool Config::EnableThai = false;
bool Config::EnableTurkish = false;
bool Config::EnablePolish = false;
bool Config::EnableVietnamese = false;
float Config::FontSizeMedium = 32.0f;
float Config::MinFontSize = 12.0f;
float Config::MaxFontSize = 64.0f;
bool Config::FontLoadFailed = false;

void Config::Init() {
    const auto ini = new Ini("SKSEMenuFramework.ini");
    ini->SetSection("General");

    ToggleKey = GetKeyBinding(ini->GetString("ToggleKey", "f1"));
    ToggleMode = GetToggleMode(ini->GetString("ToggleMode", "SinglePress"));

    ToggleKeyGamePad = GetKeyBinding(ini->GetString("ToggleKeyGamePad", ""), RE::INPUT_DEVICE::kGamepad);
    ToggleModeGamePad = GetToggleMode(ini->GetString("ToggleModeGamePad", "DoublePress"));
    EnableGamepadNavigation = ini->GetBool("EnableGamepadNavigation", true);
    DoublePressThreshold = ini->GetInt("DoublePressThreshold", 300);
    if (DoublePressThreshold < 50) DoublePressThreshold = 50;
    if (DoublePressThreshold > 2000) DoublePressThreshold = 2000;
    ConsumeToggleKey = ini->GetBool("ConsumeToggleKey", false);

    FreezeTimeOnMenu = ini->GetBool("FreezeTimeOnMenu", true);
    BlurBackgroundOnMenu = ini->GetBool("BlurBackgroundOnMenu", true);
    auto menuStyleStr = Utils::toUpperCase(ini->GetString("MenuStyle", "skyrimDefault"));

    MenuStyles = Theme::GetJsonFiles();
    Config::MenuStyle = Utils::indexOf(Config::MenuStyles, Utils::toUpperCase(menuStyleStr));

    ini->SetSection("Fonts");
    PrimaryFont = ini->GetString("PrimaryFont", "Futura Condensed (EN)");
    EnableChinese = ini->GetBool("EnableChinese", false);
    EnableJapanese = ini->GetBool("EnableJapanese", false);
    EnableKorean = ini->GetBool("EnableKorean", false);
    EnableCyrillic = ini->GetBool("EnableCyrillic", false);
    EnableThai = ini->GetBool("EnableThai", false);
    EnableTurkish = ini->GetBool("EnableTurkish", false);
    EnablePolish = ini->GetBool("EnablePolish", false);
    EnableVietnamese = ini->GetBool("EnableVietnamese", false);
    MinFontSize = ini->GetFloat("MinFontSize", 12.0f);
    MaxFontSize = ini->GetFloat("MaxFontSize", 64.0f);
    if (!std::isfinite(MinFontSize)) {
        MinFontSize = 12.0f;
    }
    if (!std::isfinite(MaxFontSize)) {
        MaxFontSize = 64.0f;
    }
    if (MinFontSize > MaxFontSize) {
        std::swap(MinFontSize, MaxFontSize);
    }
    FontSizeMedium = NormalizeFontSize(ini->GetFloat("FontSizeMedium", 32.0f));
    RecordAppliedFontSettings(GetFontSettings());

    delete ini;
    delete[] menuStyleStr;
}

void Config::Save() {
    const auto ini = new Ini("SKSEMenuFramework.ini");

    // General Section
    ini->SetSection("General");
    // Note: You'll need helper functions to convert key bindings and toggle modes back to strings
    // For now, these are placeholders - implement KeyBindingToString() and ToggleModeToString()
    // ini->SetString("ToggleKey", KeyBindingToString(ToggleKey).c_str());
    // ini->SetString("ToggleMode", ToggleModeToString(ToggleMode).c_str());
    // ini->SetString("ToggleKeyGamePad", KeyBindingToString(ToggleKeyGamePad).c_str());
    // ini->SetString("ToggleModeGamePad", ToggleModeToString(ToggleModeGamePad).c_str());

    ini->SetBool("FreezeTimeOnMenu", FreezeTimeOnMenu);
    ini->SetBool("BlurBackgroundOnMenu", BlurBackgroundOnMenu);
    ini->SetBool("EnableGamepadNavigation", EnableGamepadNavigation.load());


    if (ToggleMode == 0) {
        ini->SetString("ToggleMode", "SINGLEPRESS");
    }
    else if (ToggleMode == 1) {
        ini->SetString("ToggleMode", "HOLD");
    }
    else if (ToggleMode == 2) {
        ini->SetString("ToggleMode", "DOUBLEPRESS");
    } else if (ToggleMode == 3) {
        ini->SetString("ToggleMode", "OFF");
    }

    if (ToggleModeGamePad == 0) {
        ini->SetString("ToggleModeGamePad", "SINGLEPRESS");
    } else if (ToggleModeGamePad == 1) {
        ini->SetString("ToggleModeGamePad", "HOLD");
    } else if (ToggleModeGamePad == 2) {
        ini->SetString("ToggleModeGamePad", "DOUBLEPRESS");
    } else if (ToggleModeGamePad == 3) {
        ini->SetString("ToggleModeGamePad", "OFF");
    }

    ini->SetString("ToggleKey", GetKeyName(ToggleKey, RE::INPUT_DEVICE::kKeyboard).c_str());
    ini->SetString("ToggleKeyGamePad", GetKeyName(ToggleKeyGamePad, RE::INPUT_DEVICE::kGamepad).c_str());


    ini->SetString("MenuStyle", MenuStyles[MenuStyle].c_str());

    // Fonts Section
    ini->SetSection("Fonts");
    const auto& glyphRanges = appliedFontSettings.glyphRanges;
    ini->SetString("PrimaryFont", appliedFontSettings.primaryFont.c_str());
    ini->SetBool("EnableChinese", glyphRanges.Chinese);
    ini->SetBool("EnableJapanese", glyphRanges.Japanese);
    ini->SetBool("EnableKorean", glyphRanges.Korean);
    ini->SetBool("EnableCyrillic", glyphRanges.Cyrillic);
    ini->SetBool("EnableThai", glyphRanges.Thai);
    ini->SetBool("EnableTurkish", glyphRanges.Turkish);
    ini->SetBool("EnablePolish", glyphRanges.Polish);
    ini->SetBool("EnableVietnamese", glyphRanges.Vietnamese);

    ini->SetFloat("MinFontSize", MinFontSize);
    ini->SetFloat("MaxFontSize", MaxFontSize);
    ini->SetFloat("FontSizeMedium", appliedFontSettings.size);

    // Save to file
    if (!ini->Save()) {
        logger::error("Failed to save SKSEMenuFramework.ini.");
    }

    delete ini;
}

void Config::LoadStyle() { Theme::LoadJsonStyle(MenuStyles[MenuStyle]); }

Config::FontSettings Config::GetFontSettings() { return {PrimaryFont, GetGlyphRangeSelection(), FontSizeMedium}; }

void Config::RecordAppliedFontSettings(FontSettings settings, bool usingFallback) {
    appliedFontSettings = std::move(settings);
    FontLoadFailed = usingFallback;
}

void Config::RestoreAppliedFontSettings() {
    PrimaryFont = appliedFontSettings.primaryFont;
    SetGlyphRangeSelection(appliedFontSettings.glyphRanges);
    FontSizeMedium = appliedFontSettings.size;
    FontLoadFailed = true;
}

Config::GlyphLanguage Config::GetGlyphLanguage() {
    const std::array enabledRanges = {EnableChinese, EnableJapanese, EnableKorean, EnableCyrillic,
                                      EnableThai, EnableTurkish, EnablePolish, EnableVietnamese};
    if (std::count(enabledRanges.begin(), enabledRanges.end(), true) > 1) return GlyphLanguage::Custom;

    if (EnableChinese) return GlyphLanguage::Chinese;
    if (EnableJapanese) return GlyphLanguage::Japanese;
    if (EnableKorean) return GlyphLanguage::Korean;
    if (EnableCyrillic) return GlyphLanguage::Cyrillic;
    if (EnableThai) return GlyphLanguage::Thai;
    if (EnableTurkish) return GlyphLanguage::Turkish;
    if (EnablePolish) return GlyphLanguage::Polish;
    if (EnableVietnamese) return GlyphLanguage::Vietnamese;
    return GlyphLanguage::Default;
}

void Config::SetGlyphLanguage(GlyphLanguage language) {
    if (language == GlyphLanguage::Custom) {
        throw std::invalid_argument("Custom glyph ranges require an explicit selection");
    }

    SetGlyphRangeSelection({language == GlyphLanguage::Chinese, language == GlyphLanguage::Japanese,
                            language == GlyphLanguage::Korean, language == GlyphLanguage::Cyrillic,
                            language == GlyphLanguage::Thai, language == GlyphLanguage::Turkish,
                            language == GlyphLanguage::Polish, language == GlyphLanguage::Vietnamese});
}

Config::GlyphRangeSelection Config::GetGlyphRangeSelection() {
    return {EnableChinese, EnableJapanese, EnableKorean, EnableCyrillic, EnableThai, EnableTurkish, EnablePolish,
            EnableVietnamese};
}

void Config::SetGlyphRangeSelection(const GlyphRangeSelection& selection) {
    EnableChinese = selection.Chinese;
    EnableJapanese = selection.Japanese;
    EnableKorean = selection.Korean;
    EnableCyrillic = selection.Cyrillic;
    EnableThai = selection.Thai;
    EnableTurkish = selection.Turkish;
    EnablePolish = selection.Polish;
    EnableVietnamese = selection.Vietnamese;
}

float Config::NormalizeFontSize(float size) {
    if (!std::isfinite(size)) {
        return 32.0f;
    }
    return std::clamp(size, MinFontSize, MaxFontSize);
}
