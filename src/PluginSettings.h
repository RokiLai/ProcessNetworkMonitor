#pragma once

enum class ProcessGroupingMode {
    Automatic = 0,
    ProcessTree = 1,
    SameName = 2,
    None = 3,
};

ProcessGroupingMode LoadProcessGroupingMode();
bool SaveProcessGroupingMode(ProcessGroupingMode mode);
