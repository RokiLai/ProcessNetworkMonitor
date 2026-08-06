#include "SettingsDialog.h"

#include "DiagnosticLog.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>

#include <array>
#include <string>

namespace {
constexpr wchar_t kSettingsWindowClass[] = L"ProcessNetworkMonitorSettings";
constexpr int kWindowWidth = 560;
constexpr int kWindowHeight = 452;

constexpr int kGroupingCombo = 1001;
constexpr int kRetentionCombo = 1002;
constexpr int kViewLogButton = 1003;
constexpr int kOpenLogDirectoryButton = 1004;
constexpr int kFontSizeCombo = 1005;
constexpr int kLogDirectoryEdit = 1006;
constexpr int kBrowseLogDirectoryButton = 1007;
constexpr int kCornerRadiusCombo = 1008;

struct DialogState {
    ProcessGroupingMode original_grouping{};
    ProcessGroupingMode selected_grouping{};
    unsigned int original_retention{};
    unsigned int selected_retention{};
    int original_font_size{};
    int selected_font_size{};
    int original_corner_radius{};
    int selected_corner_radius{};
    std::wstring original_log_directory;
    std::wstring selected_log_directory;
    bool accepted{};
    HWND grouping_combo{};
    HWND retention_combo{};
    HWND font_size_combo{};
    HWND corner_radius_combo{};
    HWND log_directory_edit{};
};

void ApplyDefaultFont(HWND control) {
    SendMessageW(control, WM_SETFONT,
        reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
}

HWND AddControl(
    HWND parent,
    const wchar_t* class_name,
    const wchar_t* text,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    int id = 0) {
    HWND control = CreateWindowExW(0, class_name, text,
        WS_CHILD | WS_VISIBLE | style, x, y, width, height, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    ApplyDefaultFont(control);
    return control;
}

std::wstring ControlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(length));
    return value;
}

int CALLBACK BrowseCallback(HWND window, UINT message, LPARAM, LPARAM data) {
    if (message == BFFM_INITIALIZED && data) {
        const auto* initial = reinterpret_cast<const std::wstring*>(data);
        SendMessageW(window, BFFM_SETSELECTIONW, TRUE,
            reinterpret_cast<LPARAM>(initial->c_str()));
    }
    return 0;
}

std::wstring BrowseForDirectory(HWND owner, const std::wstring& initial) {
    BROWSEINFOW info{};
    info.hwndOwner = owner;
    info.lpszTitle = L"选择诊断日志保存目录";
    info.ulFlags = BIF_RETURNONLYFSDIRS;
    info.lpfn = BrowseCallback;
    info.lParam = reinterpret_cast<LPARAM>(&initial);
    PIDLIST_ABSOLUTE selected = SHBrowseForFolderW(&info);
    if (!selected) {
        return {};
    }
    std::array<wchar_t, 32768> path{};
    const bool converted = SHGetPathFromIDListW(selected, path.data()) != FALSE;
    CoTaskMemFree(selected);
    return converted ? std::wstring(path.data()) : std::wstring{};
}

bool OpenPath(HWND owner, const std::wstring& path) {
    const HINSTANCE opened = ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(opened) > 32) {
        return true;
    }
    const std::wstring message = L"无法打开：\n" + path;
    MessageBoxW(owner, message.c_str(), L"打开失败", MB_OK | MB_ICONERROR);
    return false;
}

void CenterWindow(HWND window, HWND parent) {
    RECT target{};
    if (!parent || !GetWindowRect(parent, &target)) {
        target.left = 0;
        target.top = 0;
        target.right = GetSystemMetrics(SM_CXSCREEN);
        target.bottom = GetSystemMetrics(SM_CYSCREEN);
    }
    RECT window_rect{};
    GetWindowRect(window, &window_rect);
    const int width = window_rect.right - window_rect.left;
    const int height = window_rect.bottom - window_rect.top;
    SetWindowPos(window, nullptr,
        target.left + ((target.right - target.left) - width) / 2,
        target.top + ((target.bottom - target.top) - height) / 2,
        0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT CALLBACK SettingsWindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<DialogState*>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
    }

    switch (message) {
    case WM_CREATE: {
        // 1. 显示与外观分组
        AddControl(window, L"BUTTON", L"显示与外观", BS_GROUPBOX, 16, 14, 512, 176);
        
        AddControl(window, L"STATIC", L"进程分组：", SS_LEFT | SS_CENTERIMAGE, 32, 40, 122, 30);
        state->grouping_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 40, 260, 160, kGroupingCombo);
        constexpr std::array<const wchar_t*, 4> grouping_items{
            L"自动（进程树 + 同名进程）", L"仅进程树", L"仅同名进程", L"不分组"};
        for (const wchar_t* item : grouping_items) {
            SendMessageW(state->grouping_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
        }
        SendMessageW(state->grouping_combo, CB_SETCURSEL, static_cast<WPARAM>(state->original_grouping), 0);

        AddControl(window, L"STATIC", L"字体大小：", SS_LEFT | SS_CENTERIMAGE, 32, 82, 122, 30);
        state->font_size_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 82, 260, 180, kFontSizeCombo);
        constexpr std::array<int, 11> font_size_values{14, 16, 18, 19, 20, 22, 24, 26, 28, 30, 32};
        int font_size_selection = 3;
        for (std::size_t index = 0; index < font_size_values.size(); ++index) {
            const std::wstring label = std::to_wstring(font_size_values[index]) + L" 像素";
            SendMessageW(state->font_size_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
            if (font_size_values[index] == state->original_font_size) {
                font_size_selection = static_cast<int>(index);
            }
        }
        SendMessageW(state->font_size_combo, CB_SETCURSEL, font_size_selection, 0);

        AddControl(window, L"STATIC", L"弹窗圆角：", SS_LEFT | SS_CENTERIMAGE, 32, 124, 122, 30);
        state->corner_radius_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 124, 260, 180, kCornerRadiusCombo);
        constexpr std::array<int, 8> corner_radius_values{0, 2, 3, 4, 6, 8, 12, 16};
        constexpr std::array<const wchar_t*, 8> corner_radius_labels{
            L"0 像素 (直角)", L"2 像素", L"3 像素 (精细)", L"4 像素", L"6 像素 (适中)", L"8 像素 (圆润)", L"12 像素 (大圆角)", L"16 像素"};
        int corner_radius_selection = 2; // 默认 3 像素
        for (std::size_t index = 0; index < corner_radius_values.size(); ++index) {
            SendMessageW(state->corner_radius_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(corner_radius_labels[index]));
            if (corner_radius_values[index] == state->original_corner_radius) {
                corner_radius_selection = static_cast<int>(index);
            }
        }
        SendMessageW(state->corner_radius_combo, CB_SETCURSEL, corner_radius_selection, 0);

        // 2. 日志分组
        AddControl(window, L"BUTTON", L"日志与存储", BS_GROUPBOX, 16, 202, 512, 175);

        AddControl(window, L"STATIC", L"保留时间：", SS_LEFT | SS_CENTERIMAGE, 32, 228, 122, 30);
        state->retention_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 228, 260, 160, kRetentionCombo);
        constexpr std::array<const wchar_t*, 4> retention_items{
            L"1 天", L"3 天", L"1 周", L"1 个月"};
        constexpr std::array<unsigned int, 4> retention_values{1, 3, 7, 30};
        int retention_selection = 2;
        for (std::size_t index = 0; index < retention_items.size(); ++index) {
            SendMessageW(state->retention_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(retention_items[index]));
            if (retention_values[index] == state->original_retention) {
                retention_selection = static_cast<int>(index);
            }
        }
        SendMessageW(state->retention_combo, CB_SETCURSEL, retention_selection, 0);

        AddControl(window, L"STATIC", L"保存目录：", SS_LEFT | SS_CENTERIMAGE, 32, 270, 122, 30);
        state->log_directory_edit = AddControl(window, L"EDIT",
            state->original_log_directory.c_str(), ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER,
            160, 270, 260, 30, kLogDirectoryEdit);
        AddControl(window, L"BUTTON", L"浏览…", BS_PUSHBUTTON | WS_TABSTOP, 430, 270, 74, 30, kBrowseLogDirectoryButton);

        AddControl(window, L"BUTTON", L"查看日志", BS_PUSHBUTTON | WS_TABSTOP, 160, 324, 150, 30, kViewLogButton);
        AddControl(window, L"BUTTON", L"打开日志目录", BS_PUSHBUTTON | WS_TABSTOP, 320, 324, 184, 30, kOpenLogDirectoryButton);

        // 底部保存与取消
        AddControl(window, L"BUTTON", L"保存", BS_DEFPUSHBUTTON | WS_TABSTOP, 350, 392, 84, 34, IDOK);
        AddControl(window, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP, 444, 392, 84, 34, IDCANCEL);
        return 0;
    }
    case WM_COMMAND:
        if (!state) {
            break;
        }
        switch (LOWORD(wparam)) {
        case kViewLogButton:
            DiagnosticLog("log opened from plugin settings");
            OpenPath(window, DiagnosticLogPath());
            return 0;
        case kOpenLogDirectoryButton:
            OpenPath(window, ControlText(state->log_directory_edit));
            return 0;
        case kBrowseLogDirectoryButton: {
            const std::wstring selected = BrowseForDirectory(
                window, ControlText(state->log_directory_edit));
            if (!selected.empty()) {
                SetWindowTextW(state->log_directory_edit, selected.c_str());
            }
            return 0;
        }
        case IDOK: {
            const LRESULT grouping_index = SendMessageW(state->grouping_combo, CB_GETCURSEL, 0, 0);
            const LRESULT font_size_index = SendMessageW(state->font_size_combo, CB_GETCURSEL, 0, 0);
            const LRESULT corner_radius_index = SendMessageW(state->corner_radius_combo, CB_GETCURSEL, 0, 0);
            const LRESULT retention_index = SendMessageW(state->retention_combo, CB_GETCURSEL, 0, 0);
            constexpr std::array<unsigned int, 4> retention_values{1, 3, 7, 30};
            constexpr std::array<int, 11> font_size_values{14, 16, 18, 19, 20, 22, 24, 26, 28, 30, 32};
            constexpr std::array<int, 8> corner_radius_values{0, 2, 3, 4, 6, 8, 12, 16};

            if (grouping_index < 0 || grouping_index > 3 ||
                font_size_index < 0 || font_size_index >= static_cast<LRESULT>(font_size_values.size()) ||
                corner_radius_index < 0 || corner_radius_index >= static_cast<LRESULT>(corner_radius_values.size()) ||
                retention_index < 0 || retention_index >= static_cast<LRESULT>(retention_values.size())) {
                MessageBoxW(window, L"请选择有效的设置。", L"设置错误", MB_OK | MB_ICONERROR);
                return 0;
            }

            state->selected_grouping = static_cast<ProcessGroupingMode>(grouping_index);
            state->selected_font_size = font_size_values[static_cast<std::size_t>(font_size_index)];
            state->selected_corner_radius = corner_radius_values[static_cast<std::size_t>(corner_radius_index)];
            state->selected_retention = retention_values[static_cast<std::size_t>(retention_index)];
            state->selected_log_directory = ControlText(state->log_directory_edit);

            if (state->selected_log_directory.empty()) {
                MessageBoxW(window, L"日志保存目录不能为空。", L"设置错误", MB_OK | MB_ICONERROR);
                return 0;
            }

            if (!SaveProcessGroupingMode(state->selected_grouping) ||
                !SaveFlyoutFontSize(state->selected_font_size) ||
                !SaveFlyoutCornerRadius(state->selected_corner_radius) ||
                !SetDiagnosticLogDirectory(state->selected_log_directory) ||
                !SetDiagnosticLogRetentionDays(state->selected_retention)) {
                MessageBoxW(window, L"无法保存设置。", L"保存失败", MB_OK | MB_ICONERROR);
                return 0;
            }

            state->accepted = true;
            MessageBoxW(window, L"设置已成功保存并立即生效。", L"保存成功", MB_OK | MB_ICONINFORMATION);
            DestroyWindow(window);
            return 0;
        }
        case IDCANCEL:
            DestroyWindow(window);
            return 0;
        default:
            break;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

ATOM EnsureSettingsWindowClass() {
    static ATOM atom{};
    if (atom) {
        return atom;
    }
    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.lpfnWndProc = SettingsWindowProc;
    window_class.hInstance = GetModuleHandleW(nullptr);
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    window_class.lpszClassName = kSettingsWindowClass;
    atom = RegisterClassExW(&window_class);
    return atom;
}
} // namespace

bool ShowSettingsDialog(
    HWND parent,
    ProcessGroupingMode& grouping_mode,
    unsigned int& retention_days,
    int& font_size,
    int& corner_radius,
    std::wstring& log_directory) {
    if (!EnsureSettingsWindowClass()) {
        return false;
    }
    DialogState state{};
    state.original_grouping = grouping_mode;
    state.selected_grouping = grouping_mode;
    state.original_retention = retention_days;
    state.selected_retention = retention_days;
    state.original_font_size = font_size;
    state.selected_font_size = font_size;
    state.original_corner_radius = corner_radius;
    state.selected_corner_radius = corner_radius;
    state.original_log_directory = log_directory;
    state.selected_log_directory = log_directory;

    RECT window_rect{0, 0, kWindowWidth, kWindowHeight};
    AdjustWindowRectEx(&window_rect, WS_CAPTION | WS_SYSMENU | WS_POPUP, FALSE, WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT);
    const int actual_width = window_rect.right - window_rect.left;
    const int actual_height = window_rect.bottom - window_rect.top;

    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
        kSettingsWindowClass, L"Process Network Monitor 设置",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, actual_width, actual_height,
        parent, nullptr, GetModuleHandleW(nullptr), &state);
    if (!window) {
        return false;
    }

    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    DWORD dwValue = 1;
    DWORD dwSize = sizeof(dwValue);
    if (RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &dwValue, &dwSize) == ERROR_SUCCESS && dwValue == 0) {
        BOOL is_dark = TRUE;
        DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &is_dark, sizeof(is_dark));
    }

    CenterWindow(window, parent);
    if (parent) {
        EnableWindow(parent, FALSE);
    }
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);

    MSG message{};
    while (IsWindow(window) && GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (parent) {
        EnableWindow(parent, TRUE);
        SetActiveWindow(parent);
    }

    if (!state.accepted) {
        return false;
    }
    const bool changed = state.selected_grouping != state.original_grouping ||
        state.selected_retention != state.original_retention ||
        state.selected_font_size != state.original_font_size ||
        state.selected_corner_radius != state.original_corner_radius ||
        state.selected_log_directory != state.original_log_directory;
    grouping_mode = state.selected_grouping;
    retention_days = state.selected_retention;
    font_size = state.selected_font_size;
    corner_radius = state.selected_corner_radius;
    log_directory = state.selected_log_directory;
    return changed;
}
