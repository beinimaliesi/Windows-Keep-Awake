#include <windows.h>
#include <commctrl.h>
#include <objidl.h>
#include <gdiplus.h>

#include "main_window.h"

namespace {

// Local\ 前缀使单例按登录会话隔离；同一用户的不同会话可以各自运行。
constexpr wchar_t kSingleInstanceMutexName[] = L"Local\\KeepAwake.SingleInstance";
constexpr int kFindWindowAttempts = 20;
constexpr DWORD kFindWindowRetryMs = 50;

BOOL CALLBACK FindMainWindowProc(HWND hwnd, LPARAM lParam) {
    wchar_t className[64]{};
    if (::GetClassNameW(hwnd, className, static_cast<int>(ARRAYSIZE(className))) > 0 &&
        ::lstrcmpiW(className, kMainWindowClass) == 0) {
        *reinterpret_cast<HWND*>(lParam) = hwnd;
        return FALSE;
    }
    return TRUE;
}

HWND FindExistingMainWindow() {
    HWND result = nullptr;
    ::EnumWindows(&FindMainWindowProc, reinterpret_cast<LPARAM>(&result));
    return result;
}

void ActivateExistingInstance() {
    // 第一实例可能仍在创建窗口，短暂重试后再放弃激活。
    HWND existing = nullptr;
    for (int attempt = 0; attempt < kFindWindowAttempts && existing == nullptr; ++attempt) {
        existing = FindExistingMainWindow();
        if (existing == nullptr) {
            ::Sleep(kFindWindowRetryMs);
        }
    }
    if (existing == nullptr) {
        return;
    }

    ::ShowWindow(existing, ::IsIconic(existing) ? SW_RESTORE : SW_SHOW);

    // 新进程通常没有前台权限；临时附加到当前前台线程后再尝试激活。
    const HWND foreground = ::GetForegroundWindow();
    const DWORD foregroundThread =
        foreground != nullptr ? ::GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD currentThread = ::GetCurrentThreadId();
    const bool attached =
        foregroundThread != 0 && foregroundThread != currentThread &&
        ::AttachThreadInput(currentThread, foregroundThread, TRUE) != FALSE;

    if (!::SetForegroundWindow(existing)) {
        ::BringWindowToTop(existing);
    }
    if (attached) {
        ::AttachThreadInput(currentThread, foregroundThread, FALSE);
    }

    // 仍无法激活时闪烁任务栏，至少提示用户已有实例。
    if (::GetForegroundWindow() != existing) {
        FLASHWINFO flash{};
        flash.cbSize = sizeof(flash);
        flash.hwnd = existing;
        flash.dwFlags = FLASHW_ALL | FLASHW_TIMERNOFG;
        ::FlashWindowEx(&flash);
    }
}

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle) : handle_(handle) {}
    ~ScopedHandle() {
        if (handle_ != nullptr) {
            ::CloseHandle(handle_);
        }
    }

    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

private:
    HANDLE handle_;
};

}  // namespace

// DPI 感知与 Common Controls v6 由 assets/app.manifest 声明，进程启动时即生效。
int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int) {
    ::SetLastError(ERROR_SUCCESS);
    const HANDLE instanceMutex = ::CreateMutexW(nullptr, FALSE, kSingleInstanceMutexName);
    const DWORD mutexError = ::GetLastError();
    ScopedHandle instanceMutexGuard(instanceMutex);

    if (instanceMutex == nullptr) {
        wchar_t errorMessage[256]{};
        swprintf_s(errorMessage, L"无法创建单实例互斥量。错误码：%lu", mutexError);
        MessageBoxW(nullptr, errorMessage, L"Keep Awake", MB_ICONERROR | MB_OK);
        return 1;
    }

    if (mutexError == ERROR_ALREADY_EXISTS) {
        ActivateExistingInstance();
        return 0;
    }

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);

    Gdiplus::GdiplusStartupInput startupInput;
    ULONG_PTR gdiplusToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiplusToken, &startupInput, nullptr) != Gdiplus::Ok) {
        MessageBoxW(nullptr, L"GDI+ 初始化失败，程序无法启动。", L"Keep Awake",
                    MB_ICONERROR | MB_OK);
        return 1;
    }

    int exitCode = 0;
    {
        MainWindow window(instance);
        if (window.Create()) {
            MSG message{};
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                // 让 Tab 在单选按钮之间导航；主窗口聚焦时由 WM_KEYDOWN 处理空格/回车。
                const bool mainWindowKey =
                    GetFocus() == window.hwnd() && message.message == WM_KEYDOWN &&
                    (message.wParam == VK_SPACE || message.wParam == VK_RETURN);
                if (mainWindowKey || !IsDialogMessageW(window.hwnd(), &message)) {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            exitCode = static_cast<int>(message.wParam);
        } else {
            MessageBoxW(nullptr, L"窗口创建失败，程序无法启动。", L"Keep Awake",
                        MB_ICONERROR | MB_OK);
            exitCode = 1;
        }
    }

    Gdiplus::GdiplusShutdown(gdiplusToken);
    return exitCode;
}
