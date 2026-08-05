#include "FlyoutWindow.h"
#include "NetworkAlgorithms.h"

#include <dwmapi.h>
#include <uxtheme.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <cwchar>
#include <mutex>
#include <string>

using namespace Gdiplus;

namespace {
constexpr wchar_t kWindowClass[] = L"ProcessNetworkMonitorFlyout";
constexpr int kWidth = 550;
constexpr int kHeaderHeight = 44;
constexpr int kColumnHeaderHeight = 38;
constexpr int kRowHeight = 44;

std::uint64_t FileTimeValue(const FILETIME& value) {
    ULARGE_INTEGER combined{};
    combined.LowPart = value.dwLowDateTime;
    combined.HighPart = value.dwHighDateTime;
    return combined.QuadPart;
}

std::wstring FormatSpeed(std::uint64_t bytes) {
    constexpr double kib = 1024.0;
    constexpr double mib = kib * 1024.0;
    wchar_t buffer[64]{};
    if (bytes >= static_cast<std::uint64_t>(mib)) {
        swprintf_s(buffer, L"%.1f MB/s", static_cast<double>(bytes) / mib);
    } else if (bytes >= 1024) {
        swprintf_s(buffer, L"%.1f KB/s", static_cast<double>(bytes) / kib);
    } else {
        swprintf_s(buffer, L"%llu B/s", static_cast<unsigned long long>(bytes));
    }
    return buffer;
}

} // namespace

std::vector<FlyoutWindow::RenderRowItem> FlyoutWindow::FlattenTree(const ProcessTreeSnapshot& tree) {
    std::vector<RenderRowItem> rows;
    for (const auto& node : tree) {
        RenderRowItem row;
        row.is_group_header = node.is_group_header;
        row.has_children = !node.children.empty();
        row.group_key = node.group_key;
        row.is_expanded = expanded_keys_.contains(node.group_key);
        row.level = 0;
        row.pid = node.pid;
        row.ppid = node.ppid;
        row.name = node.name;
        row.creation_time = node.process_creation_time;
        row.upload_speed = node.TotalUpload();
        row.download_speed = node.TotalDownload();
        row.child_count = node.children.size();
        row.node_data = node;

        rows.push_back(row);

        if (row.has_children && row.is_expanded) {
            for (const auto& child : node.children) {
                RenderRowItem child_row;
                child_row.is_group_header = child.is_group_header;
                child_row.has_children = !child.children.empty();
                child_row.group_key = child.group_key;
                child_row.is_expanded = expanded_keys_.contains(child.group_key);
                child_row.level = 1;
                child_row.pid = child.pid;
                child_row.ppid = child.ppid;
                child_row.name = child.name;
                child_row.creation_time = child.process_creation_time;
                child_row.upload_speed = child.TotalUpload();
                child_row.download_speed = child.TotalDownload();
                child_row.child_count = child.children.size();
                child_row.node_data = child;

                rows.push_back(child_row);
            }
        }
    }
    return rows;
}


FlyoutWindow::FlyoutWindow() {
    GdiplusStartupInput input;
    GdiplusStartup(&gdiplus_token_, &input, nullptr);
}

FlyoutWindow::~FlyoutWindow() {
    if (window_) {
        DestroyWindow(window_);
        window_ = nullptr;
    }
    if (gdiplus_token_) {
        GdiplusShutdown(gdiplus_token_);
        gdiplus_token_ = 0;
    }
}

bool FlyoutWindow::DetectSystemDarkMode() const {
    DWORD dwValue = 1;
    DWORD dwSize = sizeof(dwValue);
    if (RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD, nullptr, &dwValue, &dwSize) == ERROR_SUCCESS) {
        return dwValue == 0;
    }
    return false;
}

ATOM FlyoutWindow::EnsureWindowClass() {
    static const ATOM atom = [] {
        WNDCLASSEXW window_class{sizeof(window_class)};
        window_class.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
        window_class.lpfnWndProc = WindowProc;
        window_class.hInstance = GetModuleHandleW(nullptr);
        window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        window_class.lpszClassName = kWindowClass;
        return RegisterClassExW(&window_class);
    }();
    return atom;
}

void FlyoutWindow::Create(HWND owner) {
    if (window_ || !EnsureWindowClass()) {
        return;
    }

    window_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST,
        kWindowClass,
        L"应用网络活动",
        WS_POPUP,
        0,
        0,
        kWidth,
        450,
        owner,
        nullptr,
        GetModuleHandleW(nullptr),
        this);

    if (window_) {
        const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(window_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    }
}

void FlyoutWindow::ClampScrollOffset() {
    if (scroll_offset_ > max_scroll_offset_) {
        scroll_offset_ = max_scroll_offset_;
    }
    if (scroll_offset_ < 0) {
        scroll_offset_ = 0;
    }
}

void FlyoutWindow::OnMouseWheel(short delta) {
    if (max_scroll_offset_ <= 0) {
        return;
    }
    int scroll_amount = (delta / WHEEL_DELTA) * kRowHeight * 2;
    scroll_offset_ -= scroll_amount;
    ClampScrollOffset();
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void FlyoutWindow::OnLButtonDown(int x, int y) {
    const int list_top = kHeaderHeight + kColumnHeaderHeight;
    RECT client_rect{};
    GetClientRect(window_, &client_rect);
    const int list_height = (client_rect.bottom - client_rect.top) - list_top - 4;

    const float track_x = static_cast<float>(client_rect.right - 10);

    if (max_scroll_offset_ > 0 && x >= track_x - 2 && x <= client_rect.right && y >= list_top && y <= client_rect.bottom - 4) {
        const float track_y = static_cast<float>(list_top + 2);
        const float track_h = static_cast<float>(list_height - 4);
        const int total_content_height = max_scroll_offset_ + list_height;
        const float thumb_h = std::max(24.0f, track_h * (static_cast<float>(list_height) / total_content_height));
        const float thumb_y = track_y + (static_cast<float>(scroll_offset_) / max_scroll_offset_) * (track_h - thumb_h);

        if (y >= thumb_y && y <= thumb_y + thumb_h) {
            is_dragging_thumb_ = true;
            drag_start_y_ = y;
            drag_start_scroll_ = scroll_offset_;
            SetCapture(window_);
        } else {
            float ratio = (static_cast<float>(y - list_top) - thumb_h / 2.0f) / (track_h - thumb_h);
            ratio = std::clamp(ratio, 0.0f, 1.0f);
            scroll_offset_ = static_cast<int>(ratio * max_scroll_offset_);
            ClampScrollOffset();
            InvalidateRect(window_, nullptr, FALSE);
        }
        return;
    }

    if (y >= list_top && y <= client_rect.bottom - 4) {
        ProcessNetworkSnapshot snapshot;
        {
            std::scoped_lock lock(snapshot_mutex_);
            snapshot = snapshot_;
        }
        auto tree = BuildProcessTree(snapshot, grouping_mode_);
        auto rows = FlattenTree(tree);

        const int content_y = (y - list_top) + scroll_offset_;
        const std::size_t index = static_cast<std::size_t>(content_y / kRowHeight);

        if (index < rows.size()) {
            const auto& row = rows[index];
            if (row.has_children) {
                if (expanded_keys_.contains(row.group_key)) {
                    expanded_keys_.erase(row.group_key);
                } else {
                    expanded_keys_.insert(row.group_key);
                }
                InvalidateRect(window_, nullptr, FALSE);
            }
        }
    }
}

void FlyoutWindow::OnMouseMove(int x, int y) {
    (void)x;
    if (!is_dragging_thumb_ || max_scroll_offset_ <= 0) {
        return;
    }
    const int list_top = kHeaderHeight + kColumnHeaderHeight;
    RECT client_rect{};
    GetClientRect(window_, &client_rect);
    const int list_height = (client_rect.bottom - client_rect.top) - list_top - 4;

    const float track_h = static_cast<float>(list_height - 4);
    const int total_content_height = max_scroll_offset_ + list_height;
    const float thumb_h = std::max(24.0f, track_h * (static_cast<float>(list_height) / total_content_height));
    const float travel = track_h - thumb_h;

    if (travel > 0.0f) {
        const int delta_y = y - drag_start_y_;
        const int delta_scroll = static_cast<int>((static_cast<float>(delta_y) / travel) * max_scroll_offset_);
        scroll_offset_ = drag_start_scroll_ + delta_scroll;
        ClampScrollOffset();
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void FlyoutWindow::OnLButtonUp() {
    if (is_dragging_thumb_) {
        is_dragging_thumb_ = false;
        ReleaseCapture();
    }
}

void FlyoutWindow::Toggle(HWND owner, POINT anchor, bool dark_mode, COLORREF accent_color) {
    dark_mode_ = dark_mode || DetectSystemDarkMode();
    accent_color_ = accent_color;

    Create(owner);
    if (!window_) {
        return;
    }
    if (IsWindowVisible(window_)) {
        Hide();
        return;
    }

    {
        std::scoped_lock lock(snapshot_mutex_);
        is_paused_ = false;
    }

    const BOOL is_dark = dark_mode_ ? TRUE : FALSE;
    DwmSetWindowAttribute(window_, DWMWA_USE_IMMERSIVE_DARK_MODE, &is_dark, sizeof(is_dark));

    const COLORREF border_color = dark_mode_ ? RGB(80, 80, 85) : RGB(180, 180, 185);
    DwmSetWindowAttribute(window_, DWMWA_BORDER_COLOR, &border_color, sizeof(border_color));

    const HMONITOR monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(monitor, &info);

    const int fixed_needed_height = kHeaderHeight + kColumnHeaderHeight + (15 * kRowHeight) + 8;
    const int screen_max_height = std::max(300, static_cast<int>(info.rcWork.bottom - info.rcWork.top - 80));
    const int window_height = std::min(fixed_needed_height, screen_max_height);

    scroll_offset_ = 0;

    const int left = std::clamp(anchor.x - kWidth / 2,
        info.rcWork.left + 4, info.rcWork.right - kWidth - 4);
    constexpr int kTaskbarGap = 4;
    const bool taskbar_below = anchor.y >= info.rcWork.bottom;
    const int top = taskbar_below
        ? info.rcWork.bottom - window_height - kTaskbarGap
        : std::max(info.rcWork.top + kTaskbarGap, anchor.y - window_height - kTaskbarGap);

    SetWindowPos(window_, HWND_TOPMOST, left, top, kWidth, window_height, SWP_SHOWWINDOW);
    SetForegroundWindow(window_);
    InvalidateRect(window_, nullptr, FALSE);
}

void FlyoutWindow::Hide() {
    {
        std::scoped_lock lock(snapshot_mutex_);
        is_paused_ = false;
    }
    if (window_) {
        ShowWindow(window_, SW_HIDE);
    }
}

void FlyoutWindow::UpdateSnapshot(ProcessNetworkSnapshot snapshot, bool collector_running, unsigned long error) {
    {
        std::scoped_lock lock(snapshot_mutex_);
        if (is_paused_) {
            return; // 右键上下文菜单开启时暂停数据更新
        }
        snapshot_ = std::move(snapshot);
        collector_running_ = collector_running;
        collector_error_ = error;
    }
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void FlyoutWindow::Paint(HWND window) {
    ProcessNetworkSnapshot snapshot;
    bool collector_running{};
    unsigned long collector_error{};
    bool is_paused{};
    {
        std::scoped_lock lock(snapshot_mutex_);
        snapshot = snapshot_;
        collector_running = collector_running_;
        collector_error = collector_error_;
        is_paused = is_paused_;
    }

    PAINTSTRUCT paint{};
    HDC hdc = BeginPaint(window, &paint);

    RECT client_rect{};
    GetClientRect(window, &client_rect);
    const int width = client_rect.right - client_rect.left;
    const int height = client_rect.bottom - client_rect.top;

    HDC mem_dc = CreateCompatibleDC(hdc);
    HBITMAP mem_bmp = CreateCompatibleBitmap(hdc, width, height);
    HGDIOBJ old_bmp = SelectObject(mem_dc, mem_bmp);

    Graphics g(mem_dc);
    g.SetSmoothingMode(SmoothingModeNone);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

    // 主背景
    SolidBrush bg_brush(dark_mode_ ? Color(255, 32, 32, 32) : Color(255, 255, 255, 255));
    g.FillRectangle(&bg_brush, 0, 0, width, height);

    // 字体体系
    Font title_font(L"Microsoft YaHei", 20, FontStyleBold, UnitPixel);
    Font sub_font(L"Microsoft YaHei", 17, FontStyleRegular, UnitPixel);
    Font header_font(L"Microsoft YaHei", 18, FontStyleBold, UnitPixel);
    Font cell_font(L"Microsoft YaHei", 19, FontStyleRegular, UnitPixel);
    Font speed_font(L"Segoe UI", 19, FontStyleBold, UnitPixel);

    SolidBrush text_primary(dark_mode_ ? Color(255, 235, 235, 240) : Color(255, 20, 20, 20));
    SolidBrush text_muted(dark_mode_ ? Color(255, 160, 160, 165) : Color(255, 110, 110, 115));
    SolidBrush down_text_brush(dark_mode_ ? Color(255, 85, 170, 255) : Color(255, 0, 102, 204));
    SolidBrush up_text_brush(dark_mode_ ? Color(255, 80, 210, 130) : Color(255, 16, 124, 65));
    SolidBrush paused_brush(dark_mode_ ? Color(255, 255, 170, 60) : Color(255, 210, 100, 0));

    Pen grid_pen(dark_mode_ ? Color(255, 55, 55, 60) : Color(255, 220, 220, 225), 1.0f);
    Pen border_pen(dark_mode_ ? Color(255, 80, 80, 85) : Color(255, 170, 170, 175), 1.0f);

    // 1. 标题区 (44px)
    g.DrawString(L"应用网速监控排行", -1, &title_font, PointF(16.0f, 10.0f), &text_primary);

    StringFormat right_sf;
    right_sf.SetAlignment(StringAlignmentFar);
    const auto tree = BuildProcessTree(snapshot, grouping_mode_);
    const auto rows = FlattenTree(tree);
    std::wstring count_str = is_paused
        ? L"⏸️ 已暂停刷新"
        : (tree.empty() ? L"0 个活跃进程" : (std::to_wstring(tree.size()) + L" 个应用/组"));

    g.DrawString(count_str.c_str(), -1, &sub_font, RectF(static_cast<float>(width - 200), 12.0f, 184.0f, 24.0f), &right_sf, is_paused ? &paused_brush : &text_muted);

    g.DrawLine(&grid_pen, 0, kHeaderHeight, width, kHeaderHeight);

    // 2. 表头区 (38px, y = 44 ~ 82)
    SolidBrush header_bg(dark_mode_ ? Color(255, 45, 47, 52) : Color(255, 238, 240, 244));
    g.FillRectangle(&header_bg, 1, kHeaderHeight + 1, width - 2, kColumnHeaderHeight - 1);

    g.DrawString(L"进程名称", -1, &header_font, PointF(16.0f, 52.0f), &text_muted);
    g.DrawString(L"PID", -1, &header_font, PointF(205.0f, 52.0f), &text_muted);
    g.DrawString(L"↓ 下载速度", -1, &header_font, RectF(255.0f, 52.0f, 140.0f, 24.0f), &right_sf, &text_muted);
    g.DrawString(L"↑ 上传速度", -1, &header_font, RectF(400.0f, 52.0f, 134.0f, 24.0f), &right_sf, &text_muted);

    g.DrawLine(&grid_pen, 0, kHeaderHeight + kColumnHeaderHeight, width, kHeaderHeight + kColumnHeaderHeight);

    // 3. 列表内容绘制区 (y = 82 起)
    const int list_top = kHeaderHeight + kColumnHeaderHeight;
    const int list_height = height - list_top - 4;

    const int total_content_height = collector_running && !rows.empty()
        ? static_cast<int>(rows.size()) * kRowHeight
        : kRowHeight;

    max_scroll_offset_ = std::max(0, total_content_height - list_height);
    ClampScrollOffset();

    // 设置列表裁剪区
    GraphicsState g_state = g.Save();
    RectF clip_rect(1.0f, static_cast<float>(list_top), static_cast<float>(width - 2), static_cast<float>(list_height));
    g.SetClip(clip_rect);

    if (!collector_running) {
        SolidBrush alert_brush(dark_mode_ ? Color(255, 240, 150, 70) : Color(255, 190, 80, 0));
        std::wstring error_text;
        if (collector_error == ERROR_IO_PENDING || collector_error == ERROR_SUCCESS) {
            error_text = L"⏳ ETW 采集器正在启动…";
        } else if (collector_error == ERROR_ACCESS_DENIED || collector_error == 1314 /* ERROR_PRIVILEGE_NOT_HELD */) {
            error_text = L"⚠️ 权限不足 (" + std::to_wstring(collector_error) + L")：网络采集需要管理员权限，请以管理员运行 TrafficMonitor";
        } else if (collector_error == ERROR_ALREADY_EXISTS) {
            error_text = L"⚠️ 会话冲突 (183)：请尝试重启软件清理残留 ETW 跟踪";
        } else if (collector_error == 1450 /* ERROR_NO_SYSTEM_RESOURCES */) {
            error_text = L"⚠️ 系统资源不足 (1450)：ETW 缓冲区或全局 Trace 会话已达限制";
        } else {
            error_text = L"⚠️ ETW 采集器已停止，代码：" + std::to_wstring(collector_error);
        }
        g.DrawString(error_text.c_str(), -1, &sub_font,
            PointF(16.0f, static_cast<float>(list_top + 10)), &alert_brush);
    } else if (rows.empty()) {
        g.DrawString(L"正在实时监听网络活动…", -1, &sub_font, PointF(16.0f, static_cast<float>(list_top + 10)), &text_muted);
    } else {
        std::uint64_t max_rate = 1;
        for (const auto& row : rows) {
            max_rate = std::max(max_rate, row.Total());
        }

        StringFormat left_ellipsis;
        left_ellipsis.SetTrimming(StringTrimmingEllipsisCharacter);
        left_ellipsis.SetFormatFlags(StringFormatFlagsNoWrap);

        Pen tree_pen(dark_mode_ ? Color(255, 80, 80, 85) : Color(255, 190, 190, 195), 1.2f);

        for (size_t i = 0; i < rows.size(); ++i) {
            const int row_y = list_top + static_cast<int>(i) * kRowHeight - scroll_offset_;
            if (row_y + kRowHeight < list_top || row_y > list_top + list_height) {
                continue;
            }

            const auto& row = rows[i];

            if (i % 2 == 1) {
                SolidBrush alt_bg(dark_mode_ ? Color(255, 38, 40, 44) : Color(255, 248, 249, 252));
                g.FillRectangle(&alt_bg, 1, row_y, width - 2, kRowHeight);
            }

            // 展开/折叠指示图标或层级树枝绘制
            float name_x = 16.0f;
            if (row.level == 0) {
                if (row.has_children) {
                    name_x = 26.0f;
                    if (row.is_expanded) {
                        PointF arrow_pts[3] = {
                            {12.0f, static_cast<float>(row_y + 19)},
                            {20.0f, static_cast<float>(row_y + 19)},
                            {16.0f, static_cast<float>(row_y + 24)}
                        };
                        g.FillPolygon(&text_muted, arrow_pts, 3);
                    } else {
                        PointF arrow_pts[3] = {
                            {13.0f, static_cast<float>(row_y + 16)},
                            {13.0f, static_cast<float>(row_y + 24)},
                            {18.0f, static_cast<float>(row_y + 20)}
                        };
                        g.FillPolygon(&text_muted, arrow_pts, 3);
                    }
                }
            } else if (row.level == 1) {
                name_x = 36.0f;
                // 画树分支 L-shape 线
                g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y), 20.0f, static_cast<float>(row_y + 20));
                g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y + 20), 30.0f, static_cast<float>(row_y + 20));
            }

            // 进程名显示
            std::wstring display_name = row.name;
            if (row.has_children) {
                display_name += L" (" + std::to_wstring(row.child_count) + L")";
            }
            RectF name_rect(name_x, static_cast<float>(row_y + 8), 180.0f - (name_x - 16.0f), 26.0f);
            g.DrawString(display_name.c_str(), -1, &cell_font, name_rect, &left_ellipsis, &text_primary);

            // PID
            std::wstring pid_str = row.is_group_header ? L"—" : std::to_wstring(row.pid);
            g.DrawString(pid_str.c_str(), -1, &sub_font, PointF(205.0f, static_cast<float>(row_y + 10)), &text_muted);

            // 下载速率
            const std::wstring down_text = FormatSpeed(row.download_speed);
            g.DrawString(down_text.c_str(), -1, &speed_font, RectF(255.0f, static_cast<float>(row_y + 8), 140.0f, 26.0f), &right_sf, &down_text_brush);

            // 上传速率
            const std::wstring up_text = FormatSpeed(row.upload_speed);
            g.DrawString(up_text.c_str(), -1, &speed_font, RectF(400.0f, static_cast<float>(row_y + 8), 134.0f, 26.0f), &right_sf, &up_text_brush);

            // 流量占比指示条
            float bar_x = 16.0f;
            float bar_y = static_cast<float>(row_y + 40);
            float bar_w = static_cast<float>(width - 32);
            float bar_h = 3.5f;

            float fill_ratio = std::clamp(
                static_cast<float>(row.Total()) / static_cast<float>(max_rate), 0.0f, 1.0f);
            float fill_w = std::max(3.5f, bar_w * fill_ratio);

            Color fill_color(255, GetRValue(accent_color_), GetGValue(accent_color_), GetBValue(accent_color_));
            SolidBrush fill_brush(fill_color);
            g.FillRectangle(&fill_brush, bar_x, bar_y, fill_w, bar_h);
        }
    }

    g.Restore(g_state);

    // 4. 绘制滚动条
    if (max_scroll_offset_ > 0) {
        const float track_x = static_cast<float>(width - 8);
        const float track_y = static_cast<float>(list_top + 2);
        const float track_w = 5.0f;
        const float track_h = static_cast<float>(list_height - 4);

        SolidBrush track_brush(dark_mode_ ? Color(255, 45, 47, 52) : Color(255, 230, 232, 236));
        g.FillRectangle(&track_brush, track_x, track_y, track_w, track_h);

        const float thumb_h = std::max(24.0f, track_h * (static_cast<float>(list_height) / total_content_height));
        const float thumb_y = track_y + (static_cast<float>(scroll_offset_) / max_scroll_offset_) * (track_h - thumb_h);

        SolidBrush thumb_brush(dark_mode_ ? Color(255, 110, 115, 125) : Color(255, 160, 165, 175));
        g.FillRectangle(&thumb_brush, track_x, thumb_y, track_w, thumb_h);
    }

    // 5. 外框 1px 细线
    g.DrawRectangle(&border_pen, 0, 0, width - 1, height - 1);

    BitBlt(hdc, 0, 0, width, height, mem_dc, 0, 0, SRCCOPY);

    SelectObject(mem_dc, old_bmp);
    DeleteObject(mem_bmp);
    DeleteDC(mem_dc);

    EndPaint(window, &paint);
}

void FlyoutWindow::ShowProcessContextMenu(HWND window, int x, int y) {
    constexpr int list_top = kHeaderHeight + kColumnHeaderHeight;
    RECT client_rect{};
    GetClientRect(window, &client_rect);
    const int height = client_rect.bottom - client_rect.top;

    if (x < 16 || y < list_top || y >= height - 4) {
        return;
    }

    const int content_y = (y - list_top) + scroll_offset_;
    const std::size_t index = static_cast<std::size_t>(content_y / kRowHeight);

    RenderRowItem selected;
    {
        std::scoped_lock lock(snapshot_mutex_);
        auto tree = BuildProcessTree(snapshot_, grouping_mode_);
        auto rows = FlattenTree(tree);
        if (index >= rows.size()) {
            return;
        }
        selected = rows[index];
        is_paused_ = true; // 暂停数据刷新
    }

    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }

    struct PauseGuard {
        std::mutex& mutex;
        bool& paused_ref;
        HWND wnd;
        ~PauseGuard() {
            {
                std::scoped_lock lock(mutex);
                paused_ref = false;
            }
            if (wnd) {
                InvalidateRect(wnd, nullptr, FALSE);
            }
        }
    } pause_guard{this->snapshot_mutex_, this->is_paused_, window};

    constexpr UINT_PTR kCmdOpenFileLocation = 1;
    constexpr UINT_PTR kCmdTerminateProcess = 2;

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    const bool is_group = selected.is_group_header;
    const bool is_system_or_self = !is_group && (selected.pid <= 4 || selected.pid == GetCurrentProcessId());

    AppendMenuW(menu, is_group || is_system_or_self ? (MF_STRING | MF_GRAYED | MF_DISABLED) : MF_STRING,
        kCmdOpenFileLocation, L"打开文件位置");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring terminate_title = is_group
        ? (L"结束进程组 (" + std::to_wstring(selected.child_count) + L" 个进程)…")
        : L"结束进程…";
    AppendMenuW(menu, is_system_or_self ? (MF_STRING | MF_GRAYED | MF_DISABLED) : MF_STRING,
        kCmdTerminateProcess, terminate_title.c_str());

    POINT screen_point{x, y};
    ClientToScreen(window, &screen_point);
    const UINT command = TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
        screen_point.x, screen_point.y, 0, window, nullptr);
    DestroyMenu(menu);

    if (command == kCmdOpenFileLocation && !is_group) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, selected.pid);
        if (!process) {
            const std::wstring error = L"无法打开该进程。错误代码：" +
                std::to_wstring(GetLastError());
            MessageBoxW(window, error.c_str(), L"打开文件位置失败", MB_OK | MB_ICONERROR);
            return;
        }

        wchar_t path[32768]{};
        DWORD path_length = static_cast<DWORD>(_countof(path));
        FILETIME creation{}, exit{}, kernel{}, user{};
        if (!QueryFullProcessImageNameW(process, 0, path, &path_length) ||
            !GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
            const DWORD error_code = GetLastError();
            CloseHandle(process);
            const std::wstring error = L"无法获取进程文件路径。错误代码：" +
                std::to_wstring(error_code);
            MessageBoxW(window, error.c_str(), L"打开文件位置失败", MB_OK | MB_ICONERROR);
            return;
        }
        CloseHandle(process);

        const wchar_t* actual_name = wcsrchr(path, L'\\');
        actual_name = actual_name ? actual_name + 1 : path;
        const bool name_changed = _wcsicmp(actual_name, selected.name.c_str()) != 0;
        const bool creation_time_changed = selected.creation_time == 0 ||
            FileTimeValue(creation) != selected.creation_time;
        if (name_changed || creation_time_changed) {
            MessageBoxW(window, L"进程信息已经变化或无法可靠识别，请重新右键选择。",
                L"打开文件位置已取消", MB_OK | MB_ICONINFORMATION);
            return;
        }

        const std::wstring params = L"/select,\"" + std::wstring(path) + L"\"";
        const HINSTANCE res = ShellExecuteW(nullptr, L"open", L"explorer.exe", params.c_str(), nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(res) <= 32) {
            const std::wstring error = L"无法打开文件资源管理器。错误代码：" +
                std::to_wstring(reinterpret_cast<INT_PTR>(res));
            MessageBoxW(window, error.c_str(), L"打开文件位置失败", MB_OK | MB_ICONERROR);
        }
    } else if (command == kCmdTerminateProcess) {
        if (is_group) {
            const std::wstring prompt = L"确定要结束该组包含的全部 " + std::to_wstring(selected.child_count) +
                L" 个进程吗？\n\n应用名称: " + selected.name + L"\n\n未保存的数据可能会丢失。";
            if (MessageBoxW(window, prompt.c_str(), L"确认结束进程组",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES) {
                return;
            }

            for (const auto& child : selected.node_data.children) {
                if (child.pid <= 4 || child.pid == GetCurrentProcessId()) continue;
                HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, child.pid);
                if (hProc) {
                    TerminateProcess(hProc, 1);
                    CloseHandle(hProc);
                }
            }
        } else {
            const std::wstring prompt = L"确定要结束以下进程吗？\n\n" + selected.name +
                L"\nPID: " + std::to_wstring(selected.pid) +
                L"\n\n未保存的数据可能会丢失。";
            if (MessageBoxW(window, prompt.c_str(), L"确认结束进程",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2 | MB_SETFOREGROUND) != IDYES) {
                return;
            }

            HANDLE process = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION,
                FALSE, selected.pid);
            if (!process) {
                const std::wstring error = L"无法打开该进程。错误代码：" +
                    std::to_wstring(GetLastError());
                MessageBoxW(window, error.c_str(), L"结束进程失败", MB_OK | MB_ICONERROR);
                return;
            }

            wchar_t path[32768]{};
            DWORD path_length = static_cast<DWORD>(_countof(path));
            FILETIME creation{}, exit{}, kernel{}, user{};
            if (!QueryFullProcessImageNameW(process, 0, path, &path_length) ||
                !GetProcessTimes(process, &creation, &exit, &kernel, &user)) {
                const DWORD error_code = GetLastError();
                CloseHandle(process);
                const std::wstring error = L"无法验证进程身份，已取消操作。错误代码：" +
                    std::to_wstring(error_code);
                MessageBoxW(window, error.c_str(), L"结束进程已取消", MB_OK | MB_ICONERROR);
                return;
            }

            const wchar_t* actual_name = wcsrchr(path, L'\\');
            actual_name = actual_name ? actual_name + 1 : path;
            const bool name_changed = _wcsicmp(actual_name, selected.name.c_str()) != 0;
            const bool creation_time_changed = selected.creation_time == 0 ||
                FileTimeValue(creation) != selected.creation_time;
            if (name_changed || creation_time_changed) {
                CloseHandle(process);
                MessageBoxW(window, L"进程信息已经变化或无法可靠识别，请重新右键选择。",
                    L"结束进程已取消", MB_OK | MB_ICONINFORMATION);
                return;
            }

            const BOOL terminated = TerminateProcess(process, 1);
            const DWORD error_code = terminated ? ERROR_SUCCESS : GetLastError();
            CloseHandle(process);
            if (!terminated) {
                const std::wstring error = L"无法结束该进程。错误代码：" +
                    std::to_wstring(error_code);
                MessageBoxW(window, error.c_str(), L"结束进程失败", MB_OK | MB_ICONERROR);
            }
        }
    }
}

LRESULT CALLBACK FlyoutWindow::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<FlyoutWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<FlyoutWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (message == WM_PAINT && self) {
        self->Paint(window);
        return 0;
    }
    if (message == WM_MOUSEWHEEL && self) {
        self->OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wparam));
        return 0;
    }
    if (message == WM_LBUTTONDOWN && self) {
        self->OnLButtonDown(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
    }
    if (message == WM_MOUSEMOVE && self) {
        self->OnMouseMove(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
    }
    if (message == WM_LBUTTONUP && self) {
        self->OnLButtonUp();
        return 0;
    }
    if (message == WM_ACTIVATE && LOWORD(wparam) == WA_INACTIVE && self) {
        self->Hide();
        return 0;
    }
    if (message == WM_KEYDOWN && wparam == VK_ESCAPE && self) {
        self->Hide();
        return 0;
    }
    if (message == WM_RBUTTONUP && self) {
        self->ShowProcessContextMenu(window, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        return 0;
    }
    if (message == WM_ERASEBKGND) {
        return 1;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
