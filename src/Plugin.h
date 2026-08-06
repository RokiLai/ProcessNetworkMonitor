#pragma once

#include "PluginInterface.h"
#include "FlyoutWindow.h"
#include "NetworkCollector.h"
#include "PluginSettings.h"

#include <mutex>
#include <string>

class ProcessNetworkPlugin;

class NetworkSpeedItem final : public IPluginItem {
public:
    explicit NetworkSpeedItem(ProcessNetworkPlugin& plugin) : plugin_(plugin) {}

    const wchar_t* GetItemName() const override;
    const wchar_t* GetItemId() const override;
    const wchar_t* GetItemLableText() const override;
    const wchar_t* GetItemValueText() const override;
    const wchar_t* GetItemValueSampleText() const override;
    bool IsCustomDraw() const override;
    int GetItemWidth() const override;
    int GetItemWidthEx(void* hDC) const override;
    void DrawItem(void* hDC, int x, int y, int w, int h, bool dark_mode) override;
    int OnMouseEvent(MouseEventType type, int x, int y, void* window, int flag) override;

private:
    ProcessNetworkPlugin& plugin_;
};

class ProcessNetworkPlugin final : public ITMPlugin {
public:
    static ProcessNetworkPlugin& Instance();

    IPluginItem* GetItem(int index) override;
    void DataRequired() override;
    const wchar_t* GetInfo(PluginInfoIndex index) override;
    void OnInitialize(ITrafficMonitor* app) override;
    OptionReturn ShowOptionsDialog(void* hParent) override;

    const wchar_t* ValueText() const;
    void ToggleFlyout(HWND owner, POINT anchor);
    void SetDarkMode(bool dark_mode) { dark_mode_ = dark_mode; }

private:
    ProcessNetworkPlugin();
    void RefreshTotalSpeed();

    ITrafficMonitor* app_{};
    NetworkSpeedItem item_;
    FlyoutWindow flyout_;
    NetworkCollector collector_;
    mutable std::mutex value_mutex_;
    std::wstring value_text_{L"↑ 0 B/s  ↓ 0 B/s"};
    bool dark_mode_{false};
    ProcessGroupingMode grouping_mode_{ProcessGroupingMode::Automatic};
    int font_size_{kDefaultFlyoutFontSize};
    int corner_radius_{kDefaultFlyoutCornerRadius};
};
