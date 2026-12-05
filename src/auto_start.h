#pragma once

#include <string>

// 开机自启状态。条目可能指向另一个 exe（便携版被移动或存在旧安装）。
enum class AutoStartState {
    Disabled,
    Enabled,
    RegisteredElsewhere,
};

// 查询当前用户 Run 键中是否已注册本程序；条目指向其他路径时返回 RegisteredElsewhere。
AutoStartState QueryAutoStart();

// 写入或删除当前用户 Run 键中的自启条目。
// 失败时返回 false，并通过 errorMessage 返回可直接展示的错误描述。
bool SetAutoStartEnabled(bool enabled, std::wstring* errorMessage);
