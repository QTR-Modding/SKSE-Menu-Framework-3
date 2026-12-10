#include "Hooks.h"
#include <exception>
#include <format>
#include <utility>
#include "Config.h"
#include "Renderer.h"
#include "UI.h"
#include "FontManager.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "WindowManager.h"
#include "InputEventHandler.h"
#include "HudManager.h"
#include "GameLock.h"
#include "TextureLoader.h"
#include "Event.h"

#include "ImGuiVRHelperClientSDK.h"  // vendored ImGuiVRHelper SDK (VR overlay/input)

namespace {
    // VR overlay-helper client. In SkyrimVR with the helper installed, the menu
    // is mirrored into the helper's in-scene panel and driven by the wand; on
    // desktop (no helper) this stays unconnected and the normal flat path runs.
    ImGuiVRHelperPluginAPI::Client g_vrHelper;
    HWND g_outputWindow = nullptr;

    bool InstallFontAtlas(ImFontAtlas& atlas, FontContainer& fonts, int maxTextureSize) {
        auto& activeFonts = FontManager::fontSizes["Default"];
        auto settings = Config::GetFontSettings();
        if (!fonts.defaultFont || !atlas.Build(maxTextureSize)) {
            logger::warn("Font atlas could not be built within the device limit of {} pixels.", maxTextureSize);
            return false;
        }
        if (!ImGui_ImplDX11_CreateFontsTexture(&atlas)) {
            logger::warn("Could not upload the {} x {} font atlas.", atlas.TexWidth, atlas.TexHeight);
            return false;
        }

        if (atlas.TexPixelsAlpha8 && !atlas.TexPixelsUseColors) {
            ImGui::MemFree(atlas.TexPixelsRGBA32);
            atlas.TexPixelsRGBA32 = nullptr;
        }
        auto& io = ImGui::GetIO();
        io.Fonts->SwapContents(atlas);
        activeFonts = std::move(fonts);
        io.FontDefault = activeFonts.defaultFont;
        ImGui::SetCurrentFont(io.FontDefault);
        Config::RecordAppliedFontSettings(std::move(settings), activeFonts.usingFallbackAtlas);
        return true;
    }

    bool ApplyFontSettings(bool startup) {
        const int maxTextureSize = ImGui_ImplDX11_GetMaxTextureSize();
        if (maxTextureSize <= 0) {
            logger::error("Cannot determine the device's font texture limit.");
            return false;
        }

        std::vector<std::string> availableFontNames;
        try {
            ImFontAtlas atlas;
            const auto active = ImGui::GetIO().Fonts;
            atlas.Flags = active->Flags & ~ImFontAtlasFlags_NoPowerOfTwoHeight;
            atlas.TexGlyphPadding = active->TexGlyphPadding;
            atlas.FontBuilderIO = active->FontBuilderIO;
            atlas.FontBuilderFlags = active->FontBuilderFlags;
            auto fonts = FontManager::LoadFonts(atlas, Config::FontSizeMedium, maxTextureSize);
            if (InstallFontAtlas(atlas, fonts, maxTextureSize)) {
                return true;
            }
            availableFontNames = std::move(fonts.textFontNames);
        } catch (const std::exception& error) {
            logger::error("Could not load configured fonts: {}", error.what());
        }

        if (!startup) {
            return false;
        }
        logger::warn("Trying the built-in font after the configured atlas failed.");
        try {
            ImFontAtlas atlas;
            auto fonts = FontManager::LoadFallbackFonts(atlas, std::move(availableFontNames));
            return InstallFontAtlas(atlas, fonts, maxTextureSize);
        } catch (const std::exception& error) {
            logger::error("Could not load the built-in font: {}", error.what());
        }
        return false;
    }

    void SyncImGuiGamepadAvailability(bool gamepadNavigationEnabled, bool menuAcceptsInput) {
        ImGuiIO& io = ImGui::GetIO();
        RE::BSInputDeviceManager* inputDeviceManager = RE::BSInputDeviceManager::GetSingleton();
        const bool gamepadAvailable = gamepadNavigationEnabled && inputDeviceManager && inputDeviceManager->IsGamepadEnabled();

        if (gamepadAvailable) {
            io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        } else {
            io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
        }
        if (gamepadAvailable && menuAcceptsInput) {
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        } else {
            io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableGamepad;
        }
    }

    bool CenterMouseCursorInWindow() {
        if (!g_outputWindow) {
            return false;
        }

        const HWND foregroundWindow = GetForegroundWindow();
        if (foregroundWindow != g_outputWindow && !IsChild(g_outputWindow, foregroundWindow)) {
            return false;
        }

        RECT clientRect{};
        if (!GetClientRect(g_outputWindow, &clientRect)) {
            return false;
        }

        POINT center{
            clientRect.left + (clientRect.right - clientRect.left) / 2,
            clientRect.top + (clientRect.bottom - clientRect.top) / 2
        };
        if (!ClientToScreen(g_outputWindow, &center)) {
            return false;
        }

        return SetCursorPos(center.x, center.y) != FALSE;
    }
}

void Hooks::Install() {
    SKSE::AllocTrampoline(14*4);
    D3DInitHook::install();
    RenderUIHook::install();
    ProcessInputQueueHook::install();
}

void Hooks::ConnectVRHelper() {
    // Call from our kPostPostLoad handler: by then the helper has registered its
    // handshake listener (at kPostLoad), so the connect reaches it regardless of
    // load order. On flat screen / SE-AE there's no helper, so Connect simply
    // fails and the normal flat path runs.
    const auto decl = SKSE::PluginDeclaration::GetSingleton();
    const auto version = decl->GetVersion();
    const auto versionStr = std::format("{}.{}.{}", version.major(), version.minor(), version.patch());
    // kClientFlag_OwnCursor: draw our own cursor from io.MousePos (the same
    // value ImGui hit-tests against) instead of the helper's own marker.
    if (g_vrHelper.Connect(BEAUTIFUL_NAME, versionStr.c_str(),
            ImGuiVRHelperPluginAPI::kClientFlag_RendersOnFocus |
                ImGuiVRHelperPluginAPI::kClientFlag_OwnCursor)) {
        logger::info("ImGuiVRHelper: connected as VR overlay client");
    } else {
        logger::info("ImGuiVRHelper not present; menu stays on the flat mirror");
    }
}

void Hooks::D3DInitHook::install() {
    auto& trampoline = SKSE::GetTrampoline();
    originalFunction = trampoline.write_call<5>(
        REL::RelocationID(75595, 77226, 75595).address() + REL::Relocate(0x9, 0x275, 0x9), thunk);
}

void Hooks::RenderUIHook::install() {
    auto& trampoline = SKSE::GetTrampoline();
    originalFunction1 = trampoline.write_call<5>(REL::RelocationID(35556, 36555, 35556).address() + REL::Relocate(0x3ab, 0x371, 0x355), thunk1);

    const auto version = REL::Module::get().version();
    const auto is_version_1_7 = version.major() == 1 && version.minor() == 7;

    originalFunction2 = trampoline.write_call<5>(
        REL::RelocationID(38085, 39039).address() + REL::Relocate(0x19a, is_version_1_7 ? 0x1a0 : 0x19a, 0x3FC),
        thunk2);
}

void Hooks::ProcessInputQueueHook::install() {
    auto& trampoline = SKSE::GetTrampoline();
    originalFunction = trampoline.write_call<5>(
        REL::RelocationID(67315, 68617, 67315).address() + REL::Relocate(0x7B, 0x7B, 0x81), thunk);
}
void DisableImGuiInput() {
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
    io.ConfigFlags |= ImGuiConfigFlags_NavNoCaptureKeyboard;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
}
void EnableImGuiInput() {
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
    io.ConfigFlags &= ~ImGuiConfigFlags_NavNoCaptureKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

RE::InputEvent** RemoveNonPrintScreenInputs(RE::InputEvent** a_event) {
    auto first = *a_event;
    auto last = *a_event;
    size_t length = 0;

    for (auto current = *a_event; current; current = current->next) {

        if (auto button = current->AsButtonEvent()) {
            if (button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == RE::BSWin32KeyboardDevice::Keys::kPrintScreen) {
                last = current;
                ++length;
                continue;
            }
        }

        if (current != last) {
            last->next = current->next;
        } else {
            last = current->next;
            first = current->next;
        }
    }
    a_event[0] = first;
    return a_event;
}

void Hooks::ProcessInputQueueHook::thunk(RE::BSTEventSource<RE::InputEvent*>* a_dispatcher,
                                      RE::InputEvent* const* a_event) {
    if (!UI::Renderer::initialized.load()) {
        originalFunction(a_dispatcher, a_event);
        return;
    }

    UI::InputBatch inputBatch;
    UI::UpdateActiveInputDevice(a_event);
    if (UI::keyBindingCapture.Process(a_event)) {
        UI::AddToInputBatch(inputBatch, a_event, !UI::keyBindingCapture.IsConfirming());
        UI::AddToInputBatchQueue(inputBatch);
        constexpr RE::InputEvent* const empty[] = {nullptr};
        originalFunction(a_dispatcher, empty);
        return;
    }
    bool isInputCapturedByOpenClose = UI::Renderer::ProcessOpenClose(inputBatch, a_event);

    if (!UI::Renderer::IsImGuiItemActive()) {
        a_event = InputEventHandler::Process(const_cast<RE::InputEvent**>(a_event));
    }

    if (isInputCapturedByOpenClose) {
        UI::AddToInputBatchQueue(inputBatch);
        constexpr RE::InputEvent* const dummy[] = {nullptr};
        originalFunction(a_dispatcher, dummy);
    } else {
        if (WindowManager::ShouldTheGameBePaused()) {
            UI::AddToInputBatch(inputBatch, a_event);
            UI::AddToInputBatchQueue(inputBatch);
            originalFunction(a_dispatcher, RemoveNonPrintScreenInputs(const_cast<RE::InputEvent**>(a_event)));
        } else {
            UI::AddToInputBatchQueue(inputBatch);
            originalFunction(a_dispatcher, a_event);
        }
    }
}

LRESULT Hooks::WndProcHook::thunk(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_KILLFOCUS) {
        UI::keyBindingCapture.Reset();
        auto& io = ImGui::GetIO();
        io.ClearInputKeys();
    }
    return CallWindowProcA(func, hWnd, uMsg, wParam, lParam);
}

void Hooks::D3DInitHook::thunk() {
    logger::debug("[D3DInitHook] START");

    originalFunction();

    const auto renderer = RE::BSGraphics::Renderer::GetSingleton();
    if (!renderer) {
        SKSE::log::error("couldn't find renderer");
        return;
    }
    auto data = renderer->GetRuntimeData();
    const auto swapChain = reinterpret_cast<IDXGISwapChain*>(data.renderWindows[0].swapChain);
    if (!swapChain) {
        SKSE::log::error("couldn't find swapChain");
        return;
    }

    DXGI_SWAP_CHAIN_DESC desc{};
    if (FAILED(swapChain->GetDesc(std::addressof(desc)))) {
        SKSE::log::error("IDXGISwapChain::GetDesc failed.");
        return;
    }
    const auto device = reinterpret_cast<ID3D11Device*>(data.forwarder);
    const auto context = reinterpret_cast<ID3D11DeviceContext*>(data.context);
    if (!device || !context) {
        logger::error("Could not initialize the menu without a D3D11 device and context.");
        return;
    }

    TextureLoader::Init(device, context);

    SKSE::log::info("Initializing ImGui...");

    ImGui::CreateContext();

    auto& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
    io.IniFilename = nullptr;
    io.MouseDrawCursor = true;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    if (!ImGui_ImplWin32_Init(desc.OutputWindow)) {
        SKSE::log::error("ImGui initialization failed (Win32)");
        ImGui::DestroyContext();
        return;
    }

    if (!ImGui_ImplDX11_Init(device, context)) {
        SKSE::log::error("ImGui initialization failed (DX11)");
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        return;
    }

    Config::LoadStyle();
    if (!ApplyFontSettings(true) || !ImGui_ImplDX11_CreateDeviceObjects()) {
        logger::error("The menu renderer could not create its startup resources.");
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        FontManager::fontSizes.clear();
        return;
    }

    g_outputWindow = desc.OutputWindow;
    WndProcHook::func = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrA(desc.OutputWindow, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(WndProcHook::thunk)));
    if (!WndProcHook::func) {
        SKSE::log::error("SetWindowLongPtrA failed!");
    }

    UI::Renderer::initialized.store(true);
    SKSE::log::info("ImGui initialized.");
    logger::debug("[D3DInitHook] FINISH");
}

void Render() {
    if (!UI::Renderer::initialized.load()) {
        return;
    }

    UI::ConsumeInputBatchQueue();
    if (FontManager::ConsumeAtlasRebuildRequest()) {
        if (ApplyFontSettings(false)) {
            Config::Save();
        } else {
            Config::RestoreAppliedFontSettings();
            logger::warn("Kept the previous font atlas and settings.");
        }
    }
    WindowManager::ProcessPendingMenuTransitions();
    Event::DispatchEvent(Event::EventType::kBeforeRender);

    // VR overlay helper. When connected, Update() reconciles our menu-open state
    // with the helper's focus (so its open/cycle combo opens this menu) and pumps
    // the wand into ImGui before NewFrame consumes the input.
    if (g_vrHelper.IsConnected()) {
        bool menuOpen = WindowManager::IsAnyWindowOpen();
        g_vrHelper.Update(menuOpen);
        if (menuOpen != WindowManager::IsAnyWindowOpen())
            menuOpen ? WindowManager::Open() : WindowManager::Close();
        g_vrHelper.PumpKeyboard();
    }

    const bool blockingWindowOpened = WindowManager::ConsumeBlockingWindowOpened();
    const bool mouseCursorCentered = blockingWindowOpened && CenterMouseCursorInWindow();

    // Decided once per frame, after the VR reconciliation above (which can
    // flip menu-open this same frame), not per RE::InputEvent: the VR wand is
    // pumped straight into ImGui's IO above, bypassing RE::InputEvent
    // entirely, so a wand-only session needs this cleared without a native
    // keyboard/mouse event ever firing.
    const bool menuAcceptsInput = WindowManager::ShouldTheGameBePaused();
    if (menuAcceptsInput) {
        EnableImGuiInput();
    } else {
        DisableImGuiInput();
    }

    ImGui_ImplDX11_NewFrame();
    const bool gamepadNavigationEnabled = Config::EnableGamepadNavigation.load();
    ImGui_ImplWin32_NewFrame(gamepadNavigationEnabled);
    // The Win32 backend only refreshes its XInput capability after receiving
    // WM_DEVICECHANGE. Skyrim owns the window procedure and may not forward
    // that message, so use the game's live device state for hot-plug support.
    SyncImGuiGamepadAvailability(gamepadNavigationEnabled, menuAcceptsInput);
    // When connected, size to the helper's panel canvas so wand UV and our own
    // layout share one coordinate space, instead of the flat mirror's resolution.
    if (!g_vrHelper.IsConnected() || !g_vrHelper.ApplyPanelDisplaySize()) {
        // trick imgui into rendering at game's real resolution (ie. if upscaled with Display Tweaks)
        static const auto screenSize = RE::BSGraphics::Renderer::GetScreenSize();

        auto& io = ImGui::GetIO();
        io.DisplaySize.x = static_cast<float>(screenSize.width);
        io.DisplaySize.y = static_cast<float>(screenSize.height);
        if (mouseCursorCentered) {
            io.AddMousePosEvent(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
        }
    }
    ImGui::NewFrame();
    HudManager::Render();
    if (WindowManager::IsAnyWindowOpen()) {
        auto& io = ImGui::GetIO();
        if (!WindowManager::ShouldTheGameBePaused()) {
            io.MouseDrawCursor = false;
            GameLock::SetState(GameLock::State::Resume);
        } else {
            GameLock::SetState(GameLock::State::Locked);
            io.MouseDrawCursor = true;
        }

        UI::Renderer::RenderWindows();
    } else {
        auto& io = ImGui::GetIO();
        io.MouseDrawCursor = false;
        GameLock::SetState(GameLock::State::Unlocked);
    }

    static bool textInputEnabled = false;

    const bool wantTextInput = WindowManager::IsAnyWindowOpen() && ImGui::GetIO().WantTextInput;
    if (textInputEnabled != wantTextInput) {
        if (const auto controlMap = RE::ControlMap::GetSingleton()) {
            controlMap->AllowTextInput(wantTextInput);
            textInputEnabled = wantTextInput;
        }
    }

    UI::SaveWindowSettings();
    FontManager::CleanFont();
    UI::Renderer::RecordRenderState();
    ImGui::EndFrame();
    ImGui::Render();
    // One output call: VR + helper → flat panel only (the helper composites it
    // as a world-space quad); flat screen / no helper → our normal in-game draw.
    // RenderFrame hides that branch, so we never paint a second copy into the
    // game's kHUDMENU (which Skyrim VR would wrap onto its curved HUD).
    g_vrHelper.RenderFrame();

    Event::DispatchEvent(Event::EventType::kAfterRender);
}

int64_t Hooks::RenderUIHook::thunk1(int64_t gMenuManager) {
    auto result = originalFunction1(gMenuManager);
    Render();
    return result;
}

int64_t Hooks::RenderUIHook::thunk2(int64_t gMenuManager) { 
    auto result = originalFunction2(gMenuManager);
    Render();
    return result;
}
