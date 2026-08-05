#pragma once

enum class ProcessGroupingMode {
    Automatic = 0,
    ProcessTree = 1,
    SameName = 2,
    None = 3,
};

ProcessGroupingMode LoadProcessGroupingMode();
bool SaveProcessGroupingMode(ProcessGroupingMode mode);

constexpr int kDefaultFlyoutFontSize = 19;
constexpr int kMinimumFlyoutFontSize = 14;
constexpr int kMaximumFlyoutFontSize = 32;

int LoadFlyoutFontSize();
bool SaveFlyoutFontSize(int font_size);

