#pragma once

#include "PluginSettings.h"

#include <windows.h>

#include <string>

bool ShowSettingsDialog(
    HWND parent,
    ProcessGroupingMode& grouping_mode,
    unsigned int& retention_days,
    int& font_size,
    std::wstring& log_directory);
