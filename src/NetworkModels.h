#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ProcessNetworkRate {
    std::uint32_t pid{};
    std::wstring name;
    std::uint64_t process_creation_time{};
    std::uint64_t upload_bytes_per_second{};
    std::uint64_t download_bytes_per_second{};

    [[nodiscard]] std::uint64_t Total() const {
        return upload_bytes_per_second + download_bytes_per_second;
    }
};

using ProcessNetworkSnapshot = std::vector<ProcessNetworkRate>;
