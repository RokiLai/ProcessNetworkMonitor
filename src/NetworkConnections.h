#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct SocketConnection {
    std::wstring protocol;       // L"TCP", L"UDP", L"TCP6", L"UDP6"
    std::wstring local_address;   // L"192.168.1.100:54321"
    std::wstring remote_address;  // L"140.82.112.4:443"
    std::wstring state;           // L"ESTABLISHED", L"LISTENING", etc.

    [[nodiscard]] std::wstring FormatDisplayString() const {
        if (remote_address.empty() || remote_address == L"*:*" || remote_address == L"0.0.0.0:0" || remote_address == L"[::]:0") {
            return L"[" + protocol + L"] " + local_address + (state.empty() ? L"" : L" (" + state + L")");
        }
        return L"[" + protocol + L"] " + remote_address + (state.empty() ? L"" : L" (" + state + L")");
    }
};

[[nodiscard]] std::vector<SocketConnection> GetProcessConnections(std::uint32_t pid);
