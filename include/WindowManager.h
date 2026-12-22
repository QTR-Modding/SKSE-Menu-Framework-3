#pragma once


typedef void(__stdcall* RenderFunction)();

class WindowInterface {
public:
    std::atomic<bool> IsOpen{false};
    std::atomic<bool> BlockUserInput{true};
};


class Window {
public:
    Window();
    WindowInterface* Interface;
    RenderFunction Render;
    bool WasBlockingOpen{false};
    // Takes the mouse and keys like any blocking window, but never freezes or blurs the game behind it.
    std::atomic<bool> KeepGameRunning{false};
};


class WindowManager {
public:
    static inline std::vector<Window*> Windows;
    static inline WindowInterface* MainInterface;
    static inline WindowInterface* ConfigInterface;
    static bool IsAnyWindowOpen();
    static bool ShouldTheGameBePaused();
    static bool ShouldTheGameFreeze();  // a blocking window is open that does not keep the game running
    static bool ConsumeBlockingWindowOpened();
    static bool Close();
    static bool Open();
    static void ProcessPendingMenuTransitions();
};
