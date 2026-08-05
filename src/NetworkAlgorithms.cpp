#include "NetworkAlgorithms.h"

#include <algorithm>
#include <cmath>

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
