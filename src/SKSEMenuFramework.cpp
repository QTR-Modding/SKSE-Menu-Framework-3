#include "SKSEMenuFramework.h"
#include "FontManager.h"
#include <imgui.h>
#include "Renderer.h"
#include "UI.h"
#include "MenuPath.h"
#include "TextureLoader.h"
#include "WindowManager.h"

#define MENU_FRAMEWORK_VERSION 3.8f
namespace {
    constexpr uint32_t MENU_FRAMEWORK_API_VERSION = 1;
}

void AddSectionItem(const char* path, RenderFunction rendererFunction) {
    if (!path || !rendererFunction) {
        return;
    }

    auto pathSegments = MenuPath::Parse(path);
    if (!pathSegments) {
        return;
    }

    const std::string title = pathSegments->back();
    AddToTree(UI::RootMenu, *pathSegments, rendererFunction, title);
}

bool RenameSection(const char* path, const char* newName) {
    return UI::QueueMenuMutation(UI::MenuMutationType::Rename, path ? path : "", newName ? newName : "");
}

bool DeleteSection(const char* path) {
    return UI::QueueMenuMutation(UI::MenuMutationType::Delete, path ? path : "");
}

bool SetSectionFlags(const char* path, uint32_t flags, uint32_t mask) {
    return UI::SetMenuSectionFlags(path ? path : "", flags, mask);
}

bool GetSectionFlags(const char* path, uint32_t* out) {
    return UI::GetMenuSectionFlags(path ? path : "", out);
}

WindowInterface* AddWindow(RenderFunction rendererFunction) { 

    auto newWindow = new Window();

    newWindow->Render = rendererFunction;

    WindowManager::Windows.push_back(newWindow);

    return newWindow->Interface;

}

void PushDefault() 
{
    FontManager::currentFont = (Font)(FontManager::currentFont | Font::fontSizeDefault);
    FontManager::ProcessFont();
}
void PushBig()
{
}
void PushSmall()
{
}

void PushSolid() 
{
}

void PushRegular() 
{

}

void PushBrands() 
{

}

void PushFont(const char* name)
{
    if (name) {
        FontManager::SetFont(name);
    }
}

void Pop() { FontManager::CleanFont(); }

int64_t RegisterInpoutEvent(InputEventCallback callback) { return InputEventHandler::Register(callback); }

void UnregisterInputEvent(uint64_t id) { InputEventHandler::Unregister(id); }

int64_t RegisterHudElement(HudElementCallback callback) { return HudManager::Register(callback); }

void UnregisterHudElement(uint64_t id) { HudManager::Unregister(id); }

bool IsAnyBlockingWindowOpened() { return WindowManager::ShouldTheGameBePaused(); }

ImTextureID LoadTexture(const char* texturePath, ImVec2* size) {
    return TextureLoader::GetTexture(texturePath, size ? *size : ImVec2{0,0});
}

void DisposeTexture(const char* texturePath) { 
    TextureLoader::DisposeTexture(texturePath);
}

int64_t RegisterEvent(Event::EventCallback callback) { return Event::AddEventListener(callback, 0); }

int64_t RegisterEventPriority(Event::EventCallback callback, float priority) {
    return Event::AddEventListener(callback, priority);
}

void UnregisterEvent(int64_t id) { Event::RemoveEventListener(id); }

float GetMenuFrameworkVersion() { return MENU_FRAMEWORK_VERSION; }

uint32_t GetMenuFrameworkAPIVersion() { return MENU_FRAMEWORK_API_VERSION; }

WindowInterface* GetMainWindow() { return WindowManager::MainInterface; }

bool OpenMainMenu() {
    const auto main = WindowManager::MainInterface;
    if (!main) {
        return false;
    }
    if (!main->IsOpen.load()) {
        WindowManager::Open();
    }
    return true;
}

bool CloseMainMenu() {
    const auto main = WindowManager::MainInterface;
    const auto config = WindowManager::ConfigInterface;
    if (!main || !config) {
        return false;
    }
    if (main->IsOpen.load() || config->IsOpen.load()) {
        WindowManager::Close();
    }
    return true;
}

void SetHotkeyEnabled(bool enabled) { UI::Renderer::hotkeyEnabled.store(enabled); }

bool IsHotkeyEnabled() { return UI::Renderer::hotkeyEnabled.load(); }
