#pragma once

#include "NetworkConnections.h"
#include "NetworkModels.h"
#include "PluginSettings.h"

#include <windows.h>
#include <objbase.h>
#include <gdiplus.h>
#include <mutex>
#include <unordered_set>
#include <vector>

class FlyoutWindow final {
public:
    FlyoutWindow();
    ~FlyoutWindow();

    void Toggle(HWND owner, POINT anchor, bool dark_mode = false, COLORREF accent_color = RGB(0, 120, 212));
    void Hide();
    void UpdateSnapshot(ProcessNetworkSnapshot snapshot, bool collector_running, unsigned long error);
    void SetDarkMode(bool dark_mode) { dark_mode_ = dark_mode; }
    void SetGroupingMode(ProcessGroupingMode mode) { grouping_mode_ = mode; }
    void SetFontSize(int font_size);
    void SetCornerRadius(int radius);

private:
    struct RenderRowItem {
        bool is_group_header{false};
        bool is_connection_item{false};
        bool has_children{false};
        bool is_expanded{false};
        int level{0}; // 0: 顶级/组节点, 1: 二级子进程节点/无组标题时的连接, 2: 三级连接节点
        std::wstring group_key;

        std::uint32_t pid{0};
        std::uint32_t ppid{0};
        std::wstring name;
        std::uint64_t creation_time{0};
        std::uint64_t upload_speed{0};
        std::uint64_t download_speed{0};
        std::size_t child_count{0};

        ProcessTreeNode node_data;
        SocketConnection connection_data;

        [[nodiscard]] std::uint64_t Total() const {
            return upload_speed + download_speed;
        }
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    static ATOM EnsureWindowClass();
    void Create(HWND owner);
    void Paint(HWND window);
    void ApplyWindowTheme(HWND window, bool dark_mode);
    void ShowProcessContextMenu(HWND window, int x, int y);
    bool DetectSystemDarkMode() const;
    void OnMouseWheel(short delta);
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnLButtonUp();
    void ClampScrollOffset();
    [[nodiscard]] int HeaderHeight() const;
    [[nodiscard]] int ColumnHeaderHeight() const;
    [[nodiscard]] int RowHeight() const;
    [[nodiscard]] int PreferredWidth() const;
    void FlattenNode(const ProcessTreeNode& node, int level, std::vector<RenderRowItem>& rows) const;
    std::vector<RenderRowItem> FlattenTree(const ProcessTreeSnapshot& tree);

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
    ProcessGroupingMode grouping_mode_{ProcessGroupingMode::Automatic};
    int font_size_{kDefaultFlyoutFontSize};
    int corner_radius_{kDefaultFlyoutCornerRadius};

    std::unordered_set<std::wstring> expanded_keys_;
};
