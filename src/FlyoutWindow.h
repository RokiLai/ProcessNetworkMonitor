#pragma once

#include "NetworkModels.h"

#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>
#include <mutex>

class FlyoutWindow final {
public:
    FlyoutWindow();
    ~FlyoutWindow();

    void Toggle(HWND owner, POINT anchor, bool dark_mode = false, COLORREF accent_color = RGB(0, 120, 212));
    void Hide();
    void UpdateSnapshot(ProcessNetworkSnapshot snapshot, bool collector_running, unsigned long error);
    void SetDarkMode(bool dark_mode) { dark_mode_ = dark_mode; }

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static ATOM EnsureWindowClass();
    void Create(HWND owner);
    void Paint(HWND window);
    void ShowProcessContextMenu(HWND window, int x, int y);
    bool DetectSystemDarkMode() const;
    void OnMouseWheel(short delta);
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnLButtonUp();
    void ClampScrollOffset();

    HWND window_{};
    ULONG_PTR gdiplus_token_{};
    std::mutex snapshot_mutex_;
    ProcessNetworkSnapshot snapshot_;
    bool collector_running_{};
    unsigned long collector_error_{};
    bool dark_mode_{false};
    COLORREF accent_color_{RGB(0, 120, 212)};

    int scroll_offset_{0};
    int max_scroll_offset_{0};
    bool is_dragging_thumb_{false};
    int drag_start_y_{0};
    int drag_start_scroll_{0};
    bool is_paused_{false};
};
