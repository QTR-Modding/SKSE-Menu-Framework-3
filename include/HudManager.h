#pragma once
typedef void(__stdcall* HudElementCallback)();

class HudManager {
    static inline uint64_t auto_increment = 0;
    static inline std::map<uint64_t, HudElementCallback> callbacks;

public:
    static void Render();
    static int64_t Register(HudElementCallback callback);
    static void Unregister(uint64_t id);
    // Hidden while any owner asks for it. One entry per owner, so one mod's "show" cannot undo another's "hide".
    static void SetHidden(const char* owner, bool hidden);
    static bool IsHidden();
};