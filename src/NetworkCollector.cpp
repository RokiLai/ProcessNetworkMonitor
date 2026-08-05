#include "NetworkCollector.h"

#include "NetworkAlgorithms.h"
#include "NetworkEventParser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

namespace {
std::uint64_t FileTimeValue(const FILETIME& value) {
    ULARGE_INTEGER combined{};
    combined.LowPart = value.dwLowDateTime;
    combined.HighPart = value.dwHighDateTime;
    return combined.QuadPart;
}

void SaturatingAdd(std::uint64_t& target, std::uint64_t value) {
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    target = value > maximum - target ? maximum : target + value;
}
}

std::atomic<NetworkCollector*> NetworkCollector::active_collector_{nullptr};

NetworkCollector::~NetworkCollector() {
    Stop();
}

void NetworkCollector::Start() {
    if (worker_.joinable()) {
        return;
    }
    stop_requested_ = false;
    running_ = false;
    last_error_ = ERROR_SUCCESS;
    last_snapshot_time_ = std::chrono::steady_clock::now();
    session_name_ = L"ProcessNetworkMonitor-Session";
    worker_ = std::thread(&NetworkCollector::Run, this);
}

void NetworkCollector::Stop() {
    stop_requested_ = true;
    {
        std::scoped_lock lock(session_mutex_);
        if (session_active_) {
            const std::size_t bytes = sizeof(EVENT_TRACE_PROPERTIES) +
                (session_name_.size() + 1) * sizeof(wchar_t);
            std::vector<std::byte> buffer(bytes);
            auto* properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
            properties->Wnode.BufferSize = static_cast<ULONG>(bytes);
            properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
            ControlTraceW(0, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        }
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    NetworkCollector* expected = this;
    active_collector_.compare_exchange_strong(expected, nullptr);
    running_ = false;
}

void NetworkCollector::Run() {
    const std::size_t bytes = sizeof(EVENT_TRACE_PROPERTIES) +
        (session_name_.size() + 1) * sizeof(wchar_t);
    std::vector<std::byte> buffer(bytes);
    auto* properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
    properties->Wnode.BufferSize = static_cast<ULONG>(bytes);
    properties->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
    properties->Wnode.ClientContext = 1;
    properties->BufferSize = 64;
    properties->MinimumBuffers = 4;
    properties->MaximumBuffers = 16;
    properties->FlushTimer = 1;
    properties->LogFileMode = EVENT_TRACE_REAL_TIME_MODE | EVENT_TRACE_SYSTEM_LOGGER_MODE;
    properties->EnableFlags = EVENT_TRACE_FLAG_NETWORK_TCPIP;
    properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
    std::memcpy(buffer.data() + properties->LoggerNameOffset,
        session_name_.c_str(), (session_name_.size() + 1) * sizeof(wchar_t));

    // 在尝试启动新的跟踪之前，先清理掉上次运行或崩溃残留的同名 Trace
    ControlTraceW(0, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);

    TRACEHANDLE session_handle{};
    ULONG status = StartTraceW(&session_handle, session_name_.c_str(), properties);
    if (status == ERROR_ALREADY_EXISTS) {
        ControlTraceW(0, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        status = StartTraceW(&session_handle, session_name_.c_str(), properties);
    }
    if (status != ERROR_SUCCESS) {
        last_error_ = status;
        return;
    }

    {
        std::scoped_lock lock(session_mutex_);
        session_active_ = true;
        if (stop_requested_) {
            ControlTraceW(session_handle, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
            session_active_ = false;
            return;
        }
    }

    EVENT_TRACE_LOGFILEW log{};
    log.LoggerName = session_name_.data();
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = EventRecordCallback;
    active_collector_ = this;
    TRACEHANDLE trace_handle = OpenTraceW(&log);
    if (trace_handle == INVALID_PROCESSTRACE_HANDLE) {
        last_error_ = GetLastError();
        ControlTraceW(session_handle, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        std::scoped_lock lock(session_mutex_);
        session_active_ = false;
        active_collector_ = nullptr;
        return;
    }

    running_ = true;
    status = ProcessTrace(&trace_handle, 1, nullptr, nullptr);
    running_ = false;
    CloseTrace(trace_handle);
    ControlTraceW(session_handle, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
    if (!stop_requested_ && status != ERROR_SUCCESS && status != ERROR_CANCELLED) {
        last_error_ = status;
    }

    {
        std::scoped_lock lock(session_mutex_);
        session_active_ = false;
    }
    active_collector_ = nullptr;
}

void WINAPI NetworkCollector::EventRecordCallback(EVENT_RECORD* event) {
    NetworkCollector* collector = active_collector_.load();
    if (collector && event) {
        collector->HandleEvent(*event);
    }
}

void NetworkCollector::HandleEvent(const EVENT_RECORD& event) {
    const auto decoded = DecodeNetworkEvent(event);
    if (!decoded) {
        return;
    }

    std::scoped_lock lock(counters_mutex_);
    Counters& counters = counters_[decoded->pid];
    SaturatingAdd(decoded->direction == NetworkDirection::Upload
        ? counters.upload
        : counters.download, decoded->size);
}

NetworkCollector::ProcessIdentity NetworkCollector::ResolveProcessIdentity(std::uint32_t pid) {
    if (pid == 4) {
        return {L"System", 0};
    }

    HANDLE raw_process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!raw_process) {
        if (auto found = process_identities_.find(pid); found != process_identities_.end()) {
            return found->second;
        }
        return {L"PID " + std::to_wstring(pid), 0};
    }
    std::unique_ptr<void, decltype(&CloseHandle)> process(raw_process, CloseHandle);

    FILETIME creation{}, exit{}, kernel{}, user{};
    const std::uint64_t creation_time = GetProcessTimes(raw_process, &creation, &exit, &kernel, &user)
        ? FileTimeValue(creation)
        : 0;
    if (auto found = process_identities_.find(pid);
        found != process_identities_.end() && creation_time != 0 && found->second.creation_time == creation_time) {
        return found->second;
    }

    std::wstring name = L"PID " + std::to_wstring(pid);
    std::array<wchar_t, 32768> path{};
    DWORD length = static_cast<DWORD>(path.size());
    if (QueryFullProcessImageNameW(raw_process, 0, path.data(), &length)) {
        std::wstring full_path(path.data(), length);
        const std::size_t separator = full_path.find_last_of(L"\\/");
        name = separator == std::wstring::npos ? full_path : full_path.substr(separator + 1);
    }

    ProcessIdentity identity{std::move(name), creation_time};
    process_identities_[pid] = identity;
    return identity;
}

ProcessNetworkSnapshot NetworkCollector::TakeSnapshot() {
    const auto now = std::chrono::steady_clock::now();
    double elapsed_seconds = std::chrono::duration<double>(now - last_snapshot_time_).count();
    last_snapshot_time_ = now;
    elapsed_seconds = std::clamp(elapsed_seconds, 0.001, 60.0);

    std::unordered_map<std::uint32_t, Counters> interval;
    {
        std::scoped_lock lock(counters_mutex_);
        interval.swap(counters_);
    }

    const double alpha = EwmaAlpha(elapsed_seconds);
    const double retention = 1.0 - alpha;
    for (auto& [pid, state] : smooth_history_) {
        state.inactive_seconds += elapsed_seconds;
    }

    for (const auto& [pid, counters] : interval) {
        auto& state = smooth_history_[pid];
        state.inactive_seconds = 0.0;
        const double download = BytesPerSecond(counters.download, elapsed_seconds);
        const double upload = BytesPerSecond(counters.upload, elapsed_seconds);
        if (state.download == 0.0 && state.upload == 0.0) {
            state.download = download;
            state.upload = upload;
        } else {
            state.download = alpha * download + retention * state.download;
            state.upload = alpha * upload + retention * state.upload;
        }
    }

    for (auto it = smooth_history_.begin(); it != smooth_history_.end();) {
        if (it->second.inactive_seconds > 0.0) {
            it->second.download *= retention;
            it->second.upload *= retention;
        }
        const bool expired = it->second.inactive_seconds > 8.0 ||
            (it->second.download < 10.0 && it->second.upload < 10.0 && it->second.inactive_seconds > 2.0);
        if (expired) {
            process_identities_.erase(it->first);
            it = smooth_history_.erase(it);
        } else {
            ++it;
        }
    }

    ProcessNetworkSnapshot snapshot;
    snapshot.reserve(smooth_history_.size());
    for (const auto& [pid, state] : smooth_history_) {
        const auto down = static_cast<std::uint64_t>(state.download + 0.5);
        const auto up = static_cast<std::uint64_t>(state.upload + 0.5);
        if (down < 10 && up < 10) {
            continue;
        }
        ProcessIdentity identity = ResolveProcessIdentity(pid);
        snapshot.push_back(ProcessNetworkRate{
            pid, std::move(identity.name), identity.creation_time, up, down});
    }

    std::unordered_map<std::uint32_t, std::size_t> previous_ranks;
    previous_ranks.reserve(smooth_history_.size());
    for (const auto& [pid, state] : smooth_history_) {
        if (state.last_rank != 999) {
            previous_ranks.emplace(pid, state.last_rank);
        }
    }
    ApplyStableRanking(snapshot, previous_ranks);

    if (snapshot.size() > 50) {
        snapshot.resize(50);
    }
    for (std::size_t index = 0; index < snapshot.size(); ++index) {
        smooth_history_[snapshot[index].pid].last_rank = index;
    }
    return snapshot;
}
