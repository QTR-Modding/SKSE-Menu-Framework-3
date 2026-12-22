#pragma once
#include <cstdint>
#include "InputEventHandler.h"
#include "WindowManager.h"
#include "HudManager.h"
#include "imgui.h"
#include "Event.h"

#define FUNCTION_PREFIX extern "C" [[maybe_unused]] __declspec(dllexport)

enum SectionFlags : uint32_t {
    SectionFlags_None = 0,
    SectionFlags_Hidden = 1 << 0,
    SectionFlags_Disabled = 1 << 1
};

// Menu paths use unescaped '/' characters as separators. Prefix a literal slash with a backslash.
FUNCTION_PREFIX void AddSectionItem(const char* path, RenderFunction rendererFunction);
FUNCTION_PREFIX bool RenameSection(const char* path, const char* newName);
FUNCTION_PREFIX bool DeleteSection(const char* path);
FUNCTION_PREFIX bool SetSectionFlags(const char* path, uint32_t flags, uint32_t mask = ~0u);
FUNCTION_PREFIX bool GetSectionFlags(const char* path, uint32_t* out);
// Opens the main menu on one page. A section without a page of its own opens its first one.
// Returns false, and opens nothing, when there is no such page or it is hidden or disabled.
FUNCTION_PREFIX bool OpenMainMenuAt(const char* path);
typedef void(__stdcall* PageCallback)(const char* path, void* userData);
// Calls back once for every page a user can open, with the path OpenMainMenuAt takes.
FUNCTION_PREFIX void ForEachPage(PageCallback callback, void* userData);
FUNCTION_PREFIX WindowInterface* AddWindow(RenderFunction rendererFunction);
FUNCTION_PREFIX void PushBig();
FUNCTION_PREFIX void PushDefault();
FUNCTION_PREFIX void PushSmall();
FUNCTION_PREFIX void PushSolid();
FUNCTION_PREFIX void PushRegular();
FUNCTION_PREFIX void PushBrands();
FUNCTION_PREFIX void PushFont(const char* name);
FUNCTION_PREFIX void Pop();
FUNCTION_PREFIX int64_t RegisterInpoutEvent(InputEventCallback callback);
FUNCTION_PREFIX void UnregisterInputEvent(uint64_t id);
FUNCTION_PREFIX int64_t RegisterHudElement(HudElementCallback callback);
FUNCTION_PREFIX void UnregisterHudElement(uint64_t id);
FUNCTION_PREFIX bool IsAnyBlockingWindowOpened();
FUNCTION_PREFIX ImTextureID LoadTexture(const char* texturePath, ImVec2* size);
FUNCTION_PREFIX void DisposeTexture(const char* texturePath);
FUNCTION_PREFIX int64_t RegisterEvent(Event::EventCallback callback);
FUNCTION_PREFIX int64_t RegisterEventPriority(Event::EventCallback callback, float priority);
FUNCTION_PREFIX void UnregisterEvent(int64_t id);
FUNCTION_PREFIX float GetMenuFrameworkVersion();
FUNCTION_PREFIX uint32_t GetMenuFrameworkAPIVersion();
FUNCTION_PREFIX WindowInterface* GetMainWindow();
FUNCTION_PREFIX bool OpenMainMenu();
FUNCTION_PREFIX bool CloseMainMenu();
FUNCTION_PREFIX void SetHotkeyEnabled(bool enabled);
FUNCTION_PREFIX bool IsHotkeyEnabled();
