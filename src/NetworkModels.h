#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ProcessNetworkRate {
    std::uint32_t pid{};
    std::uint32_t ppid{};
    std::wstring name;
    std::uint64_t process_creation_time{};
    std::uint64_t upload_bytes_per_second{};
    std::uint64_t download_bytes_per_second{};

    [[nodiscard]] std::uint64_t Total() const {
        return upload_bytes_per_second + download_bytes_per_second;
    }
};

using ProcessNetworkSnapshot = std::vector<ProcessNetworkRate>;

struct ProcessTreeNode {
    std::uint32_t pid{};
    std::uint32_t ppid{};
    std::wstring name;
    std::uint64_t process_creation_time{};
    std::uint64_t upload_bytes_per_second{};
    std::uint64_t download_bytes_per_second{};

    bool is_group_header{false};
    std::wstring group_key;
    std::vector<ProcessTreeNode> children;

    [[nodiscard]] std::uint64_t TotalUpload() const {
        std::uint64_t sum = upload_bytes_per_second;
        for (const auto& child : children) {
            sum += child.TotalUpload();
        }
        return sum;
    }

    [[nodiscard]] std::uint64_t TotalDownload() const {
        std::uint64_t sum = download_bytes_per_second;
        for (const auto& child : children) {
            sum += child.TotalDownload();
        }
        return sum;
    }

    [[nodiscard]] std::uint64_t Total() const {
        return TotalUpload() + TotalDownload();
    }
};

using ProcessTreeSnapshot = std::vector<ProcessTreeNode>;
