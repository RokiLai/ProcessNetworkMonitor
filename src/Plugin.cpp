#include "Plugin.h"

#include <array>

ProcessNetworkPlugin::ProcessNetworkPlugin() : item_(*this) {}

ProcessNetworkPlugin& ProcessNetworkPlugin::Instance() {
    static ProcessNetworkPlugin instance;
    return instance;
}

IPluginItem* ProcessNetworkPlugin::GetItem(int index) {
    return index == 0 ? &item_ : nullptr;
}

void ProcessNetworkPlugin::OnInitialize(ITrafficMonitor* app) {
    app_ = app;
    collector_.Start();
}

void ProcessNetworkPlugin::DataRequired() {
    RefreshTotalSpeed();
    flyout_.UpdateSnapshot(collector_.TakeSnapshot(), collector_.IsRunning(), collector_.LastError());
}

void ProcessNetworkPlugin::RefreshTotalSpeed() {
    if (!app_) {
        return;
    }
    const wchar_t* up = app_->GetMonitorValueString(ITrafficMonitor::MI_UP);
    const wchar_t* down = app_->GetMonitorValueString(ITrafficMonitor::MI_DOWN);
    std::wstring next = L"↑ ";
    next += up ? up : L"0 B/s";
    next += L"  ↓ ";
    next += down ? down : L"0 B/s";
    std::scoped_lock lock(value_mutex_);
    value_text_ = std::move(next);
}

const wchar_t* ProcessNetworkPlugin::ValueText() const {
    thread_local std::wstring snapshot;
    std::scoped_lock lock(value_mutex_);
    snapshot = value_text_;
    return snapshot.c_str();
}

void ProcessNetworkPlugin::ToggleFlyout(HWND owner, POINT anchor) {
    COLORREF accent = app_ ? app_->GetThemeColor() : RGB(0, 120, 212);
    flyout_.Toggle(owner, anchor, dark_mode_, accent);
}

const wchar_t* ProcessNetworkPlugin::GetInfo(PluginInfoIndex index) {
    static constexpr std::array<const wchar_t*, TMI_MAX> info{
        L"Process Network Monitor",
        L"在任务栏显示总网速，点击查看各应用实时网络占用。",
        L"TrafficMonitor Community",
        L"Copyright (C) 2026",
        L"0.2.0",
        L"https://github.com/zhongyang219/TrafficMonitor"
    };
    return index >= 0 && index < TMI_MAX ? info[static_cast<size_t>(index)] : L"";
}

const wchar_t* NetworkSpeedItem::GetItemName() const { return L"应用网速"; }
const wchar_t* NetworkSpeedItem::GetItemId() const { return L"ProcessNetworkMonitorSpeed"; }
const wchar_t* NetworkSpeedItem::GetItemLableText() const { return L""; }
const wchar_t* NetworkSpeedItem::GetItemValueText() const { return plugin_.ValueText(); }
const wchar_t* NetworkSpeedItem::GetItemValueSampleText() const { return L"↓ 99.9 MB/s"; }

bool NetworkSpeedItem::IsCustomDraw() const { return true; }

int NetworkSpeedItem::GetItemWidth() const { return 92; }

int NetworkSpeedItem::GetItemWidthEx(void* hDC) const {
    HDC dc = static_cast<HDC>(hDC);
    constexpr wchar_t sample[] = L"↓ 99.9 MB/s";
    SIZE size{};
    GetTextExtentPoint32W(dc, sample, static_cast<int>(std::size(sample) - 1), &size);
    return size.cx + 10;
}

void NetworkSpeedItem::DrawItem(void* hDC, int x, int y, int w, int h, bool dark_mode) {
    plugin_.SetDarkMode(dark_mode);
    HDC dc = static_cast<HDC>(hDC);
    std::wstring text = plugin_.ValueText();
    const std::size_t separator = text.find(L"  ↓ ");
    std::wstring upload = separator == std::wstring::npos ? text : text.substr(0, separator);
    std::wstring download = separator == std::wstring::npos ? L"↓ 0 B/s" : text.substr(separator + 2);

    const int middle = y + h / 2;
    RECT upload_rect{x, y, x + w, middle};
    RECT download_rect{x, middle, x + w, y + h};
    const int old_mode = SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, upload.c_str(), -1, &upload_rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    DrawTextW(dc, download.c_str(), -1, &download_rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SetBkMode(dc, old_mode);
}

int NetworkSpeedItem::OnMouseEvent(MouseEventType type, int x, int y, void* window, int) {
    if (type != MT_LCLICKED) {
        return 0;
    }
    POINT anchor{x, y};
    ClientToScreen(static_cast<HWND>(window), &anchor);
    plugin_.ToggleFlyout(static_cast<HWND>(window), anchor);
    return 1;
}

extern "C" __declspec(dllexport) ITMPlugin* TMPluginGetInstance() {
    return &ProcessNetworkPlugin::Instance();
}
