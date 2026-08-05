#include "NetworkAlgorithms.h"
#include "NetworkEventParser.h"

#include <array>
#include <cmath>
#include <iostream>
#include <unordered_map>

namespace {
int failures{};

void Expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAILED: " << message << '\n';
        ++failures;
    }
}

ProcessNetworkRate Rate(std::uint32_t pid, std::uint64_t total) {
    return ProcessNetworkRate{pid, L"test", 0, 0, total};
}

void TestRateMath() {
    Expect(std::abs(BytesPerSecond(1000, 0.5) - 2000.0) < 0.001,
        "bytes must be normalized by elapsed time");
    Expect(std::abs(EwmaAlpha(1.0) - 0.40) < 0.000001,
        "one-second EWMA alpha must remain 0.40");
    Expect(EwmaAlpha(0.5) < 0.40, "short intervals must use a smaller alpha");
}

void TestStableRanking() {
    ProcessNetworkSnapshot initial{Rate(1, 100), Rate(2, 300), Rate(3, 200)};
    ApplyStableRanking(initial, {});
    Expect(initial[0].pid == 2 && initial[1].pid == 3 && initial[2].pid == 1,
        "initial ranking must use total rate");

    std::unordered_map<std::uint32_t, std::size_t> previous{{1, 0}, {2, 1}, {3, 2}};
    ProcessNetworkSnapshot stable{Rate(1, 100), Rate(2, 110), Rate(3, 120)};
    ApplyStableRanking(stable, previous);
    Expect(stable[0].pid == 1 && stable[1].pid == 2 && stable[2].pid == 3,
        "small changes must preserve the previous order without an invalid comparator");

    ProcessNetworkSnapshot overtaken{Rate(1, 100), Rate(2, 110), Rate(3, 130)};
    ApplyStableRanking(overtaken, previous);
    Expect(overtaken[0].pid == 3, "a process over the threshold must move upward");
}

void TestEventParser() {
    struct Payload {
        std::uint32_t pid;
        std::uint32_t size;
    } payload{42, 4096};

    EVENT_RECORD modern{};
    modern.EventHeader.ProviderId = KernelNetworkProviderGuid();
    modern.EventHeader.EventDescriptor.Id = 10;
    modern.UserData = &payload;
    modern.UserDataLength = sizeof(payload);
    const auto upload = DecodeNetworkEvent(modern);
    Expect(upload && upload->pid == 42 && upload->size == 4096 &&
        upload->direction == NetworkDirection::Upload,
        "modern upload event must decode");

    EVENT_RECORD classic{};
    classic.EventHeader.ProviderId = TcpIpProviderGuid();
    classic.EventHeader.EventDescriptor.Opcode = 11;
    classic.UserData = &payload;
    classic.UserDataLength = sizeof(payload);
    const auto download = DecodeNetworkEvent(classic);
    Expect(download && download->direction == NetworkDirection::Download,
        "classic download event must decode");

    modern.UserDataLength = sizeof(payload) - 1;
    Expect(!DecodeNetworkEvent(modern), "truncated events must be rejected");
    modern.UserDataLength = sizeof(payload);
    modern.EventHeader.EventDescriptor.Id = 99;
    Expect(!DecodeNetworkEvent(modern), "unknown event IDs must be rejected");
    payload.size = 64U * 1024U * 1024U + 1U;
    modern.EventHeader.EventDescriptor.Id = 10;
    Expect(!DecodeNetworkEvent(modern), "implausible event sizes must be rejected");
}
}

int main() {
    TestRateMath();
    TestStableRanking();
    TestEventParser();
    if (failures == 0) {
        std::cout << "All network core tests passed.\n";
    }
    return failures == 0 ? 0 : 1;
}
