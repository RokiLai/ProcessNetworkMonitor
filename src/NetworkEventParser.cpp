#include "NetworkEventParser.h"

#include <cstring>

namespace {
constexpr GUID kKernelNetworkGuid{
    0x7dd42a49, 0x5329, 0x4832, {0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88}};
constexpr GUID kTcpIpGuid{
    0x9a280ac0, 0xc8e0, 0x11d1, {0x84, 0xe2, 0x00, 0xc0, 0x4f, 0xb9, 0x98, 0xa2}};
constexpr GUID kUdpIpGuid{
    0xbf3a50c5, 0xa9c9, 0x4988, {0xa0, 0x05, 0x2d, 0xf0, 0xb7, 0xc8, 0x0f, 0x80}};

struct PidAndSize {
    std::uint32_t pid;
    std::uint32_t size;
};
}

const GUID& KernelNetworkProviderGuid() { return kKernelNetworkGuid; }
const GUID& TcpIpProviderGuid() { return kTcpIpGuid; }
const GUID& UdpIpProviderGuid() { return kUdpIpGuid; }

std::optional<DecodedNetworkEvent> DecodeNetworkEvent(const EVENT_RECORD& event) {
    const bool modern_provider = IsEqualGUID(event.EventHeader.ProviderId, kKernelNetworkGuid);
    const bool classic_provider = IsEqualGUID(event.EventHeader.ProviderId, kTcpIpGuid) ||
        IsEqualGUID(event.EventHeader.ProviderId, kUdpIpGuid);
    if (!modern_provider && !classic_provider) {
        return std::nullopt;
    }

    const USHORT event_type = classic_provider
        ? event.EventHeader.EventDescriptor.Opcode
        : event.EventHeader.EventDescriptor.Id;
    const bool upload = event_type == 10 || event_type == 26 || event_type == 42 || event_type == 58;
    const bool download = event_type == 11 || event_type == 27 || event_type == 43 || event_type == 59;
    if ((!upload && !download) || !event.UserData || event.UserDataLength < sizeof(PidAndSize)) {
        return std::nullopt;
    }

    PidAndSize data{};
    std::memcpy(&data, event.UserData, sizeof(data));
    if (data.pid == 0 || data.size == 0 || data.size > 64U * 1024U * 1024U) {
        return std::nullopt;
    }
    return DecodedNetworkEvent{
        data.pid, data.size, upload ? NetworkDirection::Upload : NetworkDirection::Download};
}
