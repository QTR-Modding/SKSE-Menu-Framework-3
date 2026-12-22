#include "HudManager.h"

#include <mutex>
#include <set>
#include <string>

#include "WindowManager.h"

namespace {
    std::mutex hiddenMutex;
    std::set<std::string> hiddenBy;
}

void HudManager::SetHidden(const char* owner, bool hidden) {
    if (!owner || !*owner) {
        return;
    }
    std::scoped_lock lock(hiddenMutex);
    if (hidden) {
        hiddenBy.emplace(owner);
    } else {
        hiddenBy.erase(owner);
    }
}

bool HudManager::IsHidden() {
    std::scoped_lock lock(hiddenMutex);
    return !hiddenBy.empty();
}

void HudManager::Render() {
    // Still shown while the main window is open, so elements can be positioned from their settings.
    const bool mainWindowOpen = WindowManager::MainInterface && WindowManager::MainInterface->IsOpen.load();
    if (!mainWindowOpen) {
        const auto ui = RE::UI::GetSingleton();
        if (IsHidden() || (ui && !ui->IsShowingMenus())) {
            return;
        }
    }
    for (auto item : callbacks) {
        item.second();
    }
}

int64_t HudManager::Register(HudElementCallback callback) {
    auto result = auto_increment++;
    callbacks[result] = callback;
    return result;
}

void HudManager::Unregister(uint64_t id) {
    auto it = callbacks.find(id);
    if (it != callbacks.end()) {
        callbacks.erase(it);
    }
}
