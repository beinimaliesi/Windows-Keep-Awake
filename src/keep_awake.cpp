#include "keep_awake.h"

namespace {

// SetThreadExecutionState 的持续状态理论上一直有效，定期重申可覆盖电源策略变化等边界情况。
constexpr ULONGLONG kExecutionStateRefreshMs = 30ULL * 1000;

// 50 秒留出余量，低于常见的 1 分钟最小空闲超时，避免 WM_TIMER 合并或延迟导致错过。
constexpr ULONGLONG kKeySimulationIntervalMs = 50ULL * 1000;

// 30 秒一次 1 像素往返，足以抢在常见空闲超时之前重置计时器，同时尽量降低打扰。
constexpr ULONGLONG kMouseJiggleIntervalMs = 30ULL * 1000;

wchar_t kPowerRequestReason[] = L"Keep Awake 正在保持系统与显示器唤醒";

class ThreadExecutionStateStrategy final : public KeepAwakeStrategy {
public:
    bool Start() override {
        if (!Apply()) {
            return false;
        }
        active_ = true;
        refreshFailed_ = false;
        lastApplyTick_ = ::GetTickCount64();
        return true;
    }

    void Stop() override {
        if (active_) {
            ::SetThreadExecutionState(ES_CONTINUOUS);
            active_ = false;
        }
        refreshFailed_ = false;
    }

    void Tick() override {
        if (!active_) {
            return;
        }
        const ULONGLONG now = ::GetTickCount64();
        if (now - lastApplyTick_ < kExecutionStateRefreshMs) {
            return;
        }
        lastApplyTick_ = now;
        refreshFailed_ = !Apply();
    }

    void Reapply() override {
        if (active_) {
            lastApplyTick_ = ::GetTickCount64();
            refreshFailed_ = !Apply();
        }
    }

    PCWSTR RuntimeWarning() const override {
        return refreshFailed_ ? L"周期重申失败，保活可能已失效" : nullptr;
    }

private:
    static bool Apply() {
        return ::SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) != 0;
    }

    bool active_ = false;
    bool refreshFailed_ = false;
    ULONGLONG lastApplyTick_ = 0;
};

class PowerRequestStrategy final : public KeepAwakeStrategy {
public:
    ~PowerRequestStrategy() override { Stop(); }

    bool Start() override {
        Stop();

        POWER_REQUEST_CONTEXT context{};
        context.Version = POWER_REQUEST_CONTEXT_VERSION;
        context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        context.Reason.SimpleReasonString = kPowerRequestReason;

        request_ = ::PowerCreateRequest(&context);
        if (request_ == nullptr || request_ == INVALID_HANDLE_VALUE) {
            request_ = nullptr;
            return false;
        }
        if (!::PowerSetRequest(request_, PowerRequestSystemRequired)) {
            ::CloseHandle(request_);
            request_ = nullptr;
            return false;
        }
        systemActive_ = true;
        // 显示器请求失败时仍保留系统请求，至少保证不休眠，并在界面提示降级状态。
        displayActive_ = ::PowerSetRequest(request_, PowerRequestDisplayRequired) != FALSE;
        return true;
    }

    void Stop() override {
        if (request_) {
            ::PowerClearRequest(request_, PowerRequestSystemRequired);
            ::PowerClearRequest(request_, PowerRequestDisplayRequired);
            ::CloseHandle(request_);
            request_ = nullptr;
        }
        systemActive_ = false;
        displayActive_ = false;
    }

    void Tick() override {}

    void Reapply() override {
        if (request_) {
            systemActive_ = ::PowerSetRequest(request_, PowerRequestSystemRequired) != FALSE;
            displayActive_ = ::PowerSetRequest(request_, PowerRequestDisplayRequired) != FALSE;
        }
    }

    PCWSTR RuntimeWarning() const override {
        if (!systemActive_) {
            return L"系统电源请求失败，保活已失效";
        }
        if (!displayActive_) {
            return L"显示器保持请求失败，仅能阻止系统休眠";
        }
        return nullptr;
    }

private:
    HANDLE request_ = nullptr;
    bool systemActive_ = false;
    bool displayActive_ = false;
};

class KeySimulationStrategy final : public KeepAwakeStrategy {
public:
    bool Start() override {
        lastSendTick_ = ::GetTickCount64();
        sendFailed_ = !SendF15();
        return !sendFailed_;
    }

    void Stop() override {
        lastSendTick_ = 0;
        sendFailed_ = false;
    }

    void Tick() override {
        const ULONGLONG now = ::GetTickCount64();
        if (now - lastSendTick_ < kKeySimulationIntervalMs) {
            return;
        }
        lastSendTick_ = now;
        sendFailed_ = !SendF15();
    }

    PCWSTR RuntimeWarning() const override {
        return sendFailed_ ? L"按键注入失败，可能无法保持唤醒" : nullptr;
    }

private:
    static bool SendF15() {
        INPUT inputs[2]{};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wVk = VK_F15;
        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wVk = VK_F15;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;

        if (::SendInput(2, inputs, sizeof(INPUT)) == 2) {
            return true;
        }

        // 部分注入时补发一次抬起，避免系统认为 F15 仍处于按下状态。
        INPUT release{};
        release.type = INPUT_KEYBOARD;
        release.ki.wVk = VK_F15;
        release.ki.dwFlags = KEYEVENTF_KEYUP;
        ::SendInput(1, &release, sizeof(INPUT));
        return false;
    }

    ULONGLONG lastSendTick_ = 0;
    bool sendFailed_ = false;
};

class MouseJiggleStrategy final : public KeepAwakeStrategy {
public:
    bool Start() override {
        lastSendTick_ = ::GetTickCount64();
        sendFailed_ = false;
        return true;
    }

    void Stop() override {
        lastSendTick_ = 0;
        sendFailed_ = false;
    }

    void Tick() override {
        const ULONGLONG now = ::GetTickCount64();
        if (now - lastSendTick_ < kMouseJiggleIntervalMs) {
            return;
        }
        lastSendTick_ = now;
        sendFailed_ = !Jiggle();
    }

    PCWSTR RuntimeWarning() const override {
        return sendFailed_ ? L"鼠标注入失败，可能无法保持唤醒" : nullptr;
    }

private:
    // 先 +1 像素再 -1 像素，净位移为零，但仍会产生鼠标输入事件并重置空闲计时器。
    static bool Jiggle() {
        INPUT inputs[2]{};
        inputs[0].type = INPUT_MOUSE;
        inputs[0].mi.dx = 1;
        inputs[0].mi.dwFlags = MOUSEEVENTF_MOVE;
        inputs[1].type = INPUT_MOUSE;
        inputs[1].mi.dx = -1;
        inputs[1].mi.dwFlags = MOUSEEVENTF_MOVE;
        return ::SendInput(2, inputs, sizeof(INPUT)) == 2;
    }

    ULONGLONG lastSendTick_ = 0;
    bool sendFailed_ = false;
};

}  // namespace

std::unique_ptr<KeepAwakeStrategy> CreateKeepAwakeStrategy(KeepAwakeMode mode) {
    switch (mode) {
        case KeepAwakeMode::ThreadExecutionState:
            return std::make_unique<ThreadExecutionStateStrategy>();
        case KeepAwakeMode::PowerRequest:
            return std::make_unique<PowerRequestStrategy>();
        case KeepAwakeMode::KeySimulation:
            return std::make_unique<KeySimulationStrategy>();
        case KeepAwakeMode::MouseJiggle:
            return std::make_unique<MouseJiggleStrategy>();
    }
    return nullptr;
}
