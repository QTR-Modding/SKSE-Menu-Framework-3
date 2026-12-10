
#pragma once
#include "Config.h"
#include "Input.h"


namespace UI {

    class Renderer {
    public:
        static void RenderWindows();
        static void install();
        static void RecordRenderState();
        static bool IsImGuiItemActive();
        static bool IsImGuiHandlesBack();
        static bool ProcessOpenClose(InputBatch& inputBatch, RE::InputEvent* const* evns);
        static inline std::atomic<bool> initialized{false};
        static inline std::atomic<bool> hotkeyEnabled{true};
    };



}



