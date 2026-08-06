#include "FlyoutWindow.h"
#include "NetworkAlgorithms.h"
#include "NetworkConnections.h"
#include "ConnectionDetailsDialog.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <iomanip>
#include <sstream>

namespace {
constexpr wchar_t kWindowClass[] = L"ProcessNetworkMonitorFlyout";
constexpr int kWidth = 550;
constexpr int kHeaderHeight = 44;
constexpr int kColumnHeaderHeight = 38;
constexpr int kRowHeight = 42;

using namespace Gdiplus;

std::wstring FormatSpeed(std::uint64_t bytes_per_sec) {
    if (bytes_per_sec == 0) {
        return L"0 B/s";
    }
    constexpr double kKB = 1024.0;
    constexpr double kMB = 1024.0 * 1024.0;
    constexpr double kGB = 1024.0 * 1024.0 * 1024.0;

    const double bytes = static_cast<double>(bytes_per_sec);
    std::wostringstream oss;
    oss << std::fixed << std::setprecision(1);

    if (bytes >= kGB) {
        oss << (bytes / kGB) << L" GB/s";
    } else if (bytes >= kMB) {
        oss << (bytes / kMB) << L" MB/s";
    } else if (bytes >= kKB) {
        oss << (bytes / kKB) << L" KB/s";
    } else {
        oss << bytes_per_sec << L" B/s";
    }
    return oss.str();
}

std::wstring GetProcessPathByPid(std::uint32_t pid) {
    std::wstring result;
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (handle) {
        std::array<wchar_t, MAX_PATH * 2> buffer{};
        DWORD size = static_cast<DWORD>(buffer.size());
        if (QueryFullProcessImageNameW(handle, 0, buffer.data(), &size)) {
            result.assign(buffer.data(), size);
        }
        CloseHandle(handle);
    }
    return result;
}

bool OpenFileExplorerAndSelect(const std::wstring& file_path) {
    if (file_path.empty()) {
        return false;
    }
    const std::wstring param = L"/select,\"" + file_path + L"\"";
    const HINSTANCE instance = ShellExecuteW(nullptr, L"open", L"explorer.exe", param.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(instance) > 32;
}

bool TerminateProcessByPid(std::uint32_t pid) {
    HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!handle) {
        return false;
    }
    const bool success = TerminateProcess(handle, 1) != FALSE;
    CloseHandle(handle);
    return success;
}
} // namespace

FlyoutWindow::FlyoutWindow() {
    GdiplusStartupInput input;
    GdiplusStartup(&gdiplus_token_, &input, nullptr);
}

FlyoutWindow::~FlyoutWindow() {
    if (window_) {
        DestroyWindow(window_);
    }
    if (gdiplus_token_) {
        GdiplusShutdown(gdiplus_token_);
    }
}

void FlyoutWindow::SetFontSize(int font_size) {
    font_size_ = std::clamp(font_size, kMinimumFlyoutFontSize, kMaximumFlyoutFontSize);
    if (window_) {
        RECT rect{};
        GetWindowRect(window_, &rect);
        const int cur_height = rect.bottom - rect.top;
        const int new_width = PreferredWidth();
        SetWindowPos(window_, HWND_TOPMOST, rect.left, rect.top, new_width, cur_height, SWP_NOACTIVATE | SWP_NOMOVE);
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void FlyoutWindow::SetCornerRadius(int radius) {
    corner_radius_ = std::clamp(radius, kMinimumFlyoutCornerRadius, kMaximumFlyoutCornerRadius);
    if (window_) {
        RECT rect{};
        GetWindowRect(window_, &rect);
        const int width = rect.right - rect.left;
        const int height = rect.bottom - rect.top;
        if (corner_radius_ > 0) {
            HRGN rgn = CreateRoundRectRgn(0, 0, width + 1, height + 1, corner_radius_ * 2, corner_radius_ * 2);
            SetWindowRgn(window_, rgn, TRUE);
        } else {
            SetWindowRgn(window_, nullptr, TRUE);
        }
        InvalidateRect(window_, nullptr, FALSE);
    }
}

int FlyoutWindow::HeaderHeight() const {
    return std::max(kHeaderHeight, font_size_ + 25);
}

int FlyoutWindow::ColumnHeaderHeight() const {
    return std::max(kColumnHeaderHeight, font_size_ + 20);
}

int FlyoutWindow::RowHeight() const {
    return std::max(kRowHeight, font_size_ + 25);
}

int FlyoutWindow::PreferredWidth() const {
    return kWidth + std::max(0, font_size_ - kDefaultFlyoutFontSize) * 22;
}

bool FlyoutWindow::DetectSystemDarkMode() const {
    DWORD dwValue = 1;
    DWORD dwSize = sizeof(dwValue);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            RRF_RT_REG_DWORD,
            nullptr,
            &dwValue,
            &dwSize) == ERROR_SUCCESS) {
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

void FlyoutWindow::ApplyWindowTheme(HWND window, bool dark_mode) {
    if (!window) return;

    // 禁用 DWM 默认的大/小圆角，使用自定义更小的微圆角 (3px 弧度)
    DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    BOOL is_dark = dark_mode ? TRUE : FALSE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &is_dark, sizeof(is_dark));

    COLORREF border_color = dark_mode ? RGB(60, 64, 75) : RGB(210, 215, 225);
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &border_color, sizeof(border_color));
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
        PreferredWidth(),
        450,
        owner,
        nullptr,
        GetModuleHandleW(nullptr),
        this);

    if (window_) {
        ApplyWindowTheme(window_, dark_mode_);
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
    int scroll_amount = (delta / WHEEL_DELTA) * RowHeight() * 2;
    scroll_offset_ -= scroll_amount;
    ClampScrollOffset();
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void FlyoutWindow::OnLButtonDown(int x, int y) {
    const int list_top = HeaderHeight() + ColumnHeaderHeight();
    const int row_height = RowHeight();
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
        const std::size_t index = static_cast<std::size_t>(content_y / row_height);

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
    const int list_top = HeaderHeight() + ColumnHeaderHeight();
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

void FlyoutWindow::UpdateSnapshot(ProcessNetworkSnapshot snapshot, bool collector_running, unsigned long error) {
    {
        std::scoped_lock lock(snapshot_mutex_);
        if (is_paused_) {
            return;
        }
        snapshot_ = std::move(snapshot);
        collector_running_ = collector_running;
        collector_error_ = error;
    }
    if (window_) {
        InvalidateRect(window_, nullptr, FALSE);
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

    ApplyWindowTheme(window_, dark_mode_);

    const HMONITOR monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(monitor, &info);

    const int fixed_needed_height = HeaderHeight() + ColumnHeaderHeight() + (15 * RowHeight()) + 8;
    const int screen_max_height = std::max(300, static_cast<int>(info.rcWork.bottom - info.rcWork.top - 80));
    const int window_height = std::min(fixed_needed_height, screen_max_height);
    const int window_width = PreferredWidth();

    scroll_offset_ = 0;

    const int left = std::clamp(anchor.x - window_width / 2,
        info.rcWork.left + 4, info.rcWork.right - window_width - 4);
    constexpr int kTaskbarGap = 4;
    const bool taskbar_below = anchor.y >= info.rcWork.bottom;
    const int top = taskbar_below
        ? info.rcWork.bottom - window_height - kTaskbarGap
        : std::max(info.rcWork.top + kTaskbarGap, anchor.y - window_height - kTaskbarGap);

    SetWindowPos(window_, HWND_TOPMOST, left, top, window_width, window_height, SWP_SHOWWINDOW);
    if (corner_radius_ > 0) {
        HRGN rgn = CreateRoundRectRgn(0, 0, window_width + 1, window_height + 1, corner_radius_ * 2, corner_radius_ * 2);
        SetWindowRgn(window_, rgn, TRUE);
    } else {
        SetWindowRgn(window_, nullptr, TRUE);
    }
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

void FlyoutWindow::FlattenNode(const ProcessTreeNode& node, int level, std::vector<RenderRowItem>& rows) const {
    RenderRowItem item;
    item.is_group_header = node.is_group_header;
    item.pid = node.pid;
    item.ppid = node.ppid;
    item.group_key = node.is_group_header
        ? node.group_key
        : (L"pid:" + std::to_wstring(node.pid) + L":" + std::to_wstring(node.process_creation_time));
    item.level = level;
    item.name = node.name;
    item.upload_speed = node.is_group_header ? node.TotalUpload() : node.upload_bytes_per_second;
    item.download_speed = node.is_group_header ? node.TotalDownload() : node.download_bytes_per_second;
    item.child_count = static_cast<int>(node.children.size());
    item.has_children = !node.children.empty();
    item.is_expanded = expanded_keys_.contains(item.group_key);
    item.node_data = node;

    rows.push_back(item);

    if (item.has_children && item.is_expanded) {
        for (const auto& child : node.children) {
            FlattenNode(child, level + 1, rows);
        }
    }
}

std::vector<FlyoutWindow::RenderRowItem> FlyoutWindow::FlattenTree(const ProcessTreeSnapshot& tree) {
    std::vector<RenderRowItem> rows;
    for (const auto& group : tree) {
        FlattenNode(group, 0, rows);
    }
    return rows;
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

    // 主背景 (Windows 11 Fluent 纯色底板)
    SolidBrush bg_brush(dark_mode_ ? Color(255, 26, 27, 32) : Color(255, 249, 249, 249));
    g.FillRectangle(&bg_brush, 0, 0, width, height);

    const int base_font_size = std::clamp(
        font_size_, kMinimumFlyoutFontSize, kMaximumFlyoutFontSize);
    const int header_height = HeaderHeight();
    const int column_header_height = ColumnHeaderHeight();
    const int row_height = RowHeight();
    const float title_y = static_cast<float>((header_height - (base_font_size + 1)) / 2);
    const float column_text_y = static_cast<float>(
        header_height + (column_header_height - std::max(13, base_font_size - 1)) / 2);
    const float horizontal_scale = static_cast<float>(width) / static_cast<float>(kWidth);
    const float name_left = 16.0f * horizontal_scale;
    const float pid_left = 205.0f * horizontal_scale;
    const float download_left = 255.0f * horizontal_scale;
    const float upload_left = 400.0f * horizontal_scale;
    const float download_width = 140.0f * horizontal_scale;
    const float upload_width = 134.0f * horizontal_scale;

    Font title_font(L"Microsoft YaHei", static_cast<REAL>(base_font_size + 1), FontStyleBold, UnitPixel);
    Font sub_font(L"Microsoft YaHei", static_cast<REAL>(std::max(12, base_font_size - 2)), FontStyleRegular, UnitPixel);
    Font header_font(L"Microsoft YaHei", static_cast<REAL>(std::max(13, base_font_size - 1)), FontStyleBold, UnitPixel);
    Font cell_font(L"Microsoft YaHei", static_cast<REAL>(base_font_size), FontStyleRegular, UnitPixel);
    Font speed_font(L"Segoe UI", static_cast<REAL>(base_font_size), FontStyleBold, UnitPixel);

    SolidBrush text_primary(dark_mode_ ? Color(255, 240, 240, 245) : Color(255, 25, 28, 35));
    SolidBrush text_muted(dark_mode_ ? Color(255, 170, 170, 175) : Color(255, 105, 110, 120));
    SolidBrush down_text_brush(dark_mode_ ? Color(255, 100, 180, 255) : Color(255, 0, 102, 204));
    SolidBrush up_text_brush(dark_mode_ ? Color(255, 90, 220, 140) : Color(255, 16, 130, 70));
    SolidBrush paused_brush(dark_mode_ ? Color(255, 255, 180, 70) : Color(255, 210, 100, 0));

    Pen grid_pen(dark_mode_ ? Color(40, 255, 255, 255) : Color(35, 0, 0, 0), 1.0f);
    Pen border_pen(dark_mode_ ? Color(70, 255, 255, 255) : Color(80, 0, 0, 0), 1.0f);

    // 1. 标题区 (44px)
    g.DrawString(L"应用网速监控排行", -1, &title_font, PointF(16.0f, title_y), &text_primary);

    StringFormat right_sf;
    right_sf.SetAlignment(StringAlignmentFar);
    const auto tree = BuildProcessTree(snapshot, grouping_mode_);
    const auto rows = FlattenTree(tree);
    std::wstring count_str = is_paused
        ? L"⏸️ 已暂停刷新"
        : (tree.empty() ? L"0 个活跃进程" : (std::to_wstring(tree.size()) + L" 个应用/组"));

    g.DrawString(count_str.c_str(), -1, &sub_font,
        RectF(static_cast<float>(width - 200), title_y + 2.0f, 184.0f,
            static_cast<float>(header_height) - title_y),
        &right_sf, is_paused ? &paused_brush : &text_muted);

    g.DrawLine(&grid_pen, 0, header_height, width, header_height);

    // 2. 表头区 (y = header_height ~ header_height + column_header_height)
    SolidBrush header_bg(dark_mode_ ? Color(140, 38, 40, 48) : Color(120, 230, 233, 240));
    g.FillRectangle(&header_bg, 1, header_height + 1, width - 2, column_header_height - 1);

    g.DrawString(L"进程名称", -1, &header_font, PointF(name_left, column_text_y), &text_muted);
    g.DrawString(L"PID", -1, &header_font, PointF(pid_left, column_text_y), &text_muted);
    g.DrawString(L"↓ 下载速度", -1, &header_font,
        RectF(download_left, column_text_y, download_width, static_cast<float>(column_header_height)), &right_sf, &text_muted);
    g.DrawString(L"↑ 上传速度", -1, &header_font,
        RectF(upload_left, column_text_y, upload_width, static_cast<float>(column_header_height)), &right_sf, &text_muted);

    g.DrawLine(&grid_pen, 0, header_height + column_header_height, width, header_height + column_header_height);

    // 3. 列表内容绘制区
    const int list_top = header_height + column_header_height;
    const int list_height = height - list_top - 4;

    const int total_content_height = collector_running && !rows.empty()
        ? static_cast<int>(rows.size()) * row_height
        : row_height;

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
        const int row_text_offset = std::max(8, (row_height - base_font_size) / 2 - 2);

        for (size_t i = 0; i < rows.size(); ++i) {
            const int row_y = list_top + static_cast<int>(i) * row_height - scroll_offset_;
            if (row_y + row_height < list_top || row_y > list_top + list_height) {
                continue;
            }

            const auto& row = rows[i];

            if (i % 2 == 1) {
                SolidBrush alt_bg(dark_mode_ ? Color(40, 255, 255, 255) : Color(45, 220, 225, 238));
                g.FillRectangle(&alt_bg, 1, row_y, width - 2, row_height);
            }

            // 展开/折叠指示图标或层级树枝绘制
            float name_x = name_left;
            if (row.is_connection_item) {
                if (row.level == 1) {
                    name_x = 36.0f * horizontal_scale;
                    g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y), 20.0f, static_cast<float>(row_y + row_height / 2));
                    g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y + row_height / 2), 30.0f, static_cast<float>(row_y + row_height / 2));
                } else if (row.level == 2) {
                    name_x = 52.0f * horizontal_scale;
                    g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y), 20.0f, static_cast<float>(row_y + row_height));
                    g.DrawLine(&tree_pen, 36.0f, static_cast<float>(row_y), 36.0f, static_cast<float>(row_y + row_height / 2));
                    g.DrawLine(&tree_pen, 36.0f, static_cast<float>(row_y + row_height / 2), 46.0f, static_cast<float>(row_y + row_height / 2));
                }
                RectF conn_rect(name_x, static_cast<float>(row_y + row_text_offset),
                    static_cast<float>(width) - name_x - 16.0f,
                    static_cast<float>(row_height - row_text_offset - 5));
                g.DrawString(row.name.c_str(), -1, &sub_font, conn_rect, &left_ellipsis, &text_muted);
            } else {
                if (row.level == 0) {
                    if (row.has_children) {
                        name_x = 26.0f * horizontal_scale;
                        if (row.is_expanded) {
                            PointF arrow_pts[3] = {
                                {12.0f, static_cast<float>(row_y + row_height / 2 - 2)},
                                {20.0f, static_cast<float>(row_y + row_height / 2 - 2)},
                                {16.0f, static_cast<float>(row_y + row_height / 2 + 3)}
                            };
                            g.FillPolygon(&text_muted, arrow_pts, 3);
                        } else {
                            PointF arrow_pts[3] = {
                                {13.0f, static_cast<float>(row_y + row_height / 2 - 4)},
                                {13.0f, static_cast<float>(row_y + row_height / 2 + 4)},
                                {18.0f, static_cast<float>(row_y + row_height / 2)}
                            };
                            g.FillPolygon(&text_muted, arrow_pts, 3);
                        }
                    }
                } else if (row.level == 1) {
                    name_x = 36.0f * horizontal_scale;
                    g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y), 20.0f, static_cast<float>(row_y + row_height / 2));
                    g.DrawLine(&tree_pen, 20.0f, static_cast<float>(row_y + row_height / 2), 30.0f, static_cast<float>(row_y + row_height / 2));

                    if (row.has_children) {
                        if (row.is_expanded) {
                            PointF arrow_pts[3] = {
                                {26.0f, static_cast<float>(row_y + row_height / 2 - 2)},
                                {34.0f, static_cast<float>(row_y + row_height / 2 - 2)},
                                {30.0f, static_cast<float>(row_y + row_height / 2 + 3)}
                            };
                            g.FillPolygon(&text_muted, arrow_pts, 3);
                        } else {
                            PointF arrow_pts[3] = {
                                {27.0f, static_cast<float>(row_y + row_height / 2 - 4)},
                                {27.0f, static_cast<float>(row_y + row_height / 2 + 4)},
                                {32.0f, static_cast<float>(row_y + row_height / 2)}
                            };
                            g.FillPolygon(&text_muted, arrow_pts, 3);
                        }
                        name_x = 40.0f * horizontal_scale;
                    }
                }

                // 进程名显示
                std::wstring display_name = row.name;
                if (row.is_group_header && row.has_children) {
                    display_name += L" (" + std::to_wstring(row.child_count) + L")";
                }
                RectF name_rect(name_x, static_cast<float>(row_y + row_text_offset),
                    180.0f * horizontal_scale - (name_x - name_left),
                    static_cast<float>(row_height - row_text_offset - 5));
                g.DrawString(display_name.c_str(), -1, &cell_font, name_rect, &left_ellipsis, &text_primary);

                // PID
                std::wstring pid_str = (row.pid != 0) ? std::to_wstring(row.pid) : L"—";
                g.DrawString(pid_str.c_str(), -1, &sub_font,
                    PointF(pid_left, static_cast<float>(row_y + row_text_offset + 2)), &text_muted);

                // 下载速率
                const std::wstring down_text = FormatSpeed(row.download_speed);
                g.DrawString(down_text.c_str(), -1, &speed_font,
                    RectF(download_left, static_cast<float>(row_y + row_text_offset), download_width,
                        static_cast<float>(row_height - row_text_offset - 5)), &right_sf, &down_text_brush);

                // 上传速率
                const std::wstring up_text = FormatSpeed(row.upload_speed);
                g.DrawString(up_text.c_str(), -1, &speed_font,
                    RectF(upload_left, static_cast<float>(row_y + row_text_offset), upload_width,
                        static_cast<float>(row_height - row_text_offset - 5)), &right_sf, &up_text_brush);

                // 流量占比指示条（紫色）
                float bar_x = name_left;
                float bar_y = static_cast<float>(row_y + row_height - 5);
                float bar_w = static_cast<float>(width) - (2.0f * name_left);
                float bar_h = 4.5f;

                SolidBrush bar_track_brush(dark_mode_ ? Color(60, 80, 80, 90) : Color(45, 0, 0, 0));
                g.FillRectangle(&bar_track_brush, bar_x, bar_y, bar_w, bar_h);

                float fill_ratio = std::clamp(
                    static_cast<float>(row.Total()) / static_cast<float>(max_rate), 0.0f, 1.0f);
                float fill_w = std::max(4.5f, bar_w * fill_ratio);

                Color fill_color = dark_mode_ ? Color(255, 168, 85, 247) : Color(255, 126, 34, 206);
                SolidBrush fill_brush(fill_color);
                g.FillRectangle(&fill_brush, bar_x, bar_y, fill_w, bar_h);
            }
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
    const int list_top = HeaderHeight() + ColumnHeaderHeight();
    const int row_height = RowHeight();
    RECT client_rect{};
    GetClientRect(window, &client_rect);
    const int height = client_rect.bottom - client_rect.top;

    if (x < 16 || y < list_top || y >= height - 4) {
        return;
    }

    const int content_y = (y - list_top) + scroll_offset_;
    const std::size_t index = static_cast<std::size_t>(content_y / row_height);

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
    constexpr UINT_PTR kCmdViewConnections = 3;

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    std::wstring title_item_text = selected.name;
    if (selected.is_group_header) {
        title_item_text += L" (共 " + std::to_wstring(selected.child_count) + L" 个进程)";
    } else if (!selected.is_connection_item) {
        title_item_text += L" (PID: " + std::to_wstring(selected.pid) + L")";
    }
    InsertMenuW(menu, 0, MF_BYPOSITION | MF_STRING | MF_DISABLED, 0, title_item_text.c_str());
    InsertMenuW(menu, 1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

    if (selected.is_group_header) {
        InsertMenuW(menu, 2, MF_BYPOSITION | MF_STRING, kCmdOpenFileLocation, L"📂 打开组主进程文件位置");
        InsertMenuW(menu, 3, MF_BYPOSITION | MF_STRING, kCmdViewConnections, L"🌐 查看组网络连接明细...");
        InsertMenuW(menu, 4, MF_BYPOSITION | MF_STRING, kCmdTerminateProcess, L"⛔ 结束该应用组下的所有进程");
    } else if (!selected.is_connection_item) {
        InsertMenuW(menu, 2, MF_BYPOSITION | MF_STRING, kCmdOpenFileLocation, L"📂 打开文件位置");
        InsertMenuW(menu, 3, MF_BYPOSITION | MF_STRING, kCmdViewConnections, L"🌐 查看网络连接明细...");
        InsertMenuW(menu, 4, MF_BYPOSITION | MF_STRING, kCmdTerminateProcess, L"⛔ 结束进程");
    }

    POINT screen_pt{x, y};
    ClientToScreen(window, &screen_pt);

    const UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY;
    const UINT command = TrackPopupMenu(menu, flags, screen_pt.x, screen_pt.y, 0, window, nullptr);
    DestroyMenu(menu);

    if (command == kCmdOpenFileLocation) {
        if (selected.is_group_header) {
            std::uint32_t sample_pid = 0;
            {
                std::scoped_lock lock(snapshot_mutex_);
                auto tree = BuildProcessTree(snapshot_, grouping_mode_);
                for (const auto& g : tree) {
                    if (g.group_key == selected.group_key && !g.children.empty()) {
                        sample_pid = g.children[0].pid;
                        break;
                    }
                }
            }
            if (sample_pid != 0) {
                const std::wstring path = GetProcessPathByPid(sample_pid);
                OpenFileExplorerAndSelect(path);
            }
        } else {
            const std::wstring path = GetProcessPathByPid(selected.pid);
            OpenFileExplorerAndSelect(path);
        }
    } else if (command == kCmdViewConnections) {
        if (selected.is_group_header) {
            std::vector<std::uint32_t> group_pids;
            {
                std::scoped_lock lock(snapshot_mutex_);
                auto tree = BuildProcessTree(snapshot_, grouping_mode_);
                for (const auto& g : tree) {
                    if (g.group_key == selected.group_key) {
                        for (const auto& c : g.children) {
                            group_pids.push_back(c.pid);
                        }
                        break;
                    }
                }
            }
            if (group_pids.empty()) {
                group_pids.push_back(selected.pid);
            }
            ShowConnectionDetailsDialog(window, group_pids, selected.name);
        } else {
            ShowConnectionDetailsDialog(window, selected.pid, selected.name);
        }
    } else if (command == kCmdTerminateProcess) {
        if (selected.is_group_header) {
            const std::wstring msg = L"确定要强制结束应用【" + selected.name + L"】及其下的所有进程吗？";
            if (MessageBoxW(window, msg.c_str(), L"确认结束应用组", MB_YESNO | MB_ICONWARNING) == IDYES) {
                std::vector<std::uint32_t> pids_to_kill;
                {
                    std::scoped_lock lock(snapshot_mutex_);
                    auto tree = BuildProcessTree(snapshot_, grouping_mode_);
                    for (const auto& g : tree) {
                        if (g.group_key == selected.group_key) {
                            for (const auto& c : g.children) {
                                pids_to_kill.push_back(c.pid);
                            }
                            break;
                        }
                    }
                }
                for (std::uint32_t pid : pids_to_kill) {
                    TerminateProcessByPid(pid);
                }
            }
        } else {
            const std::wstring msg = L"确定要结束进程【" + selected.name + L" (PID: " + std::to_wstring(selected.pid) + L")】吗？";
            if (MessageBoxW(window, msg.c_str(), L"确认结束进程", MB_YESNO | MB_ICONWARNING) == IDYES) {
                TerminateProcessByPid(selected.pid);
            }
        }
    }
}

LRESULT CALLBACK FlyoutWindow::WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* self = reinterpret_cast<FlyoutWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        self = static_cast<FlyoutWindow*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    switch (message) {
    case WM_PAINT:
        if (self) {
            self->Paint(window);
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (self) {
            self->OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wparam));
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (self) {
            self->OnLButtonDown(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        }
        return 0;
    case WM_MOUSEMOVE:
        if (self) {
            self->OnMouseMove(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        }
        return 0;
    case WM_LBUTTONUP:
        if (self) {
            self->OnLButtonUp();
        }
        return 0;
    case WM_RBUTTONUP:
        if (self) {
            self->ShowProcessContextMenu(window, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
        }
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(wparam) == WA_INACTIVE && self) {
            self->Hide();
        }
        return 0;
    case WM_DESTROY:
        if (self) {
            self->window_ = nullptr;
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}
