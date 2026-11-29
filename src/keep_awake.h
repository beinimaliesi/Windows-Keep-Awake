#pragma once

#include <windows.h>

#include <memory>

enum class KeepAwakeMode {
    ThreadExecutionState = 0,
    PowerRequest = 1,
    KeySimulation = 2,
    MouseJiggle = 3,
};

// 保持唤醒策略的统一接口：Start 开始生效，Stop 释放资源，Tick 由 UI 定时器每秒驱动。
class KeepAwakeStrategy {
public:
    virtual ~KeepAwakeStrategy() = default;

    virtual bool Start() = 0;
    virtual void Stop() = 0;
    virtual void Tick() = 0;

    // 系统从睡眠恢复或电源状态变化后调用，用于重新声明保活状态。
    virtual void Reapply() {}

    // 返回非空字符串表示当前方式未完全生效（例如输入注入被系统阻断、显示器请求失败）。
    virtual PCWSTR RuntimeWarning() const { return nullptr; }
};

std::unique_ptr<KeepAwakeStrategy> CreateKeepAwakeStrategy(KeepAwakeMode mode);
