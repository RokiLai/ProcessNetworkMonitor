#pragma once

#include "NetworkModels.h"
#include "PluginSettings.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>

[[nodiscard]] double BytesPerSecond(std::uint64_t bytes, double elapsed_seconds);
[[nodiscard]] double EwmaAlpha(double elapsed_seconds);

void ApplyStableRanking(
    ProcessNetworkSnapshot& snapshot,
    const std::unordered_map<std::uint32_t, std::size_t>& previous_ranks,
    double overtake_ratio = 1.15);

[[nodiscard]] ProcessTreeSnapshot BuildProcessTree(
    const ProcessNetworkSnapshot& snapshot,
    ProcessGroupingMode mode = ProcessGroupingMode::Automatic);
