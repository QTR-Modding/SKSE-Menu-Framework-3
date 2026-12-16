#pragma once
#include <cstdint>

typedef void(__stdcall* HudElementCallback)();

class HudManager {
public:
    static void Render();
    // Returns a nonnegative, never-reused ID, or -1 for an invalid callback/exhausted IDs.
    static int64_t Register(HudElementCallback callback);
    // Other-thread removal waits for the active call. Same-thread self-removal
    // cancels future calls; the current callback must finish using its own state.
    static void Unregister(uint64_t id);
};
