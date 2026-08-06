#include "NetworkCollector.h"

#include "DiagnosticLog.h"
#include "NetworkAlgorithms.h"
#include "NetworkEventParser.h"

#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
constexpr GUID kProcessNetworkTraceGuid{
    0xd791533d, 0x8881, 0x4d46, {0xb6, 0x42, 0x82, 0x7a, 0x7a, 0x30, 0x97, 0x59}};

ULONG StopTraceSession(const std::wstring& session_name) {
    const std::size_t bytes = sizeof(EVENT_TRACE_PROPERTIES) +
        (session_name.size() + 1) * sizeof(wchar_t);
    std::vector<std::byte> buffer(bytes);
    auto* properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
    properties->Wnode.BufferSize = static_cast<ULONG>(bytes);
    properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
    std::memcpy(buffer.data() + properties->LoggerNameOffset,
        session_name.c_str(), (session_name.size() + 1) * sizeof(wchar_t));
    return ControlTraceW(0, session_name.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
}

std::unordered_map<std::uint32_t, std::uint32_t> GetSystemParentPids() {
    std::unordered_map<std::uint32_t, std::uint32_t> ppid_map;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{sizeof(pe)};
        if (Process32FirstW(snapshot, &pe)) {
            do {
                ppid_map[pe.th32ProcessID] = pe.th32ParentProcessID;
            } while (Process32NextW(snapshot, &pe));
        }
        CloseHandle(snapshot);
    }
    return ppid_map;
}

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
        DiagnosticLog("collector start skipped: worker is still joinable");
        return;
    }
    stop_requested_ = false;
    running_ = false;
    last_error_ = ERROR_SUCCESS;
    last_snapshot_time_ = std::chrono::steady_clock::now();
    last_diagnostic_time_ = last_snapshot_time_;
    events_received_ = 0;
    events_decoded_ = 0;
    session_name_ = L"ProcessNetworkMonitor-Session";
    DiagnosticLog(L"collector start requested session=" + session_name_);
    worker_ = std::thread(&NetworkCollector::Run, this);
}

void NetworkCollector::Stop() {
    DiagnosticLog("collector stop requested");
    stop_requested_ = true;
    {
        std::scoped_lock lock(session_mutex_);
        if (session_active_) {
            const ULONG stop_status = StopTraceSession(session_name_);
            DiagnosticLogStatus("ControlTrace(STOP) from Stop", stop_status);
        }
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    NetworkCollector* expected = this;
    active_collector_.compare_exchange_strong(expected, nullptr);
    running_ = false;
    DiagnosticLog("collector stopped");
}

void NetworkCollector::Run() {
    DiagnosticLog("collector worker entered");
    const std::size_t bytes = sizeof(EVENT_TRACE_PROPERTIES) +
        (session_name_.size() + 1) * sizeof(wchar_t);
    std::vector<std::byte> buffer(bytes);
    auto* properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
    properties->Wnode.BufferSize = static_cast<ULONG>(bytes);
    properties->Wnode.Guid = kProcessNetworkTraceGuid;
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
    ULONG cleanup_status = StopTraceSession(session_name_);
    DiagnosticLogStatus("ControlTrace(STOP) before StartTrace", cleanup_status);

    TRACEHANDLE session_handle{};
    ULONG status = StartTraceW(&session_handle, session_name_.c_str(), properties);
    DiagnosticLogStatus("StartTrace", status);
    if (status == ERROR_ALREADY_EXISTS) {
        cleanup_status = StopTraceSession(session_name_);
        DiagnosticLogStatus("ControlTrace(STOP) after already exists", cleanup_status);
        status = StartTraceW(&session_handle, session_name_.c_str(), properties);
        DiagnosticLogStatus("StartTrace retry", status);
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
        DiagnosticLogStatus("OpenTrace", last_error_.load());
        ControlTraceW(session_handle, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        std::scoped_lock lock(session_mutex_);
        session_active_ = false;
        active_collector_ = nullptr;
        return;
    }

    running_ = true;
    DiagnosticLog("collector running");
    status = ProcessTrace(&trace_handle, 1, nullptr, nullptr);
    DiagnosticLogStatus("ProcessTrace returned", status);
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
    DiagnosticLog("collector worker exited received=" + std::to_string(events_received_.load()) +
        " decoded=" + std::to_string(events_decoded_.load()) +
        " last_error=" + std::to_string(last_error_.load()));
}

void WINAPI NetworkCollector::EventRecordCallback(EVENT_RECORD* event) {
    NetworkCollector* collector = active_collector_.load();
    if (collector && event) {
        collector->HandleEvent(*event);
    }
}

void NetworkCollector::HandleEvent(const EVENT_RECORD& event) {
    ++events_received_;
    const auto decoded = DecodeNetworkEvent(event);
    if (!decoded) {
        return;
    }
    ++events_decoded_;

    std::scoped_lock lock(counters_mutex_);
    Counters& counters = counters_[decoded->pid];
    SaturatingAdd(decoded->direction == NetworkDirection::Upload
        ? counters.upload
        : counters.download, decoded->size);
}

NetworkCollector::ProcessIdentity NetworkCollector::ResolveProcessIdentity(std::uint32_t pid) {
    if (pid == 4) {
        return {L"System", 0, 0};
    }

    HANDLE raw_process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!raw_process) {
        if (auto found = process_identities_.find(pid); found != process_identities_.end()) {
            return found->second;
        }
        ProcessIdentity identity{L"PID " + std::to_wstring(pid), 0, 0};
        process_identities_[pid] = identity;
        return identity;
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
    if (name.empty()) {
        name = L"PID " + std::to_wstring(pid);
    }

    ProcessIdentity identity{std::move(name), creation_time, 0};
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

    const auto ppid_map = GetSystemParentPids();

    ProcessNetworkSnapshot snapshot;
    snapshot.reserve(smooth_history_.size());
    for (const auto& [pid, state] : smooth_history_) {
        const auto down = static_cast<std::uint64_t>(state.download + 0.5);
        const auto up = static_cast<std::uint64_t>(state.upload + 0.5);
        if (down < 10 && up < 10) {
            continue;
        }
        ProcessIdentity identity = ResolveProcessIdentity(pid);
        auto ppid_it = ppid_map.find(pid);
        std::uint32_t ppid = (ppid_it != ppid_map.end()) ? ppid_it->second : 0;
        identity.ppid = ppid;
        if (auto it = process_identities_.find(pid); it != process_identities_.end()) {
            it->second.ppid = ppid;
        }
        if (identity.name.empty()) {
            identity.name = L"PID " + std::to_wstring(pid);
        }

        snapshot.push_back(ProcessNetworkRate{
            pid, ppid, std::move(identity.name), identity.creation_time, up, down});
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
    if (now - last_diagnostic_time_ >= std::chrono::seconds(60)) {
        last_diagnostic_time_ = now;
        DiagnosticLog("collector health running=" + std::to_string(running_.load() ? 1 : 0) +
            " error=" + std::to_string(last_error_.load()) +
            " received=" + std::to_string(events_received_.load()) +
            " decoded=" + std::to_string(events_decoded_.load()) +
            " active_processes=" + std::to_string(snapshot.size()));
    }
    return snapshot;
}
