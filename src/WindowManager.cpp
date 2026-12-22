#include "WindowManager.h"
#include "Event.h"
#include "Input.h"
#include "Renderer.h"

#include <deque>
#include <mutex>

namespace {
    std::mutex menuTransitionMutex;
    std::deque<bool> pendingMenuStates;
    std::atomic_flag processingMenuTransitions{};

    void RequestMenuState(bool open) {
        {
            std::scoped_lock lock(menuTransitionMutex);
            if (pendingMenuStates.empty() || pendingMenuStates.back() != open) {
                pendingMenuStates.push_back(open);
            }
        }
        WindowManager::ProcessPendingMenuTransitions();
    }

    void ApplyMenuState(bool open) {
        const auto main = WindowManager::MainInterface;
        const auto config = WindowManager::ConfigInterface;
        if (open) {
            if (!main->IsOpen.exchange(true)) {
                Event::DispatchEvent(Event::kOpenMenu);
            }
            return;
        }

        const bool configWasOpen = config->IsOpen.exchange(false);
        const bool mainWasOpen = main->IsOpen.exchange(false);
        if (mainWasOpen || configWasOpen) {
            UI::keyBindingCapture.Reset();
            main->BlockUserInput = true;
            config->BlockUserInput = true;
            Event::DispatchEvent(Event::kCloseMenu);
        }
    }
}

Window::Window() {
	Interface = new WindowInterface();
    Render = nullptr;
}


bool WindowManager::IsAnyWindowOpen() {
    auto it = std::find_if(WindowManager::Windows.begin(), WindowManager::Windows.end(),
                           [](Window* x) { return x->Interface->IsOpen.load(); });
    return it != WindowManager::Windows.end();
}


bool WindowManager::ShouldTheGameBePaused() {
    auto it = std::find_if(WindowManager::Windows.begin(), WindowManager::Windows.end(),
                           [](Window* x) { return x->Interface->IsOpen.load() && x->Interface->BlockUserInput.load();  });
    return it != WindowManager::Windows.end();
}

bool WindowManager::ShouldTheGameFreeze() {
    return std::any_of(WindowManager::Windows.begin(), WindowManager::Windows.end(), [](Window* x) {
        return x->Interface->IsOpen.load() && x->Interface->BlockUserInput.load() && !x->KeepGameRunning.load();
    });
}

bool WindowManager::ConsumeBlockingWindowOpened() {
    bool blockingWindowOpened = false;

    for (const auto window : Windows) {
        const bool isBlockingOpen =
            window->Interface->IsOpen.load() && window->Interface->BlockUserInput.load();
        blockingWindowOpened |= isBlockingOpen && !window->WasBlockingOpen;
        window->WasBlockingOpen = isBlockingOpen;
    }

    return blockingWindowOpened;
}

bool WindowManager::Close() {
    if (!MainInterface || !ConfigInterface) return false;
    if (!UI::Renderer::initialized.load() && !MainInterface->IsOpen.load() && !ConfigInterface->IsOpen.load()) {
        return false;
    }
    RequestMenuState(false);
    return true;
}

bool WindowManager::Open() {
    if (!UI::Renderer::initialized.load() || !MainInterface || !ConfigInterface) return false;
    RequestMenuState(true);
    return true;
}

void WindowManager::ProcessPendingMenuTransitions() {
    if (processingMenuTransitions.test_and_set()) return;
    const SKSE::stl::scope_exit finish([] { processingMenuTransitions.clear(); });
    constexpr unsigned maxTransitionsPerPass = 16;
    for (unsigned i = 0; i < maxTransitionsPerPass; ++i) {
        bool open;
        {
            std::scoped_lock lock(menuTransitionMutex);
            if (pendingMenuStates.empty()) return;
            open = pendingMenuStates.front();
            pendingMenuStates.pop_front();
        }
        ApplyMenuState(open);
    }
}
