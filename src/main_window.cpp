#include "main_window.h"

#include "auto_start.h"
#include "resource.h"

#include <commctrl.h>
#include <windowsx.h>

#include <cstdio>
#include <string>
#include <utility>

namespace {

constexpr wchar_t kWindowTitle[] = L"Keep Awake";

constexpr int kClientWidthDip = 440;
constexpr int kClientHeightDip = 504;

constexpr int kRadioFirstId = 1001;
constexpr int kRadioCount = 4;
constexpr int kAutoStartCheckboxId = 1005;
constexpr UINT_PTR kTickTimerId = 1;

constexpr int kMarginDip = 28;
constexpr int kContentWidthDip = 384;

constexpr int kRadioLeftDip = kMarginDip + 8;
constexpr int kRadioTopDip = 236;
constexpr int kRadioWidthDip = kContentWidthDip - 16;
constexpr int kRadioHeightDip = 40;

constexpr int kAutoStartTopDip = 412;
constexpr int kFooterTopDip = 466;

const wchar_t* const kRadioLabels[kRadioCount] = {
    L"线程保活",
    L"电源管理控制",
    L"按键模拟保活",
    L"鼠标微动保活",
};

constexpr wchar_t kAutoStartLabel[] = L"开机自启";

// Material 视觉语言：纯色底、8px 圆角、1px 描边替代投影，字重统一 Regular。
const Gdiplus::Color kBackground(248, 249, 250);
const Gdiplus::Color kCardFill(255, 255, 255);
const Gdiplus::Color kCardBorder(218, 220, 224);
const Gdiplus::Color kCardBorderHover(189, 193, 198);
const Gdiplus::Color kDivider(218, 220, 224);
const Gdiplus::Color kRowHover(241, 243, 244);
const Gdiplus::Color kRowSelected(232, 240, 254);
const Gdiplus::Color kTextPrimary(32, 33, 36);
const Gdiplus::Color kTextSecondary(95, 99, 104);
const Gdiplus::Color kAccent(26, 115, 232);
const Gdiplus::Color kError(217, 48, 37);
const Gdiplus::Color kSwitchOff(224, 224, 224);
const Gdiplus::Color kSwitchOffBorder(128, 134, 139);
const Gdiplus::Color kSwitchKnob(255, 255, 255);
const Gdiplus::Color kRadioRing(95, 99, 104);

constexpr float kCardRadius = 8.0f;
constexpr float kRowRadius = 8.0f;

const Gdiplus::RectF kCardRect(28.0f, 94.0f, 384.0f, 92.0f);
const Gdiplus::RectF kSwitchRect(330.0f, 123.0f, 52.0f, 32.0f);
const Gdiplus::RectF kOptionsRect(28.0f, 230.0f, 384.0f, 172.0f);
const Gdiplus::RectF kAutoStartCardRect(28.0f, 410.0f, 384.0f, 44.0f);

HICON LoadAppIcon(HINSTANCE instance, int width, int height) {
    return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                          width, height, LR_DEFAULTCOLOR | LR_SHARED));
}

// Windows 11 专用属性：统一浅色标题栏、圆角并去掉 DWM 的 1px 深色边框。
// 通过动态加载保持 Windows 10 兼容；不支持的属性会被系统忽略。
void ApplyWindowFrameStyle(HWND hwnd) {
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE dwmapi = LoadLibraryW(L"dwmapi.dll");
    if (!dwmapi) {
        return;
    }
    const auto setAttribute = reinterpret_cast<DwmSetWindowAttributeFn>(
        GetProcAddress(dwmapi, "DwmSetWindowAttribute"));
    if (setAttribute) {
        constexpr DWORD kImmersiveDarkMode = 20;
        constexpr DWORD kWindowCornerPreference = 33;
        constexpr DWORD kBorderColor = 34;
        constexpr DWORD kCaptionColor = 35;
        constexpr DWORD kTextColor = 36;
        constexpr DWORD kCornerRound = 2;
        constexpr COLORREF kColorNone = 0xFFFFFFFE;

        const BOOL darkMode = FALSE;
        setAttribute(hwnd, kImmersiveDarkMode, &darkMode, sizeof(darkMode));

        const DWORD corner = kCornerRound;
        setAttribute(hwnd, kWindowCornerPreference, &corner, sizeof(corner));

        const COLORREF borderColor = kColorNone;
        setAttribute(hwnd, kBorderColor, &borderColor, sizeof(borderColor));

        const COLORREF captionColor = RGB(248, 249, 250);
        setAttribute(hwnd, kCaptionColor, &captionColor, sizeof(captionColor));

        const COLORREF textColor = RGB(32, 33, 36);
        setAttribute(hwnd, kTextColor, &textColor, sizeof(textColor));
    }
    FreeLibrary(dwmapi);
}

void AddRoundedRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
    const float diameter = radius * 2.0f;
    path.AddArc(rect.X, rect.Y, diameter, diameter, 180.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.Y, diameter, diameter, 270.0f, 90.0f);
    path.AddArc(rect.GetRight() - diameter, rect.GetBottom() - diameter, diameter, diameter, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.GetBottom() - diameter, diameter, diameter, 90.0f, 90.0f);
    path.CloseFigure();
}

// Material 卡片：白底 + 1px 圆角描边，不使用投影。
void DrawCard(Gdiplus::Graphics& graphics, const Gdiplus::RectF& rect, float radius,
              const Gdiplus::Color& borderColor) {
    Gdiplus::GraphicsPath path;
    AddRoundedRect(path, rect, radius);
    Gdiplus::SolidBrush fill(kCardFill);
    graphics.FillPath(&fill, &path);
    // 描边内缩半个像素，避免线宽跨越矩形边界后左右不对称。
    Gdiplus::RectF strokeRect(rect.X + 0.5f, rect.Y + 0.5f, rect.Width - 1.0f,
                              rect.Height - 1.0f);
    Gdiplus::GraphicsPath strokePath;
    AddRoundedRect(strokePath, strokeRect, radius);
    Gdiplus::Pen pen(borderColor, 1.0f);
    graphics.DrawPath(&pen, &strokePath);
}

void DrawTextLine(Gdiplus::Graphics& graphics, const std::wstring& text,
                  const Gdiplus::Font& font, const Gdiplus::Color& color,
                  const Gdiplus::RectF& rect) {
    Gdiplus::SolidBrush brush(color);
    Gdiplus::StringFormat format;
    format.SetAlignment(Gdiplus::StringAlignmentNear);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    format.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    graphics.DrawString(text.c_str(), static_cast<INT>(text.size()), &font, rect, &format, &brush);
}

std::wstring FormatElapsed(ULONGLONG elapsedMs) {
    const ULONGLONG totalSeconds = elapsedMs / 1000;
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%02llu:%02llu:%02llu", totalSeconds / 3600,
               (totalSeconds / 60) % 60, totalSeconds % 60);
    return buffer;
}

RECT WorkAreaForMonitor(HWND hwnd) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info)) {
        return info.rcWork;
    }

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    return workArea;
}

RECT WorkAreaForPoint(POINT point) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    const HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY);
    if (monitor != nullptr && GetMonitorInfoW(monitor, &info)) {
        return info.rcWork;
    }

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    return workArea;
}

PCWSTR ModeDescription(KeepAwakeMode mode) {
    switch (mode) {
        case KeepAwakeMode::ThreadExecutionState:
            return L"直接阻止系统休眠与屏幕关闭";
        case KeepAwakeMode::PowerRequest:
            return L"通过电源请求保持唤醒，兼容现代待机";
        case KeepAwakeMode::KeySimulation:
            return L"定期模拟一次按键，重置系统空闲计时";
        case KeepAwakeMode::MouseJiggle:
            return L"定期微动鼠标，重置系统空闲计时";
    }
    return L"";
}

}  // namespace

MainWindow::MainWindow(HINSTANCE instance) : instance_(instance) {}

MainWindow::~MainWindow() {
    DestroyFonts();
}

bool MainWindow::Create() {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = &MainWindow::WndProc;
    windowClass.hInstance = instance_;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadAppIcon(instance_, GetSystemMetrics(SM_CXICON),
                                    GetSystemMetrics(SM_CYICON));
    windowClass.hIconSm = LoadAppIcon(instance_, GetSystemMetrics(SM_CXSMICON),
                                      GetSystemMetrics(SM_CYSMICON));
    windowClass.lpszClassName = kMainWindowClass;
    if (!RegisterClassExW(&windowClass)) {
        return false;
    }

    const UINT dpi = GetDpiForSystem();
    RECT windowRect{0, 0, MulDiv(kClientWidthDip, dpi, 96), MulDiv(kClientHeightDip, dpi, 96)};
    const DWORD style =
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRectExForDpi(&windowRect, style, FALSE, 0, dpi);

    POINT cursor{};
    GetCursorPos(&cursor);
    const RECT workArea = WorkAreaForPoint(cursor);
    const int width = windowRect.right - windowRect.left;
    const int height = windowRect.bottom - windowRect.top;
    const int x = workArea.left + (workArea.right - workArea.left - width) / 2;
    const int y = workArea.top + (workArea.bottom - workArea.top - height) / 2;

    hwnd_ = CreateWindowExW(WS_EX_CONTROLPARENT, kMainWindowClass, kWindowTitle, style, x, y, width,
                            height, nullptr, nullptr, instance_, this);
    if (!hwnd_) {
        return false;
    }

    ApplyWindowFrameStyle(hwnd_);

    // 窗口创建完成后才能拿到目标显示器的实际 DPI，据此设定客户区尺寸。
    ResizeToClientDip(GetDpiForWindow(hwnd_));

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<MainWindow*>(
            reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
    return self->HandleMessage(message, wParam, lParam);
}

LRESULT MainWindow::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE:
            OnCreate();
            return 0;
        case WM_CLOSE:
            if (ConfirmClose()) {
                DestroyWindow(hwnd_);
            }
            return 0;
        case WM_DESTROY:
            OnDestroy();
            PostQuitMessage(0);
            return 0;
        case WM_PAINT:
            OnPaint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DRAWITEM:
            OnDrawItem(*reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
            return TRUE;
        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;
        case WM_COMMAND:
            OnCommand(LOWORD(wParam), HIWORD(wParam));
            return 0;
        case WM_TIMER:
            if (wParam == kTickTimerId) {
                OnTick();
                return 0;
            }
            break;
        case WM_POWERBROADCAST:
            OnPowerBroadcast(wParam);
            return TRUE;
        case WM_LBUTTONUP:
            OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSEMOVE:
            OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            OnMouseLeave();
            return 0;
        case WM_KEYDOWN:
            // 忽略按键自动重复，避免长按 Space/Enter 反复切换。
            if ((wParam == VK_SPACE || wParam == VK_RETURN) && (lParam & 0x40000000) == 0) {
                ToggleAwake();
                return 0;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void MainWindow::OnCreate() {
    dpi_ = GetDpiForWindow(hwnd_);
    UpdateWindowIcon(dpi_);
    CreateFonts();

    for (int i = 0; i < kRadioCount; ++i) {
        radios_[i] = CreateWindowExW(
            0, L"BUTTON", kRadioLabels[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0,
            0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRadioFirstId + i)),
            instance_, nullptr);
        if (radios_[i]) {
            SetWindowSubclass(radios_[i], &MainWindow::RadioSubclassProc,
                              static_cast<UINT_PTR>(kRadioFirstId + i),
                              reinterpret_cast<DWORD_PTR>(this));
        }
    }

    autoStartCheckbox_ = CreateWindowExW(
        0, L"BUTTON", kAutoStartLabel,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW | BS_AUTOCHECKBOX, 0, 0, 0,
        0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kAutoStartCheckboxId)), instance_,
        nullptr);
    if (autoStartCheckbox_) {
        SetWindowSubclass(autoStartCheckbox_, &MainWindow::AutoStartSubclassProc,
                          static_cast<UINT_PTR>(kAutoStartCheckboxId),
                          reinterpret_cast<DWORD_PTR>(this));
    }

    autoStart_ = QueryAutoStart() == AutoStartState::Enabled;
    if (autoStartCheckbox_) {
        SendMessageW(autoStartCheckbox_, BM_SETCHECK, autoStart_ ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    Layout();
    UpdateStatusText();
    StartAwake();
}

bool MainWindow::ConfirmClose() {
    const bool active = awake_;
    const wchar_t* message =
        active ? L"正在保持系统唤醒。\n\n关闭窗口将停止保持，系统将恢复原有电源设置。\n确定要关闭吗？"
               : L"确定要关闭 Keep Awake 吗？";
    const UINT type = (active ? MB_ICONWARNING : MB_ICONQUESTION) | MB_YESNO | MB_DEFBUTTON2;
    return MessageBoxW(hwnd_, message, L"Keep Awake", type) == IDYES;
}

void MainWindow::OnDestroy() {
    StopAwake();
    DestroyFonts();
}

void MainWindow::OnPaint() {
    PAINTSTRUCT paint{};
    HDC hdc = BeginPaint(hwnd_, &paint);
    if (hdc == nullptr) {
        return;
    }

    RECT client{};
    if (!GetClientRect(hwnd_, &client) || client.right <= 0 || client.bottom <= 0) {
        EndPaint(hwnd_, &paint);
        return;
    }

    HDC memoryDc = CreateCompatibleDC(hdc);
    if (memoryDc == nullptr) {
        EndPaint(hwnd_, &paint);
        return;
    }

    HBITMAP bitmap = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    if (bitmap == nullptr) {
        DeleteDC(memoryDc);
        EndPaint(hwnd_, &paint);
        return;
    }

    HGDIOBJ previousBitmap = SelectObject(memoryDc, bitmap);
    if (previousBitmap == nullptr || previousBitmap == HGDI_ERROR) {
        DeleteObject(bitmap);
        DeleteDC(memoryDc);
        EndPaint(hwnd_, &paint);
        return;
    }

    {
        Gdiplus::Graphics graphics(memoryDc);
        if (graphics.GetLastStatus() == Gdiplus::Ok) {
            graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            // 兼容位图初始为黑色；先填底色，避免缩放绘制在边缘反锯齿时露出黑线。
            graphics.Clear(kBackground);
            const Gdiplus::REAL scale = static_cast<Gdiplus::REAL>(dpi_) / 96.0f;
            graphics.ScaleTransform(scale, scale);
            PaintContent(graphics);
        }
    }
    BitBlt(hdc, 0, 0, client.right, client.bottom, memoryDc, 0, 0, SRCCOPY);

    SelectObject(memoryDc, previousBitmap);
    DeleteObject(bitmap);
    DeleteDC(memoryDc);
    EndPaint(hwnd_, &paint);
}

void MainWindow::OnDrawItem(const DRAWITEMSTRUCT& item) {
    if (item.CtlID == kAutoStartCheckboxId) {
        DrawAutoStartItem(item);
        return;
    }
    if (item.CtlID < kRadioFirstId || item.CtlID >= kRadioFirstId + kRadioCount) {
        return;
    }
    const int index = static_cast<int>(item.CtlID) - kRadioFirstId;
    const bool selected = static_cast<int>(mode_) == index;
    const bool hovered = hoveredRadio_ == index;

    {
        Gdiplus::Graphics graphics(item.hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        const Gdiplus::REAL scale = static_cast<Gdiplus::REAL>(dpi_) / 96.0f;
        graphics.ScaleTransform(scale, scale);
        graphics.Clear(kCardFill);

        // 行内圆角背景随状态变化：选中 > hover > 透明。
        if (selected || hovered) {
            Gdiplus::GraphicsPath rowPath;
            AddRoundedRect(rowPath,
                           Gdiplus::RectF(4.0f, 2.0f,
                                          static_cast<Gdiplus::REAL>(kRadioWidthDip) - 8.0f,
                                          static_cast<Gdiplus::REAL>(kRadioHeightDip) - 4.0f),
                           kRowRadius);
            Gdiplus::SolidBrush rowBrush(selected ? kRowSelected : kRowHover);
            graphics.FillPath(&rowBrush, &rowPath);
        }

        const Gdiplus::REAL centerX = 22.0f;
        const Gdiplus::REAL centerY = static_cast<Gdiplus::REAL>(kRadioHeightDip) / 2.0f;
        const Gdiplus::REAL radius = 9.0f;
        const Gdiplus::RectF circleRect(centerX - radius, centerY - radius, radius * 2.0f,
                                        radius * 2.0f);

        if (selected) {
            Gdiplus::SolidBrush ringBrush(kAccent);
            graphics.FillEllipse(&ringBrush, circleRect);
            const Gdiplus::REAL dotSize = 7.0f;
            Gdiplus::SolidBrush dotBrush(kSwitchKnob);
            graphics.FillEllipse(&dotBrush,
                                 Gdiplus::RectF(centerX - dotSize / 2.0f,
                                                centerY - dotSize / 2.0f, dotSize, dotSize));
        } else {
            Gdiplus::SolidBrush whiteBrush(kCardFill);
            graphics.FillEllipse(&whiteBrush, circleRect);
            Gdiplus::Pen ring(kRadioRing, 1.5f);
            graphics.DrawEllipse(&ring, circleRect);
        }

        const Gdiplus::REAL textLeft = centerX + radius + 14.0f;
        DrawTextLine(graphics, kRadioLabels[index], *fontOption_, kTextPrimary,
                     Gdiplus::RectF(textLeft, 0.0f,
                                    static_cast<Gdiplus::REAL>(kRadioWidthDip) - textLeft - 12.0f,
                                    static_cast<Gdiplus::REAL>(kRadioHeightDip)));

        // 行间 1px 分割线，最后一行不绘制。
        if (index < kRadioCount - 1) {
            Gdiplus::Pen dividerPen(kDivider, 1.0f);
            const Gdiplus::REAL y = static_cast<Gdiplus::REAL>(kRadioHeightDip) - 0.5f;
            graphics.DrawLine(&dividerPen, textLeft, y,
                              static_cast<Gdiplus::REAL>(kRadioWidthDip) - 4.0f, y);
        }
    }

    // 键盘焦点提示改为 Material 风格的 2px 强调色圆角轮廓。
    if ((item.itemState & ODS_FOCUS) != 0) {
        Gdiplus::Graphics graphics(item.hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const Gdiplus::REAL scale = static_cast<Gdiplus::REAL>(dpi_) / 96.0f;
        graphics.ScaleTransform(scale, scale);
        Gdiplus::GraphicsPath focusPath;
        AddRoundedRect(focusPath,
                       Gdiplus::RectF(3.0f, 1.0f,
                                      static_cast<Gdiplus::REAL>(kRadioWidthDip) - 6.0f,
                                      static_cast<Gdiplus::REAL>(kRadioHeightDip) - 2.0f),
                       kRowRadius);
        Gdiplus::Pen focusPen(kAccent, 2.0f);
        graphics.DrawPath(&focusPen, &focusPath);
    }
}

void MainWindow::DrawAutoStartItem(const DRAWITEMSTRUCT& item) {
    {
        Gdiplus::Graphics graphics(item.hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        const Gdiplus::REAL scale = static_cast<Gdiplus::REAL>(dpi_) / 96.0f;
        graphics.ScaleTransform(scale, scale);
        graphics.Clear(kCardFill);

        if (hoveredAutoStart_) {
            Gdiplus::GraphicsPath rowPath;
            AddRoundedRect(rowPath,
                           Gdiplus::RectF(4.0f, 2.0f,
                                          static_cast<Gdiplus::REAL>(kRadioWidthDip) - 8.0f,
                                          static_cast<Gdiplus::REAL>(kRadioHeightDip) - 4.0f),
                           kRowRadius);
            Gdiplus::SolidBrush rowBrush(kRowHover);
            graphics.FillPath(&rowBrush, &rowPath);
        }

        const Gdiplus::REAL centerX = 22.0f;
        const Gdiplus::REAL centerY = static_cast<Gdiplus::REAL>(kRadioHeightDip) / 2.0f;
        const Gdiplus::REAL boxSize = 18.0f;
        const Gdiplus::RectF boxRect(centerX - boxSize / 2.0f, centerY - boxSize / 2.0f, boxSize,
                                     boxSize);

        Gdiplus::GraphicsPath boxPath;
        AddRoundedRect(boxPath, boxRect, 3.0f);
        if (autoStart_) {
            Gdiplus::SolidBrush boxBrush(kAccent);
            graphics.FillPath(&boxBrush, &boxPath);

            // Material 风格对勾：两段折线，端点收在方框内部。
            Gdiplus::Pen checkPen(kSwitchKnob, 2.0f);
            checkPen.SetStartCap(Gdiplus::LineCapRound);
            checkPen.SetEndCap(Gdiplus::LineCapRound);
            checkPen.SetLineJoin(Gdiplus::LineJoinRound);
            graphics.DrawLine(&checkPen, centerX - 4.5f, centerY,
                              centerX - 1.5f, centerY + 3.0f);
            graphics.DrawLine(&checkPen, centerX - 1.5f, centerY + 3.0f,
                              centerX + 5.0f, centerY - 4.0f);
        } else {
            Gdiplus::SolidBrush boxBrush(kCardFill);
            graphics.FillPath(&boxBrush, &boxPath);
            Gdiplus::Pen boxPen(kRadioRing, 1.5f);
            graphics.DrawPath(&boxPen, &boxPath);
        }

        const Gdiplus::REAL textLeft = centerX + boxSize / 2.0f + 14.0f;
        DrawTextLine(graphics, kAutoStartLabel, *fontOption_, kTextPrimary,
                     Gdiplus::RectF(textLeft, 0.0f,
                                    static_cast<Gdiplus::REAL>(kRadioWidthDip) - textLeft - 12.0f,
                                    static_cast<Gdiplus::REAL>(kRadioHeightDip)));
    }

    if ((item.itemState & ODS_FOCUS) != 0) {
        Gdiplus::Graphics graphics(item.hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const Gdiplus::REAL scale = static_cast<Gdiplus::REAL>(dpi_) / 96.0f;
        graphics.ScaleTransform(scale, scale);
        Gdiplus::GraphicsPath focusPath;
        AddRoundedRect(focusPath,
                       Gdiplus::RectF(3.0f, 1.0f,
                                      static_cast<Gdiplus::REAL>(kRadioWidthDip) - 6.0f,
                                      static_cast<Gdiplus::REAL>(kRadioHeightDip) - 2.0f),
                       kRowRadius);
        Gdiplus::Pen focusPen(kAccent, 2.0f);
        graphics.DrawPath(&focusPen, &focusPath);
    }
}

void MainWindow::PaintContent(Gdiplus::Graphics& graphics) {
    graphics.Clear(kBackground);

    DrawTextLine(graphics, L"Keep Awake", *fontTitle_, kTextPrimary,
                 Gdiplus::RectF(kMarginDip, 20.0f, kContentWidthDip, 36.0f));
    DrawTextLine(graphics, L"保持系统与显示器唤醒", *fontSubtitle_, kTextSecondary,
                 Gdiplus::RectF(kMarginDip, 58.0f, kContentWidthDip, 20.0f));

    DrawCard(graphics, kCardRect, kCardRadius,
             cardHovered_ ? kCardBorderHover : kCardBorder);

    DrawTextLine(graphics, L"保持唤醒", *fontCardTitle_, kTextPrimary,
                 Gdiplus::RectF(48.0f, 110.0f, 240.0f, 28.0f));
    DrawTextLine(graphics, cardStatus_, *fontCardStatus_, StatusColor(),
                 Gdiplus::RectF(48.0f, 140.0f, 268.0f, 20.0f));

    {
        Gdiplus::GraphicsPath trackPath;
        AddRoundedRect(trackPath, kSwitchRect, kSwitchRect.Height / 2.0f);

        if (awake_) {
            Gdiplus::SolidBrush trackBrush(kAccent);
            graphics.FillPath(&trackBrush, &trackPath);
        } else {
            // 未选中态为浅灰轨道 + 深灰描边，符合 Material 3 开关规范。
            Gdiplus::SolidBrush trackBrush(kSwitchOff);
            graphics.FillPath(&trackBrush, &trackPath);
            Gdiplus::Pen trackPen(kSwitchOffBorder, 2.0f);
            graphics.DrawPath(&trackPen, &trackPath);
        }

        // 选中态滑块 24px，未选中态收缩为 16px。
        const Gdiplus::REAL knobSize = awake_ ? 24.0f : 16.0f;
        const Gdiplus::REAL knobX = awake_
                                        ? kSwitchRect.GetRight() - 4.0f - knobSize
                                        : kSwitchRect.X + 8.0f;
        const Gdiplus::REAL knobY =
            kSwitchRect.Y + (kSwitchRect.Height - knobSize) / 2.0f;

        Gdiplus::SolidBrush knobBrush(awake_ ? kSwitchKnob : kSwitchOffBorder);
        graphics.FillEllipse(&knobBrush, Gdiplus::RectF(knobX, knobY, knobSize, knobSize));
    }

    DrawTextLine(graphics, L"保活方式", *fontSection_, kTextSecondary,
                 Gdiplus::RectF(kMarginDip, 204.0f, 200.0f, 20.0f));

    DrawCard(graphics, kOptionsRect, kCardRadius, kCardBorder);

    DrawCard(graphics, kAutoStartCardRect, kCardRadius, kCardBorder);

    DrawTextLine(graphics, modeDescription_, *fontFooter_, kTextSecondary,
                 Gdiplus::RectF(kMarginDip, static_cast<Gdiplus::REAL>(kFooterTopDip),
                                kContentWidthDip, 20.0f));
}

void MainWindow::OnDpiChanged(UINT dpi, const RECT* suggestedRect) {
    dpi_ = dpi;
    UpdateWindowIcon(dpi_);
    CreateFonts();
    Layout();
    if (suggestedRect) {
        SetWindowPos(hwnd_, nullptr, suggestedRect->left, suggestedRect->top,
                     suggestedRect->right - suggestedRect->left,
                     suggestedRect->bottom - suggestedRect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::OnCommand(int controlId, int notification) {
    if (notification != BN_CLICKED) {
        return;
    }
    if (controlId == kAutoStartCheckboxId) {
        // 注册表写入成功后同步内存状态和原生按钮状态。
        const bool requested = !autoStart_;
        std::wstring error;
        if (SetAutoStartEnabled(requested, &error)) {
            autoStart_ = requested;
        } else {
            const std::wstring message = L"设置开机自启失败：\n\n" + error;
            MessageBoxW(hwnd_, message.c_str(), L"Keep Awake", MB_ICONWARNING | MB_OK);
        }
        if (autoStartCheckbox_) {
            SendMessageW(autoStartCheckbox_, BM_SETCHECK,
                         autoStart_ ? BST_CHECKED : BST_UNCHECKED, 0);
            InvalidateRect(autoStartCheckbox_, nullptr, FALSE);
        }
        return;
    }
    if (controlId < kRadioFirstId || controlId >= kRadioFirstId + kRadioCount) {
        return;
    }
    SetMode(static_cast<KeepAwakeMode>(controlId - kRadioFirstId));
}

void MainWindow::OnTick() {
    if (!awake_ || !strategy_) {
        return;
    }
    strategy_->Tick();
    UpdateStatusText();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::OnPowerBroadcast(WPARAM eventType) {
    if (!awake_ || !strategy_) {
        return;
    }
    if (eventType == PBT_APMRESUMEAUTOMATIC || eventType == PBT_APMRESUMESUSPEND ||
        eventType == PBT_APMPOWERSTATUSCHANGE) {
        strategy_->Reapply();
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

RECT MainWindow::CardRectPixels() const {
    RECT card{
        MulDiv(static_cast<int>(kCardRect.X), dpi_, 96),
        MulDiv(static_cast<int>(kCardRect.Y), dpi_, 96),
        MulDiv(static_cast<int>(kCardRect.GetRight()), dpi_, 96),
        MulDiv(static_cast<int>(kCardRect.GetBottom()), dpi_, 96),
    };
    return card;
}

void MainWindow::OnLButtonUp(int x, int y) {
    const RECT card = CardRectPixels();
    const POINT point{x, y};
    if (PtInRect(&card, point)) {
        ToggleAwake();
    }
}

void MainWindow::OnMouseMove(int x, int y) {
    const RECT card = CardRectPixels();
    const POINT point{x, y};
    const bool hovered = PtInRect(&card, point) != FALSE;

    if (hovered) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
    }

    if (hovered != cardHovered_) {
        cardHovered_ = hovered;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    // 首次进入时注册离开通知，之后由 WM_MOUSELEAVE 复位状态。
    if (hovered && !trackingCardLeave_) {
        TRACKMOUSEEVENT track{};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = hwnd_;
        if (TrackMouseEvent(&track)) {
            trackingCardLeave_ = true;
        }
    }
}

void MainWindow::OnMouseLeave() {
    trackingCardLeave_ = false;
    if (cardHovered_) {
        cardHovered_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

int MainWindow::RadioIndexForHandle(HWND hwnd) const {
    for (int i = 0; i < kRadioCount; ++i) {
        if (radios_[i] == hwnd) {
            return i;
        }
    }
    return -1;
}

LRESULT CALLBACK MainWindow::RadioSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                               LPARAM lParam, UINT_PTR, DWORD_PTR refData) {
    auto* self = reinterpret_cast<MainWindow*>(refData);
    if (self == nullptr) {
        return DefSubclassProc(hwnd, message, wParam, lParam);
    }

    switch (message) {
        case WM_MOUSEMOVE: {
            const int index = self->RadioIndexForHandle(hwnd);
            if (index >= 0 && self->hoveredRadio_ != index) {
                const int previous = self->hoveredRadio_;
                self->hoveredRadio_ = index;
                if (previous >= 0 && self->radios_[previous]) {
                    InvalidateRect(self->radios_[previous], nullptr, FALSE);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            // 子按钮需要独立的离开通知，父窗口的 TME_LEAVE 不覆盖子窗口区域。
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = hwnd;
            TrackMouseEvent(&track);
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            break;
        }
        case WM_MOUSELEAVE: {
            const int index = self->RadioIndexForHandle(hwnd);
            if (index >= 0 && self->hoveredRadio_ == index) {
                self->hoveredRadio_ = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &MainWindow::RadioSubclassProc,
                                 static_cast<UINT_PTR>(GetDlgCtrlID(hwnd)));
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK MainWindow::AutoStartSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                                   LPARAM lParam, UINT_PTR, DWORD_PTR refData) {
    auto* self = reinterpret_cast<MainWindow*>(refData);
    if (self == nullptr) {
        return DefSubclassProc(hwnd, message, wParam, lParam);
    }

    switch (message) {
        case WM_MOUSEMOVE: {
            if (!self->hoveredAutoStart_) {
                self->hoveredAutoStart_ = true;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = hwnd;
            TrackMouseEvent(&track);
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            break;
        }
        case WM_MOUSELEAVE: {
            if (self->hoveredAutoStart_) {
                self->hoveredAutoStart_ = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case WM_NCDESTROY:
            RemoveWindowSubclass(hwnd, &MainWindow::AutoStartSubclassProc,
                                 static_cast<UINT_PTR>(GetDlgCtrlID(hwnd)));
            break;
        default:
            break;
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

void MainWindow::CreateFonts() {
    DestroyFonts();

    // 统一 Regular 字重，层级完全由字号与颜色区分，贴近 Chrome 的轻量观感。
    // 字体按优先顺序回退：Roboto → Segoe UI Variable → 微软雅黑。
    const wchar_t* const kFontFamilies[] = {L"Roboto", L"Segoe UI Variable Display",
                                            L"Segoe UI", L"Microsoft YaHei UI"};
    const auto pickFamily = [&]() -> const wchar_t* {
        for (const wchar_t* name : kFontFamilies) {
            Gdiplus::FontFamily family(name);
            if (family.IsAvailable()) {
                return name;
            }
        }
        return L"Microsoft YaHei UI";
    };
    const wchar_t* family = pickFamily();

    const auto makeFont = [family](int pixelSize) {
        return std::make_unique<Gdiplus::Font>(family, static_cast<Gdiplus::REAL>(pixelSize),
                                               Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    };
    fontTitle_ = makeFont(24);
    fontSubtitle_ = makeFont(13);
    fontCardTitle_ = makeFont(16);
    fontCardStatus_ = makeFont(13);
    fontSection_ = makeFont(12);
    fontOption_ = makeFont(14);
    fontFooter_ = makeFont(12);
}

void MainWindow::DestroyFonts() {
    fontTitle_.reset();
    fontSubtitle_.reset();
    fontCardTitle_.reset();
    fontCardStatus_.reset();
    fontSection_.reset();
    fontOption_.reset();
    fontFooter_.reset();
}

void MainWindow::ResizeToClientDip(UINT dpi) {
    RECT rect{0, 0, MulDiv(kClientWidthDip, static_cast<int>(dpi), 96),
              MulDiv(kClientHeightDip, static_cast<int>(dpi), 96)};
    const auto style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
    const auto exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
    AdjustWindowRectExForDpi(&rect, style, FALSE, exStyle, dpi);

    const RECT workArea = WorkAreaForMonitor(hwnd_);
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const int x = workArea.left + (workArea.right - workArea.left - width) / 2;
    const int y = workArea.top + (workArea.bottom - workArea.top - height) / 2;
    SetWindowPos(hwnd_, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::UpdateWindowIcon(UINT dpi) {
    if (HICON icon = LoadAppIcon(instance_, GetSystemMetricsForDpi(SM_CXSMICON, dpi),
                                 GetSystemMetricsForDpi(SM_CYSMICON, dpi))) {
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    }
    if (HICON icon = LoadAppIcon(instance_, GetSystemMetricsForDpi(SM_CXICON, dpi),
                                 GetSystemMetricsForDpi(SM_CYICON, dpi))) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    }
}

void MainWindow::Layout() {
    const int x = MulDiv(kRadioLeftDip, dpi_, 96);
    const int width = MulDiv(kRadioWidthDip, dpi_, 96);
    const int height = MulDiv(kRadioHeightDip, dpi_, 96);
    for (int i = 0; i < kRadioCount; ++i) {
        if (radios_[i]) {
            MoveWindow(radios_[i], x, MulDiv(kRadioTopDip + i * kRadioHeightDip, dpi_, 96),
                       width, height, TRUE);
        }
    }
    if (autoStartCheckbox_) {
        MoveWindow(autoStartCheckbox_, x, MulDiv(kAutoStartTopDip, dpi_, 96), width, height, TRUE);
    }
}

// 自绘单选按钮不依赖原生选中状态，选项变化后需显式重绘每个子按钮。
void MainWindow::InvalidateRadioButtons() {
    for (HWND radio : radios_) {
        if (radio) {
            InvalidateRect(radio, nullptr, FALSE);
        }
    }
}

void MainWindow::ToggleAwake() {
    if (awake_) {
        StopAwake();
    } else {
        StartAwake();
    }
}

void MainWindow::StartAwake() {
    strategy_ = CreateKeepAwakeStrategy(mode_);
    if (!strategy_ || !strategy_->Start()) {
        if (strategy_) {
            strategy_->Stop();
        }
        strategy_.reset();
        KillTimer(hwnd_, kTickTimerId);
        awake_ = false;
        statusError_ = true;
        runtimeWarning_ = false;
    } else {
        awake_ = true;
        statusError_ = false;
        runtimeWarning_ = false;
        startTick_ = GetTickCount64();
        if (SetTimer(hwnd_, kTickTimerId, 1000, nullptr) == 0) {
            strategy_->Stop();
            strategy_.reset();
            KillTimer(hwnd_, kTickTimerId);
            awake_ = false;
            statusError_ = true;
        }
    }
    UpdateStatusText();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::StopAwake() {
    if (strategy_) {
        strategy_->Stop();
        strategy_.reset();
    }
    KillTimer(hwnd_, kTickTimerId);
    awake_ = false;
    statusError_ = false;
    runtimeWarning_ = false;
    if (hwnd_) {
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::SetMode(KeepAwakeMode mode) {
    if (mode == mode_) {
        return;
    }

    if (!awake_) {
        mode_ = mode;
        statusError_ = false;
        runtimeWarning_ = false;
        InvalidateRadioButtons();
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    // 先启动新方式，成功后再停止旧方式；失败时保留正在生效的旧方式。
    std::unique_ptr<KeepAwakeStrategy> next = CreateKeepAwakeStrategy(mode);
    if (!next || !next->Start()) {
        if (next) {
            next->Stop();
        }
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
        MessageBoxW(hwnd_, L"无法切换到该保活方式，已继续使用原方式。", L"Keep Awake",
                    MB_ICONWARNING | MB_OK);
        return;
    }

    const ULONGLONG previousStartTick = startTick_;
    if (strategy_) {
        strategy_->Stop();
    }
    strategy_ = std::move(next);
    mode_ = mode;
    statusError_ = false;
    runtimeWarning_ = false;
    // 切换实现方式不打断本次保持唤醒会话，持续时间保持连续。
    startTick_ = previousStartTick;
    InvalidateRadioButtons();
    UpdateStatusText();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::UpdateStatusText() {
    modeDescription_ = ModeDescription(mode_);
    runtimeWarning_ = false;
    if (awake_) {
        const PCWSTR warning = strategy_ ? strategy_->RuntimeWarning() : nullptr;
        if (warning != nullptr && warning[0] != L'\0') {
            runtimeWarning_ = true;
            cardStatus_ = std::wstring(L"保持异常 · ") + warning;
        } else {
            cardStatus_ = L"保持中 · 已保持 " + FormatElapsed(GetTickCount64() - startTick_);
        }
    } else if (statusError_) {
        cardStatus_ = L"未开启 · 启动失败，请更换保活方式";
    } else {
        cardStatus_ = L"系统按原有电源计划运行";
    }
}

Gdiplus::Color MainWindow::StatusColor() const {
    if (statusError_ || runtimeWarning_) {
        return kError;
    }
    return awake_ ? kAccent : kTextSecondary;
}
