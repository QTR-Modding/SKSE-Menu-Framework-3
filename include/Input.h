#pragma once

#include <mutex>
#include <vector>

struct DoublePressDetector {
    
    void press();
    operator bool() const;
    DoublePressDetector() = default;

private:
    using Timestamp = std::chrono::steady_clock::time_point;
    using TimePair = std::pair<Timestamp, Timestamp>;

    bool last_pressed_index = 0;
    TimePair last_pressed_times = {Timestamp::min(), Timestamp::min()};

    [[maybe_unused]] void reset();
    void increment();

};

// inline, not static: a `static` at namespace scope in a header gives every
// translation unit its own copy, so state written by one would be invisible to
// the rest.
inline DoublePressDetector DoublePressDetectorKeyboard;
inline DoublePressDetector DoublePressDetectorGamepad;

enum SupportedDevices { kKeyboard = RE::INPUT_DEVICE::kKeyboard, kGamepad = RE::INPUT_DEVICE::kGamepad};

bool IsSupportedDevice(RE::INPUT_DEVICE device);


namespace UI {
    inline std::atomic<RE::INPUT_DEVICE> activeInputDevice{RE::INPUT_DEVICE::kKeyboard};
    void UpdateActiveInputDevice(RE::InputEvent* const* events);

    class KeyBindingCapture {
    public:
        enum class State { Idle, Waiting, Pressed, Complete, Cancelled, Confirming };
        static constexpr unsigned int UnboundKey = 0;

        void Begin(RE::INPUT_DEVICE device);
        void BeginConfirmation();
        bool IsConfirming() const;
        void Reset();
        bool Process(RE::InputEvent* const* events);
        State Poll(unsigned int& key, RE::INPUT_DEVICE displayedDevice);

    private:
        std::mutex mutex;
        std::atomic<State> state{State::Idle};
        RE::INPUT_DEVICE captureDevice = RE::INPUT_DEVICE::kNone;
        RE::INPUT_DEVICE device = RE::INPUT_DEVICE::kNone;
        unsigned int key = UnboundKey;
    };

    inline KeyBindingCapture keyBindingCapture;

    struct InputEvent {
        explicit InputEvent(const RE::ButtonEvent& event) noexcept
            : eventType(event.GetEventType()),
              device(event.GetDevice()),
              keyCode(event.GetIDCode()),
              value(event.Value()),
              heldDuration(event.HeldDuration()) {}

        explicit InputEvent(const RE::ThumbstickEvent& event) noexcept
            : eventType(event.GetEventType()),
              device(event.GetDevice()),
              thumbstickLeft(event.IsLeft()),
              thumbstickX(event.xValue),
              thumbstickY(event.yValue) {}

        explicit InputEvent(const RE::CharEvent& event) noexcept
            : eventType(event.GetEventType()), device(event.GetDevice()), keyCode(event.keyCode) {}

        [[nodiscard]] bool IsPressed() const noexcept { return value > 0.0f; }
        [[nodiscard]] bool IsDown() const noexcept { return IsPressed() && heldDuration == 0.0f; }

        RE::INPUT_EVENT_TYPE eventType;
        RE::INPUT_DEVICE device;
        std::uint32_t keyCode{0};
        float value{0.0f};
        float heldDuration{0.0f};
        bool thumbstickLeft{false};
        float thumbstickX{0.0f};
        float thumbstickY{0.0f};
    };

    struct InputBatch {
        std::vector<InputEvent> inputEvents;
        std::vector<RE::INPUT_DEVICE> deviceChanges;
        bool pageClosed{false};
    };

    void AddToInputBatch(InputBatch& inputBatch, RE::InputEvent* const* a_event, bool capturingBinding = false);
    void AddToInputBatchQueue(InputBatch& inputBatch);
    void ConsumeInputBatchQueue();
}
