#include "NetworkAlgorithms.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>


double BytesPerSecond(std::uint64_t bytes, double elapsed_seconds) {
    if (elapsed_seconds <= 0.0) {
        return 0.0;
    }
    return static_cast<double>(bytes) / elapsed_seconds;
}

double EwmaAlpha(double elapsed_seconds) {
    if (elapsed_seconds <= 0.0) {
        return 0.0;
    }
    // 1 秒采样时保留原来的 alpha=0.40，并让其他刷新周期具有相同时间常数。
    return 1.0 - std::pow(0.60, elapsed_seconds);
}

void ApplyStableRanking(
    ProcessNetworkSnapshot& snapshot,
    const std::unordered_map<std::uint32_t, std::size_t>& previous_ranks,
    double overtake_ratio) {
    const auto by_rate = [](const ProcessNetworkRate& left, const ProcessNetworkRate& right) {
        if (left.Total() != right.Total()) {
            return left.Total() > right.Total();
        }
        return left.pid < right.pid;
    };

    if (previous_ranks.empty()) {
        std::ranges::sort(snapshot, by_rate);
        return;
    }

    // 先恢复上一帧的稳定顺序。新进程放在末尾，再按超过阈值的规则逐级上移。
    std::ranges::sort(snapshot, [&](const ProcessNetworkRate& left, const ProcessNetworkRate& right) {
        const auto left_rank = previous_ranks.find(left.pid);
        const auto right_rank = previous_ranks.find(right.pid);
        if (left_rank != previous_ranks.end() && right_rank != previous_ranks.end()) {
            return left_rank->second < right_rank->second;
        }
        if (left_rank != previous_ranks.end()) {
            return true;
        }
        if (right_rank != previous_ranks.end()) {
            return false;
        }
        return by_rate(left, right);
    });

    for (std::size_t index = 1; index < snapshot.size(); ++index) {
        std::size_t current = index;
        while (current > 0) {
            const double previous_total = static_cast<double>(snapshot[current - 1].Total());
            const double current_total = static_cast<double>(snapshot[current].Total());
            if (current_total <= previous_total * overtake_ratio) {
                break;
            }
            std::swap(snapshot[current - 1], snapshot[current]);
            --current;
        }
    }
}

namespace {
std::wstring ToLower(std::wstring_view str) {
    std::wstring result(str);
    for (auto& ch : result) {
        ch = static_cast<wchar_t>(std::towlower(ch));
    }
    return result;
}

void SortTreeNodes(ProcessTreeSnapshot& nodes) {
    for (auto& node : nodes) {
        if (!node.children.empty()) {
            SortTreeNodes(node.children);
        }
    }
    std::ranges::sort(nodes, [](const ProcessTreeNode& a, const ProcessTreeNode& b) {
        if (a.Total() != b.Total()) {
            return a.Total() > b.Total();
        }
        return a.name < b.name;
    });
}
} // namespace

ProcessTreeSnapshot BuildProcessTree(const ProcessNetworkSnapshot& snapshot, ProcessGroupingMode mode) {
    if (snapshot.empty()) {
        return {};
    }

    std::vector<ProcessTreeNode> raw_nodes;
    raw_nodes.reserve(snapshot.size());
    std::unordered_map<std::uint32_t, std::size_t> pid_to_index;

    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        const auto& item = snapshot[i];
        ProcessTreeNode node;
        node.pid = item.pid;
        node.ppid = item.ppid;
        node.name = item.name;
        node.process_creation_time = item.process_creation_time;
        node.upload_bytes_per_second = item.upload_bytes_per_second;
        node.download_bytes_per_second = item.download_bytes_per_second;
        node.is_group_header = false;
        node.group_key = L"pid:" + std::to_wstring(node.pid) + L":" + std::to_wstring(node.process_creation_time);

        raw_nodes.push_back(std::move(node));
        pid_to_index[item.pid] = i;
    }

    if (mode == ProcessGroupingMode::None) {
        SortTreeNodes(raw_nodes);
        return raw_nodes;
    }

    if (mode == ProcessGroupingMode::SameName) {
        std::map<std::wstring, std::vector<ProcessTreeNode>> name_groups;
        for (auto& node : raw_nodes) {
            name_groups[ToLower(node.name)].push_back(std::move(node));
        }
        ProcessTreeSnapshot result;
        for (auto& [lower_name, group_nodes] : name_groups) {
            if (group_nodes.size() == 1) {
                result.push_back(std::move(group_nodes[0]));
            } else {
                ProcessTreeNode group_header;
                group_header.is_group_header = true;
                group_header.pid = group_nodes[0].pid;
                group_header.name = group_nodes[0].name;
                group_header.group_key = L"group:" + lower_name;
                group_header.children = std::move(group_nodes);
                result.push_back(std::move(group_header));
            }
        }
        SortTreeNodes(result);
        return result;
    }

    std::vector<bool> has_parent(raw_nodes.size(), false);
    for (std::size_t i = 0; i < raw_nodes.size(); ++i) {
        std::uint32_t ppid = raw_nodes[i].ppid;
        if (ppid != 0 && ppid != raw_nodes[i].pid) {
            auto it = pid_to_index.find(ppid);
            if (it != pid_to_index.end()) {
                std::size_t parent_idx = it->second;
                if (raw_nodes[parent_idx].process_creation_time <= raw_nodes[i].process_creation_time ||
                    raw_nodes[parent_idx].process_creation_time == 0) {
                    has_parent[i] = true;
                }
            }
        }
    }

    std::unordered_map<std::size_t, std::vector<ProcessTreeNode>> children_map;
    for (std::size_t i = 0; i < raw_nodes.size(); ++i) {
        if (has_parent[i]) {
            std::size_t parent_idx = pid_to_index[raw_nodes[i].ppid];
            children_map[parent_idx].push_back(raw_nodes[i]);
        }
    }

    std::vector<ProcessTreeNode> unparented_nodes;
    for (std::size_t i = 0; i < raw_nodes.size(); ++i) {
        ProcessTreeNode node = raw_nodes[i];
        if (auto it = children_map.find(i); it != children_map.end()) {
            node.children = std::move(it->second);
        }
        if (!has_parent[i]) {
            unparented_nodes.push_back(std::move(node));
        }
    }

    if (mode == ProcessGroupingMode::ProcessTree) {
        SortTreeNodes(unparented_nodes);
        return unparented_nodes;
    }

    std::map<std::wstring, std::vector<ProcessTreeNode>> name_groups;
    for (auto& node : unparented_nodes) {
        name_groups[ToLower(node.name)].push_back(std::move(node));
    }

    ProcessTreeSnapshot result;
    for (auto& [lower_name, group_nodes] : name_groups) {
        if (group_nodes.size() == 1 && group_nodes[0].children.empty()) {
            result.push_back(std::move(group_nodes[0]));
        } else if (group_nodes.size() == 1 && !group_nodes[0].children.empty()) {
            result.push_back(std::move(group_nodes[0]));
        } else {
            ProcessTreeNode group_header;
            group_header.is_group_header = true;
            group_header.pid = group_nodes[0].pid;
            group_header.name = group_nodes[0].name;
            group_header.group_key = L"group:" + lower_name;
            group_header.children = std::move(group_nodes);
            result.push_back(std::move(group_header));
        }
    }

    SortTreeNodes(result);
    return result;
}
