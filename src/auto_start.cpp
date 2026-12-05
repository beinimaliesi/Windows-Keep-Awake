#include "auto_start.h"

#include <windows.h>

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kValueName[] = L"Keep Awake";
// 微软文档规定 Run 键的数据值是不超过 260 个字符的命令行。
constexpr size_t kMaxRunCommandLineChars = 260;

class ScopedKey {
public:
    ~ScopedKey() {
        if (key_ != nullptr) {
            RegCloseKey(key_);
        }
    }

    ScopedKey(const ScopedKey&) = delete;
    ScopedKey& operator=(const ScopedKey&) = delete;
    ScopedKey() = default;

    HKEY* address() { return &key_; }
    HKEY get() const { return key_; }

private:
    HKEY key_ = nullptr;
};

std::wstring ExecutablePath() {
    DWORD capacity = MAX_PATH;
    for (;;) {
        std::wstring path(capacity, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), capacity);
        if (length == 0) {
            return {};
        }
        if (length < capacity) {
            path.resize(length);
            return path;
        }
        // 超过 Windows 支持的路径长度上限时放弃，避免无限扩容。
        if (capacity >= 0x8000) {
            return {};
        }
        capacity *= 2;
    }
}

// Run 值按命令行解析，路径含空格时必须加双引号。
std::wstring QuotedCommandLine(const std::wstring& executablePath) {
    return L"\"" + executablePath + L"\"";
}

std::wstring FormatRegistryError(LSTATUS status) {
    wchar_t buffer[512]{};
    const DWORD length =
        FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, status,
                       0, buffer, ARRAYSIZE(buffer), nullptr);
    std::wstring message = length > 0 ? std::wstring(buffer, length) : std::wstring();
    while (!message.empty() &&
           (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' ')) {
        message.pop_back();
    }
    if (message.empty()) {
        message = L"未知错误";
    }

    wchar_t code[32]{};
    swprintf_s(code, L"（错误码 %lu）", status);
    return message + code;
}

}  // namespace

AutoStartState QueryAutoStart() {
    ScopedKey key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, key.address()) !=
        ERROR_SUCCESS) {
        return AutoStartState::Disabled;
    }

    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(key.get(), kValueName, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) {
        return AutoStartState::Disabled;
    }
    if ((type != REG_SZ && type != REG_EXPAND_SZ) || size < sizeof(wchar_t)) {
        return AutoStartState::RegisteredElsewhere;
    }

    std::wstring value(size / sizeof(wchar_t), L'\0');
    if (RegQueryValueExW(key.get(), kValueName, nullptr, &type,
                         reinterpret_cast<BYTE*>(value.data()), &size) != ERROR_SUCCESS) {
        return AutoStartState::Disabled;
    }
    value.resize(size / sizeof(wchar_t));
    while (!value.empty() && value.back() == L'\0') {
        value.pop_back();
    }

    const std::wstring expected = QuotedCommandLine(ExecutablePath());
    if (CompareStringOrdinal(value.c_str(), static_cast<int>(value.size()), expected.c_str(),
                             static_cast<int>(expected.size()), TRUE) == CSTR_EQUAL) {
        return AutoStartState::Enabled;
    }
    return AutoStartState::RegisteredElsewhere;
}

bool SetAutoStartEnabled(bool enabled, std::wstring* errorMessage) {
    if (!enabled) {
        ScopedKey key;
        LSTATUS status = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE,
                                       key.address());
        if (status == ERROR_FILE_NOT_FOUND) {
            return true;
        }
        if (status != ERROR_SUCCESS) {
            if (errorMessage != nullptr) {
                *errorMessage = FormatRegistryError(status);
            }
            return false;
        }

        status = RegDeleteValueW(key.get(), kValueName);
        if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND) {
            if (errorMessage != nullptr) {
                *errorMessage = FormatRegistryError(status);
            }
            return false;
        }
        return true;
    }

    const std::wstring executablePath = ExecutablePath();
    if (executablePath.empty()) {
        if (errorMessage != nullptr) {
            *errorMessage = L"无法获取当前程序路径";
        }
        return false;
    }

    const std::wstring command = QuotedCommandLine(executablePath);
    if (command.size() > kMaxRunCommandLineChars) {
        if (errorMessage != nullptr) {
            *errorMessage = L"程序路径过长，无法写入开机自启项（命令行上限 260 个字符）";
        }
        return false;
    }

    ScopedKey key;
    LSTATUS status =
        RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_SET_VALUE, nullptr, key.address(), nullptr);
    if (status != ERROR_SUCCESS) {
        if (errorMessage != nullptr) {
            *errorMessage = FormatRegistryError(status);
        }
        return false;
    }

    status = RegSetValueExW(key.get(), kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(command.c_str()),
                            static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    if (status != ERROR_SUCCESS) {
        if (errorMessage != nullptr) {
            *errorMessage = FormatRegistryError(status);
        }
        return false;
    }
    return true;
}
