#include "NetworkAlgorithms.h"
#include "NetworkEventParser.h"
#include "NetworkConnections.h"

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

ProcessNetworkRate Rate(std::uint32_t pid, std::uint64_t total, std::uint32_t ppid = 0, const std::wstring& name = L"test") {
    return ProcessNetworkRate{pid, ppid, name, 0, 0, total};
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

void TestProcessTreeBuilding() {
    // 1. 测试 Parent-Child 父子进程挂载
    ProcessNetworkSnapshot parent_child_snap{
        Rate(100, 500, 0, L"chrome.exe"),
        Rate(200, 300, 100, L"chrome.exe"),
        Rate(300, 200, 100, L"chrome.exe")
    };
    auto tree1 = BuildProcessTree(parent_child_snap);
    Expect(tree1.size() == 1, "parent-child tree should have 1 root parent node");
    Expect(tree1[0].pid == 100 && tree1[0].children.size() == 2, "root process 100 should have 2 children");
    Expect(tree1[0].Total() == 1000, "root process total rate should sum up children");

    // 2. 测试同名分组 (Same Name Grouping)
    ProcessNetworkSnapshot same_name_snap{
        Rate(10, 400, 0, L"cmd.exe"),
        Rate(20, 100, 0, L"cmd.exe")
    };
    auto tree2 = BuildProcessTree(same_name_snap);
    Expect(tree2.size() == 1, "same name processes without parent relationship should group together");
    Expect(tree2[0].is_group_header && tree2[0].children.size() == 2, "group header should contain 2 items");
    Expect(tree2[0].Total() == 500, "group total should equal sum of items");

    auto ungrouped = BuildProcessTree(same_name_snap, ProcessGroupingMode::None);
    Expect(ungrouped.size() == 2, "ungrouped mode should keep each PID separate");

    auto same_name_only = BuildProcessTree(parent_child_snap, ProcessGroupingMode::SameName);
    Expect(same_name_only.size() == 1 && same_name_only[0].is_group_header &&
        same_name_only[0].children.size() == 3,
        "same-name mode should ignore parent relationships and group by executable name");

    auto tree_only = BuildProcessTree(same_name_snap, ProcessGroupingMode::ProcessTree);
    Expect(tree_only.size() == 2, "tree-only mode should not combine unrelated same-name processes");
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

void TestConnectionsQuery() {
    std::uint32_t self_pid = GetCurrentProcessId();
    auto connections = GetProcessConnections(self_pid);
    Expect(true, "GetProcessConnections should complete without crash");
}
}

int main() {
    TestRateMath();
    TestStableRanking();
    TestProcessTreeBuilding();
    TestEventParser();
    TestConnectionsQuery();
    if (failures == 0) {
        std::cout << "All network core tests passed.\n";
    }
    return failures == 0 ? 0 : 1;
}
