#include "NetworkCollector.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <functional>
#include <memory>
#include <utility>

namespace {
constexpr GUID kKernelNetworkGuid{
    0x7dd42a49, 0x5329, 0x4832, {0x8d, 0xfd, 0x43, 0xd9, 0x79, 0x15, 0x3a, 0x88}};
constexpr GUID kTcpIpGuid{
    0x9a280ac0, 0xc8e0, 0x11d1, {0x84, 0xe2, 0x00, 0xc0, 0x4f, 0xb9, 0x98, 0xa2}};
constexpr GUID kUdpIpGuid{
    0xbf3a50c5, 0xa9c9, 0x4988, {0xa0, 0x05, 0x2d, 0xf0, 0xb7, 0xc8, 0x0f, 0x80}};

struct PidAndSize {
    std::uint32_t pid;
    std::uint32_t size;
};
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
    last_error_ = ERROR_SUCCESS;
    worker_ = std::thread(&NetworkCollector::Run, this);
}

void NetworkCollector::Stop() {
    stop_requested_ = true;
    if (owns_session_ && session_handle_ != 0 && !session_name_.empty()) {
        const std::size_t bytes = sizeof(EVENT_TRACE_PROPERTIES) +
            (session_name_.size() + 1) * sizeof(wchar_t);
        std::vector<std::byte> buffer(bytes);
        auto* properties = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(buffer.data());
        properties->Wnode.BufferSize = static_cast<ULONG>(bytes);
        properties->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);
        ControlTraceW(session_handle_, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
    }
    if (trace_handle_ != INVALID_PROCESSTRACE_HANDLE) {
        CloseTrace(trace_handle_);
    }
    if (worker_.joinable()) {
        worker_.join();
    }
    NetworkCollector* expected = this;
    active_collector_.compare_exchange_strong(expected, nullptr);
    running_ = false;
}

void NetworkCollector::Run() {
    session_name_ = L"ProcessNetworkMonitor";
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

    ULONG status = StartTraceW(&session_handle_, session_name_.c_str(), properties);
    if (status == ERROR_ALREADY_EXISTS) {
        ControlTraceW(0, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        std::memset(properties, 0, sizeof(EVENT_TRACE_PROPERTIES));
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
        status = StartTraceW(&session_handle_, session_name_.c_str(), properties);
    }
    if (status == ERROR_SUCCESS) {
        owns_session_ = true;
    }
    if (status != ERROR_SUCCESS) {
        last_error_ = status;
        session_handle_ = 0;
        return;
    }

    EVENT_TRACE_LOGFILEW log{};
    log.LoggerName = session_name_.data();
    log.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
    log.EventRecordCallback = EventRecordCallback;
    active_collector_ = this;
    trace_handle_ = OpenTraceW(&log);
    if (trace_handle_ == INVALID_PROCESSTRACE_HANDLE) {
        last_error_ = GetLastError();
        if (owns_session_) {
            ControlTraceW(session_handle_, session_name_.c_str(), properties, EVENT_TRACE_CONTROL_STOP);
        }
        session_handle_ = 0;
        active_collector_ = nullptr;
        return;
    }

    running_ = true;
    status = ProcessTrace(&trace_handle_, 1, nullptr, nullptr);
    if (!stop_requested_ && status != ERROR_SUCCESS && status != ERROR_CANCELLED) {
        last_error_ = status;
    }
    running_ = false;
    active_collector_ = nullptr;
    trace_handle_ = INVALID_PROCESSTRACE_HANDLE;
    session_handle_ = 0;
    owns_session_ = false;
}

void WINAPI NetworkCollector::EventRecordCallback(EVENT_RECORD* event) {
    NetworkCollector* collector = active_collector_.load();
    if (collector && event) {
        collector->HandleEvent(*event);
    }
}

void NetworkCollector::HandleEvent(const EVENT_RECORD& event) {
    const bool modern_provider = IsEqualGUID(event.EventHeader.ProviderId, kKernelNetworkGuid);
    const bool classic_provider = IsEqualGUID(event.EventHeader.ProviderId, kTcpIpGuid) ||
        IsEqualGUID(event.EventHeader.ProviderId, kUdpIpGuid);
    if (!modern_provider && !classic_provider) {
        return;
    }

    const USHORT id = classic_provider
        ? event.EventHeader.EventDescriptor.Opcode
        : event.EventHeader.EventDescriptor.Id;
    const bool upload = id == 10 || id == 26 || id == 42 || id == 58;
    const bool download = id == 11 || id == 27 || id == 43 || id == 59;
    if ((!upload && !download) || event.UserDataLength < sizeof(PidAndSize) || !event.UserData) {
        return;
    }

    // Windows Vista+ TCP/IP and UDP/IP event versions place PID and size first.
    // Do not use EVENT_TRACE_HEADER::ProcessId: kernel network events can be
    // emitted by worker threads unrelated to the originating application.
    PidAndSize data{};
    std::memcpy(&data, event.UserData, sizeof(data));
    if (data.pid == 0 || data.size == 0 || data.size > 64U * 1024U * 1024U) {
        return;
    }

    std::scoped_lock lock(counters_mutex_);
    Counters& counters = counters_[data.pid];
    if (upload) {
        counters.upload += data.size;
    } else {
        counters.download += data.size;
    }
}

std::wstring NetworkCollector::ResolveProcessName(std::uint32_t pid) {
    if (pid == 4) {
        return L"System";
    }
    if (auto found = process_names_.find(pid); found != process_names_.end()) {
        return found->second;
    }

    std::wstring result = L"PID " + std::to_wstring(pid);
    HANDLE raw_process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (raw_process) {
        std::unique_ptr<void, decltype(&CloseHandle)> process(raw_process, CloseHandle);
        std::array<wchar_t, 32768> path{};
        DWORD length = static_cast<DWORD>(path.size());
        if (QueryFullProcessImageNameW(raw_process, 0, path.data(), &length)) {
            std::wstring full_path(path.data(), length);
            const std::size_t separator = full_path.find_last_of(L"\\/");
            result = separator == std::wstring::npos ? full_path : full_path.substr(separator + 1);
        }
    }
    process_names_[pid] = result;
    return result;
}

ProcessNetworkSnapshot NetworkCollector::TakeSnapshot() {
    std::unordered_map<std::uint32_t, Counters> interval;
    {
        std::scoped_lock lock(counters_mutex_);
        interval.swap(counters_);
    }

    constexpr double kAlpha = 0.40; // 40% 最新秒速 + 60% 历史平滑速，提供平滑而响应迅速的网速平滑

    // 1. 增加未触发事件的进程衰减计数
    for (auto& [pid, state] : smooth_history_) {
        state.inactive_count++;
    }

    // 2. EWMA 指数加权滑动更新
    for (const auto& [pid, counters] : interval) {
        auto& state = smooth_history_[pid];
        state.inactive_count = 0;

        if (state.download == 0.0 && state.upload == 0.0) {
            state.download = static_cast<double>(counters.download);
            state.upload = static_cast<double>(counters.upload);
        } else {
            state.download = kAlpha * static_cast<double>(counters.download) + (1.0 - kAlpha) * state.download;
            state.upload = kAlpha * static_cast<double>(counters.upload) + (1.0 - kAlpha) * state.upload;
        }
    }

    // 3. 衰减与无流量进程清理
    for (auto it = smooth_history_.begin(); it != smooth_history_.end(); ) {
        if (it->second.inactive_count > 0) {
            it->second.download *= (1.0 - kAlpha);
            it->second.upload *= (1.0 - kAlpha);
        }
        if (it->second.inactive_count > 8 || (it->second.download < 10.0 && it->second.upload < 10.0 && it->second.inactive_count > 2)) {
            it = smooth_history_.erase(it);
        } else {
            ++it;
        }
    }

    ProcessNetworkSnapshot snapshot;
    snapshot.reserve(smooth_history_.size());
    for (const auto& [pid, state] : smooth_history_) {
        std::uint64_t down = static_cast<std::uint64_t>(state.download + 0.5);
        std::uint64_t up = static_cast<std::uint64_t>(state.upload + 0.5);
        if (down < 10 && up < 10) {
            continue;
        }
        snapshot.push_back(ProcessNetworkRate{
            pid, ResolveProcessName(pid), up, down});
    }

    // 4. 带 15% 迟滞缓冲区 (Hysteresis) 的防抖稳定排序
    std::ranges::sort(snapshot, [this](const ProcessNetworkRate& left, const ProcessNetworkRate& right) {
        std::size_t left_last_rank = 999;
        std::size_t right_last_rank = 999;

        if (auto it = smooth_history_.find(left.pid); it != smooth_history_.end()) {
            left_last_rank = it->second.last_rank;
        }
        if (auto it = smooth_history_.find(right.pid); it != smooth_history_.end()) {
            right_last_rank = it->second.last_rank;
        }

        std::uint64_t left_total = left.Total();
        std::uint64_t right_total = right.Total();

        if (left_last_rank < right_last_rank) {
            // Left 上期排名靠前，只有当 Right 显著超越 Left (高出 15%) 时才上位
            return !(right_total > static_cast<std::uint64_t>(left_total * 1.15));
        } else if (right_last_rank < left_last_rank) {
            // Right 上期排名靠前，只有当 Left 显著超越 Right (高出 15%) 时才上位
            return (left_total > static_cast<std::uint64_t>(right_total * 1.15));
        }

        return left_total > right_total;
    });

    if (snapshot.size() > 50) {
        snapshot.resize(50);
    }

    // 更新本次排名记录
    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        if (auto it = smooth_history_.find(snapshot[i].pid); it != smooth_history_.end()) {
            it->second.last_rank = i;
        }
    }

    return snapshot;
}
