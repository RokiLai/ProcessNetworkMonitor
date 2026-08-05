#pragma once

#include "PluginSettings.h"

#include <windows.h>

bool ShowSettingsDialog(
    HWND parent,
    ProcessGroupingMode& grouping_mode,
    unsigned int& retention_days);
