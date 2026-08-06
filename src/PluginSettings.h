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

constexpr int kDefaultFlyoutCornerRadius = 3;
constexpr int kMinimumFlyoutCornerRadius = 0;
constexpr int kMaximumFlyoutCornerRadius = 20;

int LoadFlyoutFontSize();
bool SaveFlyoutFontSize(int font_size);

int LoadFlyoutCornerRadius();
bool SaveFlyoutCornerRadius(int radius);

