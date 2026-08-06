#include "NetworkConnections.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include <memory>
#include <vector>

namespace {

std::wstring FormatIpv4(DWORD ip, WORD port) {
    wchar_t buffer[64]{};
    in_addr addr{};
    addr.S_un.S_addr = ip;
    wchar_t ip_str[32]{};
    InetNtopW(AF_INET, &addr, ip_str, 32);
    swprintf_s(buffer, L"%s:%u", ip_str, ntohs(port));
    return buffer;
}

std::wstring FormatIpv6(const BYTE ip[16], DWORD scope_id, WORD port) {
    wchar_t buffer[128]{};
    in6_addr addr{};
    std::memcpy(&addr, ip, 16);
    wchar_t ip_str[64]{};
    InetNtopW(AF_INET6, &addr, ip_str, 64);
    if (scope_id != 0) {
        swprintf_s(buffer, L"[%s%%%u]:%u", ip_str, scope_id, ntohs(port));
    } else {
        swprintf_s(buffer, L"[%s]:%u", ip_str, ntohs(port));
    }
    return buffer;
}

std::wstring TcpStateToString(DWORD state) {
    switch (state) {
    case MIB_TCP_STATE_CLOSED:     return L"CLOSED";
    case MIB_TCP_STATE_LISTEN:     return L"LISTENING";
    case MIB_TCP_STATE_SYN_SENT:   return L"SYN_SENT";
    case MIB_TCP_STATE_SYN_RCVD:   return L"SYN_RCVD";
    case MIB_TCP_STATE_ESTAB:      return L"ESTABLISHED";
    case MIB_TCP_STATE_FIN_WAIT1:  return L"FIN_WAIT1";
    case MIB_TCP_STATE_FIN_WAIT2:  return L"FIN_WAIT2";
    case MIB_TCP_STATE_CLOSE_WAIT: return L"CLOSE_WAIT";
    case MIB_TCP_STATE_CLOSING:    return L"CLOSING";
    case MIB_TCP_STATE_LAST_ACK:   return L"LAST_ACK";
    case MIB_TCP_STATE_TIME_WAIT:  return L"TIME_WAIT";
    case MIB_TCP_STATE_DELETE_TCB: return L"DELETE_TCB";
    default:                       return L"UNKNOWN";
    }
}

} // namespace

std::vector<SocketConnection> GetProcessConnections(std::uint32_t pid) {
    std::vector<SocketConnection> connections;

    // 1. IPv4 TCP
    DWORD size = 0;
    if (GetExtendedTcpTable(nullptr, &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<BYTE> buffer(size);
        if (GetExtendedTcpTable(buffer.data(), &size, TRUE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
            auto table = reinterpret_cast<PMIB_TCPTABLE_OWNER_PID>(buffer.data());
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (row.dwOwningPid == pid) {
                    SocketConnection conn;
                    conn.protocol = L"TCP";
                    conn.local_address = FormatIpv4(row.dwLocalAddr, static_cast<WORD>(row.dwLocalPort));
                    conn.remote_address = FormatIpv4(row.dwRemoteAddr, static_cast<WORD>(row.dwRemotePort));
                    conn.state = TcpStateToString(row.dwState);
                    connections.push_back(std::move(conn));
                }
            }
        }
    }

    // 2. IPv6 TCP
    size = 0;
    if (GetExtendedTcpTable(nullptr, &size, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<BYTE> buffer(size);
        if (GetExtendedTcpTable(buffer.data(), &size, TRUE, AF_INET6, TCP_TABLE_OWNER_PID_ALL, 0) == NO_ERROR) {
            auto table = reinterpret_cast<PMIB_TCP6TABLE_OWNER_PID>(buffer.data());
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (row.dwOwningPid == pid) {
                    SocketConnection conn;
                    conn.protocol = L"TCP6";
                    conn.local_address = FormatIpv6(row.ucLocalAddr, row.dwLocalScopeId, static_cast<WORD>(row.dwLocalPort));
                    conn.remote_address = FormatIpv6(row.ucRemoteAddr, row.dwRemoteScopeId, static_cast<WORD>(row.dwRemotePort));
                    conn.state = TcpStateToString(row.dwState);
                    connections.push_back(std::move(conn));
                }
            }
        }
    }

    // 3. IPv4 UDP
    size = 0;
    if (GetExtendedUdpTable(nullptr, &size, TRUE, AF_INET, UDP_TABLE_OWNER_PID, 0) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<BYTE> buffer(size);
        if (GetExtendedUdpTable(buffer.data(), &size, TRUE, AF_INET, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
            auto table = reinterpret_cast<PMIB_UDPTABLE_OWNER_PID>(buffer.data());
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (row.dwOwningPid == pid) {
                    SocketConnection conn;
                    conn.protocol = L"UDP";
                    conn.local_address = FormatIpv4(row.dwLocalAddr, static_cast<WORD>(row.dwLocalPort));
                    conn.remote_address = L"*:*";
                    conn.state = L"";
                    connections.push_back(std::move(conn));
                }
            }
        }
    }

    // 4. IPv6 UDP
    size = 0;
    if (GetExtendedUdpTable(nullptr, &size, TRUE, AF_INET6, UDP_TABLE_OWNER_PID, 0) == ERROR_INSUFFICIENT_BUFFER) {
        std::vector<BYTE> buffer(size);
        if (GetExtendedUdpTable(buffer.data(), &size, TRUE, AF_INET6, UDP_TABLE_OWNER_PID, 0) == NO_ERROR) {
            auto table = reinterpret_cast<PMIB_UDP6TABLE_OWNER_PID>(buffer.data());
            for (DWORD i = 0; i < table->dwNumEntries; ++i) {
                const auto& row = table->table[i];
                if (row.dwOwningPid == pid) {
                    SocketConnection conn;
                    conn.protocol = L"UDP6";
                    conn.local_address = FormatIpv6(row.ucLocalAddr, row.dwLocalScopeId, static_cast<WORD>(row.dwLocalPort));
                    conn.remote_address = L"*:*";
                    conn.state = L"";
                    connections.push_back(std::move(conn));
                }
            }
        }
    }

    return connections;
}
