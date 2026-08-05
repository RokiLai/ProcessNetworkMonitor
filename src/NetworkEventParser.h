#pragma once

#include <windows.h>
#include <evntcons.h>

#include <cstdint>
#include <optional>

enum class NetworkDirection {
    Upload,
    Download,
};

struct DecodedNetworkEvent {
    std::uint32_t pid{};
    std::uint32_t size{};
    NetworkDirection direction{};
};

[[nodiscard]] std::optional<DecodedNetworkEvent> DecodeNetworkEvent(const EVENT_RECORD& event);

[[nodiscard]] const GUID& KernelNetworkProviderGuid();
[[nodiscard]] const GUID& TcpIpProviderGuid();
[[nodiscard]] const GUID& UdpIpProviderGuid();
