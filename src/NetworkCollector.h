#pragma once

#include "NetworkModels.h"

#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

class NetworkCollector final {
public:
    NetworkCollector() = default;
    ~NetworkCollector();

    NetworkCollector(const NetworkCollector&) = delete;
    NetworkCollector& operator=(const NetworkCollector&) = delete;

    void Start();
    void Stop();
    ProcessNetworkSnapshot TakeSnapshot();

    [[nodiscard]] bool IsRunning() const { return running_.load(); }
    [[nodiscard]] unsigned long LastError() const { return last_error_.load(); }

private:
    struct Counters {
        std::uint64_t upload{};
        std::uint64_t download{};
    };

    struct ProcessIdentity {
        std::wstring name;
        std::uint64_t creation_time{};
        std::uint32_t ppid{};
    };

    struct SmoothState {
        double download{};
        double upload{};
        std::size_t last_rank{999};
        double inactive_seconds{};
    };

    static void WINAPI EventRecordCallback(EVENT_RECORD* event);
    void Run();
    void HandleEvent(const EVENT_RECORD& event);
    ProcessIdentity ResolveProcessIdentity(std::uint32_t pid);

    std::mutex counters_mutex_;
    std::unordered_map<std::uint32_t, Counters> counters_;
    std::unordered_map<std::uint32_t, ProcessIdentity> process_identities_;
    std::thread worker_;
    std::atomic_bool stop_requested_{false};
    std::atomic_bool running_{false};
    std::atomic_ulong last_error_{ERROR_SUCCESS};
    std::atomic_uint64_t events_received_{};
    std::atomic_uint64_t events_decoded_{};

    std::mutex session_mutex_;
    bool session_active_{};
    std::wstring session_name_;

    std::unordered_map<std::uint32_t, SmoothState> smooth_history_;
    std::chrono::steady_clock::time_point last_snapshot_time_{};
    std::chrono::steady_clock::time_point last_diagnostic_time_{};

    static std::atomic<NetworkCollector*> active_collector_;
};
