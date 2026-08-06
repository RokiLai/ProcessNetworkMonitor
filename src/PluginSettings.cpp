#include "PluginSettings.h"

#include <windows.h>

#include <array>
#include <string>

namespace {
std::wstring SettingsPath() {
    std::array<wchar_t, 32768> local_app_data{};
    const DWORD length = GetEnvironmentVariableW(
        L"LOCALAPPDATA", local_app_data.data(), static_cast<DWORD>(local_app_data.size()));
    if (length == 0 || length >= local_app_data.size()) {
        return {};
    }
    std::wstring directory(local_app_data.data(), length);
    directory += L"\\ProcessNetworkMonitor";
    CreateDirectoryW(directory.c_str(), nullptr);
    return directory + L"\\settings.ini";
}

bool IsValidMode(int value) {
    return value >= static_cast<int>(ProcessGroupingMode::Automatic) &&
        value <= static_cast<int>(ProcessGroupingMode::None);
}

bool IsValidFontSize(int value) {
    return value >= kMinimumFlyoutFontSize && value <= kMaximumFlyoutFontSize;
}

bool IsValidCornerRadius(int value) {
    return value >= kMinimumFlyoutCornerRadius && value <= kMaximumFlyoutCornerRadius;
}

} // namespace

ProcessGroupingMode LoadProcessGroupingMode() {
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return ProcessGroupingMode::Automatic;
    }
    const int value = GetPrivateProfileIntW(L"Display", L"GroupingMode",
        static_cast<int>(ProcessGroupingMode::Automatic), path.c_str());
    return IsValidMode(value) ? static_cast<ProcessGroupingMode>(value) : ProcessGroupingMode::Automatic;
}

bool SaveProcessGroupingMode(ProcessGroupingMode mode) {
    const int value = static_cast<int>(mode);
    if (!IsValidMode(value)) {
        return false;
    }
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return false;
    }
    const std::wstring text = std::to_wstring(value);
    return WritePrivateProfileStringW(L"Display", L"GroupingMode", text.c_str(), path.c_str()) != FALSE;
}

int LoadFlyoutFontSize() {
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return kDefaultFlyoutFontSize;
    }
    const int value = GetPrivateProfileIntW(
        L"Display", L"FontSize", kDefaultFlyoutFontSize, path.c_str());
    return IsValidFontSize(value) ? value : kDefaultFlyoutFontSize;
}

bool SaveFlyoutFontSize(int font_size) {
    if (!IsValidFontSize(font_size)) {
        return false;
    }
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return false;
    }
    const std::wstring text = std::to_wstring(font_size);
    return WritePrivateProfileStringW(L"Display", L"FontSize", text.c_str(), path.c_str()) != FALSE;
}

int LoadFlyoutCornerRadius() {
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return kDefaultFlyoutCornerRadius;
    }
    const int value = GetPrivateProfileIntW(
        L"Display", L"CornerRadius", kDefaultFlyoutCornerRadius, path.c_str());
    return IsValidCornerRadius(value) ? value : kDefaultFlyoutCornerRadius;
}

bool SaveFlyoutCornerRadius(int radius) {
    if (!IsValidCornerRadius(radius)) {
        return false;
    }
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return false;
    }
    const std::wstring text = std::to_wstring(radius);
    return WritePrivateProfileStringW(L"Display", L"CornerRadius", text.c_str(), path.c_str()) != FALSE;
}


