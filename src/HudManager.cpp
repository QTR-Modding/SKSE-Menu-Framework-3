#include "HudManager.h"
#include <condition_variable>
#include <limits>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace {
    struct HudEntry {
        HudElementCallback callback;
        bool removed = false;
        bool inFlight = false;
    };

    struct HudRegistry {
        std::mutex mutex;
        std::condition_variable completed;
        std::map<uint64_t, HudEntry> callbacks;
        uint64_t nextId = 0;
        bool rendering = false;
        std::thread::id renderThread;
    };

    HudRegistry& GetRegistry() {
        static HudRegistry registry;
        return registry;
    }

    struct RenderScope {
        HudRegistry& registry;
        ~RenderScope() {
            const std::lock_guard lock(registry.mutex);
            registry.rendering = false;
            registry.renderThread = {};
        }
    };

    struct InvocationScope {
        HudRegistry& registry;
        uint64_t id;
        ~InvocationScope() {
            bool removed;
            {
                const std::lock_guard lock(registry.mutex);
                // In-flight entries stay in the map, even after Unregister retires them.
                const auto it = registry.callbacks.find(id);
                it->second.inFlight = false;
                removed = it->second.removed;
                if (removed) registry.callbacks.erase(it);
            }
            if (removed) registry.completed.notify_all();
        }
    };
}

void HudManager::Render() {
    auto& registry = GetRegistry();
    std::vector<uint64_t> pending;
    {
        const std::lock_guard lock(registry.mutex);
        if (registry.rendering) {
            return;
        }
        pending.reserve(registry.callbacks.size());
        for (const auto& [id, entry] : registry.callbacks) {
            if (!entry.removed) pending.push_back(id);
        }
        registry.rendering = true;
        registry.renderThread = std::this_thread::get_id();
    }
    const RenderScope scope{registry};

    for (const auto id : pending) {
        HudElementCallback callback;
        {
            const std::lock_guard lock(registry.mutex);
            const auto it = registry.callbacks.find(id);
            if (it == registry.callbacks.end() || it->second.removed) continue;
            callback = it->second.callback;
            it->second.inFlight = true;
        }
        const InvocationScope invocation{registry, id};
        callback();
    }
}

int64_t HudManager::Register(HudElementCallback callback) {
    if (!callback) {
        return -1;
    }
    auto& registry = GetRegistry();
    const std::lock_guard lock(registry.mutex);
    if (registry.nextId > static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())) {
        return -1;
    }
    const auto id = registry.nextId;
    registry.callbacks.emplace(id, HudEntry{callback});
    ++registry.nextId;
    return static_cast<int64_t>(id);
}

void HudManager::Unregister(uint64_t id) {
    auto& registry = GetRegistry();
    std::unique_lock lock(registry.mutex);
    {
        const auto it = registry.callbacks.find(id);
        if (it == registry.callbacks.end()) return;
        it->second.removed = true;
        if (!it->second.inFlight) {
            registry.callbacks.erase(it);
            return;
        }
        if (registry.renderThread == std::this_thread::get_id()) return;
    }
    // The callback runs without the registry lock. Repeated removers all wait
    // for its lease to end; no iterator or entry pointer crosses this wait.
    registry.completed.wait(lock, [&] { return !registry.callbacks.contains(id); });
}
