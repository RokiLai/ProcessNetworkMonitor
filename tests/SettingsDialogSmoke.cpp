#include "SettingsDialog.h"
#include "DiagnosticLog.h"

#include <windows.h>

#include <atomic>
#include <iostream>
#include <string>
#include <thread>

namespace {
std::atomic_int combo_boxes{};
std::atomic_int buttons{};
std::atomic_bool bottom_buttons_visible{};
DWORD target_process_id{};
HWND target_dialog{};

BOOL CALLBACK CountControls(HWND window, LPARAM) {
    wchar_t class_name[64]{};
    GetClassNameW(window, class_name, static_cast<int>(_countof(class_name)));
    if (_wcsicmp(class_name, L"ComboBox") == 0) {
        ++combo_boxes;
    } else if (_wcsicmp(class_name, L"Button") == 0) {
        ++buttons;
    }
    return TRUE;
}

BOOL CALLBACK FindOwnDialog(HWND window, LPARAM) {
    DWORD process_id{};
    GetWindowThreadProcessId(window, &process_id);
    if (process_id != target_process_id) {
        return TRUE;
    }
    wchar_t class_name[64]{};
    GetClassNameW(window, class_name, static_cast<int>(_countof(class_name)));
    if (wcscmp(class_name, L"ProcessNetworkMonitorSettings") == 0) {
        target_dialog = window;
        return FALSE;
    }
    return TRUE;
}
} // namespace

int wmain() {
    target_process_id = GetCurrentProcessId();
    std::atomic_bool found{};
    std::thread observer([&] {
        for (int attempt = 0; attempt < 100; ++attempt) {
            target_dialog = nullptr;
            EnumWindows(FindOwnDialog, 0);
            HWND dialog = target_dialog;
            if (dialog) {
                found = true;
                Sleep(200);
                EnumChildWindows(dialog, CountControls, 0);
                RECT client{};
                GetClientRect(dialog, &client);
                bool layout_ok = true;
                for (int id : {IDOK, IDCANCEL}) {
                    HWND button = GetDlgItem(dialog, id);
                    RECT rectangle{};
                    if (!button || !IsWindowVisible(button) || !GetWindowRect(button, &rectangle)) {
                        layout_ok = false;
                        continue;
                    }
                    MapWindowPoints(HWND_DESKTOP, dialog,
                        reinterpret_cast<POINT*>(&rectangle), 2);
                    if (rectangle.left < client.left || rectangle.top < client.top ||
                        rectangle.right > client.right || rectangle.bottom > client.bottom) {
                        layout_ok = false;
                    }
                }
                bottom_buttons_visible = layout_ok;
                PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                return;
            }
            Sleep(50);
        }
    });

    ProcessGroupingMode grouping = ProcessGroupingMode::Automatic;
    unsigned int retention = 7;
    int font_size = kDefaultFlyoutFontSize;
    int corner_radius = kDefaultFlyoutCornerRadius;
    std::wstring log_directory = DiagnosticLogDirectory();
    ShowSettingsDialog(nullptr, grouping, retention, font_size, corner_radius, log_directory);
    observer.join();

    std::wcout << L"found=" << found.load()
               << L" combos=" << combo_boxes.load()
               << L" buttons=" << buttons.load()
               << L" bottom_visible=" << bottom_buttons_visible.load() << L'\n';
    return found && combo_boxes == 4 && buttons >= 6 && bottom_buttons_visible ? 0 : 1;
}
