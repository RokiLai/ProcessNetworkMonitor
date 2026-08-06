#include "ConnectionDetailsDialog.h"

#include "NetworkConnections.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <set>
#include <sstream>
#include <vector>

namespace {

constexpr wchar_t kConnWindowClass[] = L"ProcessNetworkMonitorConnDetails";
constexpr int kDefaultWidth = 800;
constexpr int kDefaultHeight = 560;

constexpr int kListViewId = 2001;
constexpr int kRefreshButtonId = 2002;
constexpr int kCloseButtonId = 2003;

constexpr UINT_PTR kCmdCopySelected = 3001;
constexpr UINT_PTR kCmdSelectAll = 3002;

struct CellCoord {
    int row{-1};
    int col{-1};

    bool operator==(const CellCoord& other) const {
        return row == other.row && col == other.col;
    }
    bool operator<(const CellCoord& other) const {
        if (row != other.row) return row < other.row;
        return col < other.col;
    }
};

struct ConnState {
    std::vector<std::uint32_t> pids;
    std::wstring process_name;
    HWND label{};
    HWND list_view{};
    HWND refresh_btn{};
    HWND close_btn{};
    bool multi_process{false};

    CellCoord anchor_cell{-1, -1};
    CellCoord focus_cell{-1, -1};
    std::set<CellCoord> selected_cells;
    bool is_selecting{false};
};

WNDPROC g_old_listview_proc = nullptr;

void SetClipboardText(HWND owner, const std::wstring& text) {
    if (text.empty() || !OpenClipboard(owner)) return;
    EmptyClipboard();
    const std::size_t size = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, size);
    if (handle) {
        void* buffer = GlobalLock(handle);
        if (buffer) {
            std::memcpy(buffer, text.c_str(), size);
            GlobalUnlock(handle);
            SetClipboardData(CF_UNICODETEXT, handle);
        }
    }
    CloseClipboard();
}

void CopySelectedCells(HWND window, HWND list_view, ConnState* state) {
    if (!state || state->selected_cells.empty()) return;

    int min_r = 999999, max_r = -1, min_c = 999999, max_c = -1;
    for (const auto& cell : state->selected_cells) {
        min_r = std::min(min_r, cell.row);
        max_r = std::max(max_r, cell.row);
        min_c = std::min(min_c, cell.col);
        max_c = std::max(max_c, cell.col);
    }

    std::wostringstream oss;
    bool first_row = true;
    for (int r = min_r; r <= max_r; ++r) {
        bool row_has_selection = false;
        std::wstring line;
        bool first_col = true;
        for (int c = min_c; c <= max_c; ++c) {
            if (!first_col) line += L"\t";
            first_col = false;
            if (state->selected_cells.contains({ r, c })) {
                row_has_selection = true;
                wchar_t buf[256]{};
                ListView_GetItemText(list_view, r, c, buf, 256);
                line += buf;
            }
        }
        if (row_has_selection) {
            if (!first_row) oss << L"\r\n";
            first_row = false;
            oss << line;
        }
    }

    if (!first_row) {
        SetClipboardText(window, oss.str());
    }
}

LRESULT CALLBACK ListViewSubclassProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    HWND dialog = GetParent(window);
    auto state = reinterpret_cast<ConnState*>(GetWindowLongPtrW(dialog, GWLP_USERDATA));

    if (state && state->list_view == window) {
        switch (message) {
        case WM_LBUTTONDOWN: {
            POINT pt{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
            LVHITTESTINFO hti{};
            hti.pt = pt;
            ListView_SubItemHitTest(window, &hti);

            if (hti.iItem >= 0 && hti.iSubItem >= 0) {
                SetFocus(window);
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

                CellCoord hit{ hti.iItem, hti.iSubItem };

                if (ctrl) {
                    if (state->selected_cells.contains(hit)) {
                        state->selected_cells.erase(hit);
                    } else {
                        state->selected_cells.insert(hit);
                    }
                    state->focus_cell = hit;
                } else if (shift && state->anchor_cell.row >= 0) {
                    state->selected_cells.clear();
                    int min_r = std::min(state->anchor_cell.row, hit.row);
                    int max_r = std::max(state->anchor_cell.row, hit.row);
                    int min_c = std::min(state->anchor_cell.col, hit.col);
                    int max_c = std::max(state->anchor_cell.col, hit.col);

                    for (int r = min_r; r <= max_r; ++r) {
                        for (int c = min_c; c <= max_c; ++c) {
                            state->selected_cells.insert({ r, c });
                        }
                    }
                    state->focus_cell = hit;
                } else {
                    state->selected_cells.clear();
                    state->anchor_cell = hit;
                    state->focus_cell = hit;
                    state->selected_cells.insert(hit);
                    state->is_selecting = true;
                    SetCapture(window);
                }
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            if (state->is_selecting && (wparam & MK_LBUTTON)) {
                POINT pt{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
                LVHITTESTINFO hti{};
                hti.pt = pt;
                ListView_SubItemHitTest(window, &hti);

                if (hti.iItem >= 0 && hti.iSubItem >= 0) {
                    CellCoord hit{ hti.iItem, hti.iSubItem };
                    if (!(hit == state->focus_cell)) {
                        state->selected_cells.clear();
                        int min_r = std::min(state->anchor_cell.row, hit.row);
                        int max_r = std::max(state->anchor_cell.row, hit.row);
                        int min_c = std::min(state->anchor_cell.col, hit.col);
                        int max_c = std::max(state->anchor_cell.col, hit.col);

                        for (int r = min_r; r <= max_r; ++r) {
                            for (int c = min_c; c <= max_c; ++c) {
                                state->selected_cells.insert({ r, c });
                            }
                        }
                        state->focus_cell = hit;
                        InvalidateRect(window, nullptr, FALSE);
                    }
                }
            }
            break;
        }
        case WM_LBUTTONUP: {
            if (state->is_selecting) {
                state->is_selecting = false;
                ReleaseCapture();
            }
            break;
        }
        case WM_RBUTTONDOWN: {
            POINT pt{ GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam) };
            LVHITTESTINFO hti{};
            hti.pt = pt;
            ListView_SubItemHitTest(window, &hti);

            if (hti.iItem >= 0 && hti.iSubItem >= 0) {
                CellCoord hit{ hti.iItem, hti.iSubItem };
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (!ctrl && !state->selected_cells.contains(hit)) {
                    state->selected_cells.clear();
                    state->anchor_cell = hit;
                    state->focus_cell = hit;
                    state->selected_cells.insert(hit);
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
            break;
        }
        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (ctrl && (wparam == 'C' || wparam == 'c')) {
                CopySelectedCells(dialog, window, state);
                return 0;
            } else if (ctrl && (wparam == 'A' || wparam == 'a')) {
                int total_items = ListView_GetItemCount(window);
                int num_cols = state->multi_process ? 5 : 4;
                state->selected_cells.clear();
                for (int r = 0; r < total_items; ++r) {
                    for (int c = 0; c < num_cols; ++c) {
                        state->selected_cells.insert({ r, c });
                    }
                }
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            break;
        }
        }
    }

    return CallWindowProcW(g_old_listview_proc, window, message, wparam, lparam);
}

void AdjustColumnWidths(HWND list_view, bool multi_process) {
    RECT rect{};
    GetClientRect(list_view, &rect);
    int client_w = rect.right - rect.left;
    if (client_w <= 0) return;

    const int num_cols = multi_process ? 5 : 4;

    int total_width = 0;
    for (int i = 0; i < num_cols; ++i) {
        ListView_SetColumnWidth(list_view, i, LVSCW_AUTOSIZE_USEHEADER);
        int col_w = ListView_GetColumnWidth(list_view, i);

        if (!multi_process) {
            if (i == 0) col_w = std::max(col_w, 80);   // 协议
            if (i == 1) col_w = std::max(col_w, 220);  // 本地地址
            if (i == 2) col_w = std::max(col_w, 240);  // 远程地址
            if (i == 3) col_w = std::max(col_w, 140);  // 状态
        } else {
            if (i == 0) col_w = std::max(col_w, 75);   // 协议
            if (i == 1) col_w = std::max(col_w, 150);  // 进程 / PID
            if (i == 2) col_w = std::max(col_w, 200);  // 本地地址
            if (i == 3) col_w = std::max(col_w, 220);  // 远程地址
            if (i == 4) col_w = std::max(col_w, 140);  // 状态
        }
        ListView_SetColumnWidth(list_view, i, col_w);
        total_width += col_w;
    }

    int avail_w = client_w - 20;
    if (total_width < avail_w) {
        int extra = avail_w - total_width;
        int remote_col_idx = multi_process ? 3 : 2;
        int cur_remote_w = ListView_GetColumnWidth(list_view, remote_col_idx);
        ListView_SetColumnWidth(list_view, remote_col_idx, cur_remote_w + extra);
    }
}

void PopulateListView(ConnState* state) {
    if (!state || !state->list_view) return;
    HWND list_view = state->list_view;

    ListView_DeleteAllItems(list_view);
    std::size_t item_index = 0;
    std::size_t total_conns = 0;

    for (std::uint32_t pid : state->pids) {
        const auto connections = GetProcessConnections(pid);
        total_conns += connections.size();

        for (const auto& conn : connections) {
            LVITEMW item{};
            item.mask = LVIF_TEXT;
            item.iItem = static_cast<int>(item_index);

            int sub_idx = 0;
            // Protocol
            item.iSubItem = sub_idx++;
            item.pszText = const_cast<wchar_t*>(conn.protocol.c_str());
            ListView_InsertItem(list_view, &item);

            // Process / PID (if multi_process)
            if (state->multi_process) {
                std::wstring pid_info = L"PID: " + std::to_wstring(pid);
                ListView_SetItemText(list_view, static_cast<int>(item_index), sub_idx++, const_cast<wchar_t*>(pid_info.c_str()));
            }

            // Local Address
            ListView_SetItemText(list_view, static_cast<int>(item_index), sub_idx++, const_cast<wchar_t*>(conn.local_address.c_str()));

            // Remote Address
            ListView_SetItemText(list_view, static_cast<int>(item_index), sub_idx++, const_cast<wchar_t*>(conn.remote_address.c_str()));

            // State
            ListView_SetItemText(list_view, static_cast<int>(item_index), sub_idx++, const_cast<wchar_t*>(conn.state.c_str()));

            ++item_index;
        }
    }

    if (state->label) {
        std::wostringstream oss;
        oss << L"应用: " << state->process_name;
        if (!state->multi_process && !state->pids.empty()) {
            oss << L" (PID: " << state->pids[0] << L")";
        } else if (state->multi_process) {
            oss << L" (共 " << state->pids.size() << L" 个进程)";
        }
        oss << L"  —  活跃连接数: " << total_conns;
        SetWindowTextW(state->label, oss.str().c_str());
    }

    AdjustColumnWidths(list_view, state->multi_process);
}

LRESULT CALLBACK ConnProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto state = reinterpret_cast<ConnState*>(GetWindowLongPtrW(window, GWLP_USERDATA));

    switch (message) {
    case WM_NCCREATE: {
        auto cs = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    case WM_CREATE: {
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

        HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

        // Subheader Label
        HWND label = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOTIFY,
            16, 12, 750, 24, window, nullptr, nullptr, nullptr);
        SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        if (state) {
            state->label = label;
        }

        // ListView
        INITCOMMONCONTROLSEX icex{};
        icex.dwSize = sizeof(icex);
        icex.dwICC = ICC_LISTVIEW_CLASSES;
        InitCommonControlsEx(&icex);

        HWND list_view = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
            WS_CHILD | WS_VISIBLE | LVS_REPORT | WS_VSCROLL | WS_HSCROLL,
            16, 40, 752, 430, window, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kListViewId)),
            nullptr, nullptr);
        SendMessageW(list_view, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        ListView_SetExtendedListViewStyle(list_view, LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

        g_old_listview_proc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(list_view, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(ListViewSubclassProc)));

        if (state) {
            state->list_view = list_view;
            state->multi_process = state->pids.size() > 1;

            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH;
            int col_idx = 0;

            col.pszText = const_cast<wchar_t*>(L"协议");
            col.cx = 70;
            ListView_InsertColumn(list_view, col_idx++, &col);

            if (state->multi_process) {
                col.pszText = const_cast<wchar_t*>(L"进程 / PID");
                col.cx = 140;
                ListView_InsertColumn(list_view, col_idx++, &col);
            }

            col.pszText = const_cast<wchar_t*>(L"本地地址");
            col.cx = 220;
            ListView_InsertColumn(list_view, col_idx++, &col);

            col.pszText = const_cast<wchar_t*>(L"远程地址");
            col.cx = 240;
            ListView_InsertColumn(list_view, col_idx++, &col);

            col.pszText = const_cast<wchar_t*>(L"状态");
            col.cx = 100;
            ListView_InsertColumn(list_view, col_idx++, &col);

            PopulateListView(state);
        }

        // Buttons
        HWND refresh_btn = CreateWindowExW(0, L"BUTTON", L"刷新", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            560, 480, 90, 32, window, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kRefreshButtonId)),
            nullptr, nullptr);
        SendMessageW(refresh_btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

        HWND close_btn = CreateWindowExW(0, L"BUTTON", L"关闭", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            664, 480, 104, 32, window, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCloseButtonId)),
            nullptr, nullptr);
        SendMessageW(close_btn, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);

        if (state) {
            state->refresh_btn = refresh_btn;
            state->close_btn = close_btn;
        }

        SetTimer(window, 100, 2000, nullptr);
        return 0;
    }
    case WM_SIZE: {
        int width = LOWORD(lparam);
        int height = HIWORD(lparam);
        if (width > 0 && height > 0 && state) {
            int margin = 16;
            int btn_h = 32;
            int btn_y = height - margin - btn_h;

            if (state->label) {
                MoveWindow(state->label, margin, 12, width - margin * 2, 24, TRUE);
            }
            if (state->close_btn) {
                MoveWindow(state->close_btn, width - margin - 104, btn_y, 104, btn_h, TRUE);
            }
            if (state->refresh_btn) {
                MoveWindow(state->refresh_btn, width - margin - 104 - 12 - 90, btn_y, 90, btn_h, TRUE);
            }
            if (state->list_view) {
                int lv_h = btn_y - 12 - 40;
                MoveWindow(state->list_view, margin, 40, width - margin * 2, std::max(50, lv_h), TRUE);
                AdjustColumnWidths(state->list_view, state->multi_process);
            }
        }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto mmi = reinterpret_cast<MINMAXINFO*>(lparam);
        mmi->ptMinTrackSize.x = 640;
        mmi->ptMinTrackSize.y = 400;
        return 0;
    }
    case WM_NOTIFY: {
        auto nmhdr = reinterpret_cast<LPNMHDR>(lparam);
        if (nmhdr && nmhdr->idFrom == kListViewId && state) {
            if (nmhdr->code == NM_CUSTOMDRAW) {
                auto lvcd = reinterpret_cast<LPNMLVCUSTOMDRAW>(lparam);
                switch (lvcd->nmcd.dwDrawStage) {
                case CDDS_PREPAINT:
                    return CDRF_NOTIFYITEMDRAW;
                case CDDS_ITEMPREPAINT:
                    return CDRF_NOTIFYSUBITEMDRAW;
                case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
                    int row = static_cast<int>(lvcd->nmcd.dwItemSpec);
                    int col = lvcd->iSubItem;
                    if (state->selected_cells.contains({ row, col })) {
                        lvcd->clrTextBk = RGB(0, 120, 215);
                        lvcd->clrText = RGB(255, 255, 255);
                    } else {
                        lvcd->clrTextBk = CLR_DEFAULT;
                        lvcd->clrText = CLR_DEFAULT;
                    }
                    return CDRF_NEWFONT;
                }
                }
            } else if (nmhdr->code == NM_RCLICK) {
                POINT pt{};
                GetCursorPos(&pt);

                HMENU menu = CreatePopupMenu();
                if (menu) {
                    bool has_sel = !state->selected_cells.empty();
                    UINT enable_flag = has_sel ? MF_ENABLED : (MF_DISABLED | MF_GRAYED);

                    InsertMenuW(menu, 0, MF_BYPOSITION | MF_STRING | enable_flag, kCmdCopySelected, L"复制");
                    InsertMenuW(menu, 1, MF_BYPOSITION | MF_STRING, kCmdSelectAll, L"全选");

                    UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY;
                    UINT cmd = TrackPopupMenu(menu, flags, pt.x, pt.y, 0, window, nullptr);
                    DestroyMenu(menu);

                    if (cmd == kCmdCopySelected) {
                        CopySelectedCells(window, state->list_view, state);
                    } else if (cmd == kCmdSelectAll) {
                        int total_items = ListView_GetItemCount(state->list_view);
                        int num_cols = state->multi_process ? 5 : 4;
                        state->selected_cells.clear();
                        for (int r = 0; r < total_items; ++r) {
                            for (int c = 0; c < num_cols; ++c) {
                                state->selected_cells.insert({ r, c });
                            }
                        }
                        InvalidateRect(state->list_view, nullptr, FALSE);
                    }
                }
                return TRUE;
            }
        }
        break;
    }
    case WM_TIMER:
        if (state && state->list_view) {
            PopulateListView(state);
        }
        return 0;
    case WM_COMMAND:
        if (LOWORD(wparam) == kRefreshButtonId && state) {
            PopulateListView(state);
        } else if (LOWORD(wparam) == kCloseButtonId || LOWORD(wparam) == IDCANCEL) {
            DestroyWindow(window);
        }
        return 0;
    case WM_DESTROY:
        if (g_old_listview_proc && state && state->list_view) {
            SetWindowLongPtrW(state->list_view, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(g_old_listview_proc));
        }
        KillTimer(window, 100);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

ATOM EnsureConnClass() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = ConnProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kConnWindowClass;
    return RegisterClassExW(&wc);
}

void DoShowDialog(HWND parent, const std::vector<std::uint32_t>& pids, const std::wstring& process_name) {
    EnsureConnClass();

    ConnState state;
    state.pids = pids;
    state.process_name = process_name;

    std::wstring title = L"网络连接明细 - " + process_name;
    if (pids.size() == 1) {
        title += L" (PID: " + std::to_wstring(pids[0]) + L")";
    } else if (!pids.empty()) {
        title += L" (共 " + std::to_wstring(pids.size()) + L" 个进程)";
    }

    RECT rect{0, 0, kDefaultWidth, kDefaultHeight};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);

    int screen_w = GetSystemMetrics(SM_CXSCREEN);
    int screen_h = GetSystemMetrics(SM_CYSCREEN);
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;
    int x = (screen_w - width) / 2;
    int y = (screen_h - height) / 2;

    HWND window = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kConnWindowClass,
        title.c_str(),
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        x, y, width, height,
        parent, nullptr, GetModuleHandleW(nullptr), &state);

    if (window) {
        EnableWindow(parent, FALSE);
        MSG msg{};
        while (GetMessageW(&msg, nullptr, 0, 0)) {
            if (msg.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000) != 0) {
                if (msg.wParam == 'C' || msg.wParam == 'c') {
                    if (state.list_view) {
                        CopySelectedCells(window, state.list_view, &state);
                    }
                    continue;
                } else if (msg.wParam == 'A' || msg.wParam == 'a') {
                    if (state.list_view) {
                        int total_items = ListView_GetItemCount(state.list_view);
                        int num_cols = state.multi_process ? 5 : 4;
                        state.selected_cells.clear();
                        for (int r = 0; r < total_items; ++r) {
                            for (int c = 0; c < num_cols; ++c) {
                                state.selected_cells.insert({ r, c });
                            }
                        }
                        InvalidateRect(state.list_view, nullptr, FALSE);
                    }
                    continue;
                }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        EnableWindow(parent, TRUE);
        SetForegroundWindow(parent);
    }
}

} // namespace

void ShowConnectionDetailsDialog(HWND parent, std::uint32_t pid, const std::wstring& process_name) {
    DoShowDialog(parent, std::vector<std::uint32_t>{pid}, process_name);
}

void ShowConnectionDetailsDialog(HWND parent, const std::vector<std::uint32_t>& pids, const std::wstring& process_name) {
    DoShowDialog(parent, pids, process_name);
}
