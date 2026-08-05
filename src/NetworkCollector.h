#pragma once

#include "NetworkModels.h"

#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>

#include <atomic>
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

    static void WINAPI EventRecordCallback(EVENT_RECORD* event);
    void Run();
    void HandleEvent(const EVENT_RECORD& event);
    std::wstring ResolveProcessName(std::uint32_t pid);

    std::mutex counters_mutex_;
    std::unordered_map<std::uint32_t, Counters> counters_;
    std::unordered_map<std::uint32_t, std::wstring> process_names_;
    std::thread worker_;
    std::atomic_bool stop_requested_{false};
    std::atomic_bool running_{false};
    std::atomic_ulong last_error_{ERROR_SUCCESS};
    struct SmoothState {
        double download{0.0};
        double upload{0.0};
        std::size_t last_rank{999};
        int inactive_count{0};
    };

    TRACEHANDLE session_handle_{};
    bool owns_session_{};
    TRACEHANDLE trace_handle_{INVALID_PROCESSTRACE_HANDLE};
    std::wstring session_name_;
    std::unordered_map<std::uint32_t, SmoothState> smooth_history_;

    static std::atomic<NetworkCollector*> active_collector_;
};
