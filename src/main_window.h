#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <memory>
#include <string>

#include "keep_awake.h"

// 主窗口类名；单例逻辑通过它查找并激活已有实例。
inline constexpr wchar_t kMainWindowClass[] = L"KeepAwakeMainWindow";

class MainWindow {
public:
    explicit MainWindow(HINSTANCE instance);
    ~MainWindow();

    bool Create();
    HWND hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    // 单选按钮为自绘子窗口，需子类化才能收到鼠标移动消息以驱动 hover 反馈。
    static LRESULT CALLBACK RadioSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                              LPARAM lParam, UINT_PTR subclassId,
                                              DWORD_PTR refData);
    static LRESULT CALLBACK AutoStartSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                                  LPARAM lParam, UINT_PTR subclassId,
                                                  DWORD_PTR refData);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);

    void OnCreate();
    void OnDestroy();
    bool ConfirmClose();
    void OnPaint();
    void OnDrawItem(const DRAWITEMSTRUCT& item);
    void DrawAutoStartItem(const DRAWITEMSTRUCT& item);
    void OnDpiChanged(UINT dpi, const RECT* suggestedRect);
    void OnCommand(int controlId, int notification);
    void OnTick();
    void OnPowerBroadcast(WPARAM eventType);
    void OnLButtonUp(int x, int y);
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    RECT CardRectPixels() const;
    int RadioIndexForHandle(HWND hwnd) const;

    void CreateFonts();
    void DestroyFonts();
    void ResizeToClientDip(UINT dpi);
    void UpdateWindowIcon(UINT dpi);
    void Layout();
    void InvalidateRadioButtons();
    void PaintContent(Gdiplus::Graphics& graphics);

    void ToggleAwake();
    void StartAwake();
    void StopAwake();
    void SetMode(KeepAwakeMode mode);
    void UpdateStatusText();
    Gdiplus::Color StatusColor() const;

    HINSTANCE instance_;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    std::unique_ptr<Gdiplus::Font> fontTitle_;
    std::unique_ptr<Gdiplus::Font> fontSubtitle_;
    std::unique_ptr<Gdiplus::Font> fontCardTitle_;
    std::unique_ptr<Gdiplus::Font> fontCardStatus_;
    std::unique_ptr<Gdiplus::Font> fontSection_;
    std::unique_ptr<Gdiplus::Font> fontOption_;
    std::unique_ptr<Gdiplus::Font> fontFooter_;

    HWND radios_[4]{};
    HWND autoStartCheckbox_ = nullptr;

    bool autoStart_ = false;
    bool hoveredAutoStart_ = false;
    bool awake_ = false;
    bool statusError_ = false;
    bool runtimeWarning_ = false;
    bool cardHovered_ = false;
    bool trackingCardLeave_ = false;
    int hoveredRadio_ = -1;
    // 默认使用电源管理控制：DisplayRequired 请求可阻止屏保和空闲锁屏。
    KeepAwakeMode mode_ = KeepAwakeMode::PowerRequest;
    std::unique_ptr<KeepAwakeStrategy> strategy_;
    ULONGLONG startTick_ = 0;

    std::wstring cardStatus_;
    std::wstring modeDescription_;
};
