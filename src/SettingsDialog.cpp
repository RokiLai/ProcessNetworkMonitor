#include "SettingsDialog.h"

#include "DiagnosticLog.h"

#include <shellapi.h>

#include <array>
#include <string>

namespace {
constexpr wchar_t kSettingsWindowClass[] = L"ProcessNetworkMonitorSettings";
constexpr int kWindowWidth = 560;
constexpr int kWindowHeight = 370;

constexpr int kGroupingCombo = 1001;
constexpr int kRetentionCombo = 1002;
constexpr int kViewLogButton = 1003;
constexpr int kOpenLogDirectoryButton = 1004;

struct DialogState {
    ProcessGroupingMode original_grouping{};
    ProcessGroupingMode selected_grouping{};
    unsigned int original_retention{};
    unsigned int selected_retention{};
    bool accepted{};
    HWND grouping_combo{};
    HWND retention_combo{};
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

std::wstring LogDirectory() {
    const std::wstring path = DiagnosticLogPath();
    const std::size_t separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? std::wstring{} : path.substr(0, separator);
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
        AddControl(window, L"BUTTON", L"显示", BS_GROUPBOX, 16, 14, 512, 92);
        AddControl(window, L"STATIC", L"进程分组：", SS_LEFT | SS_CENTERIMAGE,
            32, 44, 122, 30);
        state->grouping_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 44, 260, 160, kGroupingCombo);
        constexpr std::array<const wchar_t*, 4> grouping_items{
            L"自动（进程树 + 同名进程）", L"仅进程树", L"仅同名进程", L"不分组"};
        for (const wchar_t* item : grouping_items) {
            SendMessageW(state->grouping_combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
        }
        SendMessageW(state->grouping_combo, CB_SETCURSEL,
            static_cast<WPARAM>(state->original_grouping), 0);

        AddControl(window, L"BUTTON", L"日志", BS_GROUPBOX, 16, 116, 512, 116);
        AddControl(window, L"STATIC", L"保留时间：", SS_LEFT | SS_CENTERIMAGE,
            32, 145, 122, 30);
        state->retention_combo = AddControl(window, L"COMBOBOX", L"",
            CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 160, 145, 260, 160, kRetentionCombo);
        constexpr std::array<const wchar_t*, 4> retention_items{
            L"1 天", L"3 天", L"1 周", L"1 个月"};
        constexpr std::array<unsigned int, 4> retention_values{1, 3, 7, 30};
        int retention_selection = 2;
        for (std::size_t index = 0; index < retention_items.size(); ++index) {
            SendMessageW(state->retention_combo, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(retention_items[index]));
            if (retention_values[index] == state->original_retention) {
                retention_selection = static_cast<int>(index);
            }
        }
        SendMessageW(state->retention_combo, CB_SETCURSEL, retention_selection, 0);

        AddControl(window, L"BUTTON", L"查看日志", BS_PUSHBUTTON | WS_TABSTOP,
            160, 187, 150, 30, kViewLogButton);
        AddControl(window, L"BUTTON", L"打开日志目录", BS_PUSHBUTTON | WS_TABSTOP,
            320, 187, 184, 30, kOpenLogDirectoryButton);

        AddControl(window, L"BUTTON", L"保存", BS_DEFPUSHBUTTON | WS_TABSTOP,
            350, 270, 84, 34, IDOK);
        AddControl(window, L"BUTTON", L"取消", BS_PUSHBUTTON | WS_TABSTOP,
            444, 270, 84, 34, IDCANCEL);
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
            OpenPath(window, LogDirectory());
            return 0;
        case IDOK: {
            const LRESULT grouping_index = SendMessageW(state->grouping_combo, CB_GETCURSEL, 0, 0);
            const LRESULT retention_index = SendMessageW(state->retention_combo, CB_GETCURSEL, 0, 0);
            constexpr std::array<unsigned int, 4> retention_values{1, 3, 7, 30};
            if (grouping_index < 0 || grouping_index > 3 ||
                retention_index < 0 || retention_index >= static_cast<LRESULT>(retention_values.size())) {
                MessageBoxW(window, L"请选择有效的设置。", L"设置错误", MB_OK | MB_ICONERROR);
                return 0;
            }
            state->selected_grouping = static_cast<ProcessGroupingMode>(grouping_index);
            state->selected_retention = retention_values[static_cast<std::size_t>(retention_index)];
            if (!SaveProcessGroupingMode(state->selected_grouping) ||
                !SetDiagnosticLogRetentionDays(state->selected_retention)) {
                MessageBoxW(window, L"无法保存设置。", L"保存失败", MB_OK | MB_ICONERROR);
                return 0;
            }
            state->accepted = true;
            MessageBoxW(window, L"设置已成功保存并立即生效。",
                L"保存成功", MB_OK | MB_ICONINFORMATION);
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

bool ShowSettingsDialog(HWND parent, ProcessGroupingMode& grouping_mode, unsigned int& retention_days) {
    if (!EnsureSettingsWindowClass()) {
        return false;
    }
    DialogState state{grouping_mode, grouping_mode, retention_days, retention_days};
    HWND window = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
        kSettingsWindowClass, L"Process Network Monitor 设置",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        CW_USEDEFAULT, CW_USEDEFAULT, kWindowWidth, kWindowHeight,
        parent, nullptr, GetModuleHandleW(nullptr), &state);
    if (!window) {
        return false;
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
        state.selected_retention != state.original_retention;
    grouping_mode = state.selected_grouping;
    retention_days = state.selected_retention;
    return changed;
}
