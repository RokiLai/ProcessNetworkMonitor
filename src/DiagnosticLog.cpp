#include "DiagnosticLog.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <mutex>
#include <string>

namespace {
constexpr LONGLONG kMaximumLogBytes = 2LL * 1024 * 1024;
std::mutex g_log_mutex;

std::wstring LogDirectory() {
    std::array<wchar_t, 32768> local_app_data{};
    const DWORD length = GetEnvironmentVariableW(
        L"LOCALAPPDATA", local_app_data.data(), static_cast<DWORD>(local_app_data.size()));
    if (length == 0 || length >= local_app_data.size()) {
        return {};
    }

    std::wstring application_directory(local_app_data.data(), length);
    application_directory += L"\\ProcessNetworkMonitor";
    CreateDirectoryW(application_directory.c_str(), nullptr);

    std::wstring log_directory = application_directory + L"\\logs";
    CreateDirectoryW(log_directory.c_str(), nullptr);
    return log_directory;
}

std::wstring SettingsPath() {
    const std::wstring directory = LogDirectory();
    if (directory.empty()) {
        return {};
    }
    const std::size_t separator = directory.find_last_of(L"\\/");
    const std::wstring application_directory = separator == std::wstring::npos
        ? directory
        : directory.substr(0, separator);
    return application_directory + L"\\settings.ini";
}

bool IsSupportedRetention(unsigned int days) {
    return days == 1 || days == 3 || days == 7 || days == 30;
}

void CleanupExpiredLogs(const std::wstring& directory, unsigned int retention_days) {
    if (directory.empty()) {
        return;
    }
    const std::wstring pattern = directory + L"\\ProcessNetworkMonitor-*.log*";
    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &data);
    if (search == INVALID_HANDLE_VALUE) {
        return;
    }

    FILETIME now_file_time{};
    GetSystemTimeAsFileTime(&now_file_time);
    ULARGE_INTEGER now{};
    now.LowPart = now_file_time.dwLowDateTime;
    now.HighPart = now_file_time.dwHighDateTime;
    const ULONGLONG maximum_age = static_cast<ULONGLONG>(retention_days) *
        24ULL * 60ULL * 60ULL * 10000000ULL;

    do {
        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        ULARGE_INTEGER modified{};
        modified.LowPart = data.ftLastWriteTime.dwLowDateTime;
        modified.HighPart = data.ftLastWriteTime.dwHighDateTime;
        if (now.QuadPart > modified.QuadPart && now.QuadPart - modified.QuadPart > maximum_age) {
            const std::wstring expired_path = directory + L"\\" + data.cFileName;
            DeleteFileW(expired_path.c_str());
        }
    } while (FindNextFileW(search, &data));
    FindClose(search);
}

std::string ToUtf8(std::wstring_view text) {
    if (text.empty()) {
        return {};
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) {
        return "<wide string conversion failed>";
    }
    std::string result(static_cast<std::size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
        result.data(), bytes, nullptr, nullptr);
    return result;
}

std::string Prefix() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::array<char, 96> buffer{};
    std::snprintf(buffer.data(), buffer.size(),
        "%04u-%02u-%02u %02u:%02u:%02u.%03u pid=%lu tid=%lu ",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
        now.wMilliseconds, GetCurrentProcessId(), GetCurrentThreadId());
    return buffer.data();
}

void RotateIfNeeded(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes)) {
        return;
    }
    ULARGE_INTEGER size{};
    size.LowPart = attributes.nFileSizeLow;
    size.HighPart = attributes.nFileSizeHigh;
    if (size.QuadPart < static_cast<ULONGLONG>(kMaximumLogBytes)) {
        return;
    }

    const std::wstring backup = path + L".1";
    DeleteFileW(backup.c_str());
    MoveFileExW(path.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING);
}
} // namespace

std::wstring DiagnosticLogPath() {
    const std::wstring directory = LogDirectory();
    if (directory.empty()) {
        return {};
    }
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::array<wchar_t, 64> name{};
    std::swprintf(name.data(), name.size(), L"ProcessNetworkMonitor-%04u%02u%02u.log",
        now.wYear, now.wMonth, now.wDay);
    return directory + L"\\" + name.data();
}

unsigned int DiagnosticLogRetentionDays() {
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return 7;
    }
    const unsigned int days = GetPrivateProfileIntW(L"Logging", L"RetentionDays", 7, path.c_str());
    return IsSupportedRetention(days) ? days : 7;
}

bool SetDiagnosticLogRetentionDays(unsigned int days) {
    if (!IsSupportedRetention(days)) {
        return false;
    }
    const std::wstring path = SettingsPath();
    if (path.empty()) {
        return false;
    }
    const std::wstring value = std::to_wstring(days);
    if (!WritePrivateProfileStringW(L"Logging", L"RetentionDays", value.c_str(), path.c_str())) {
        return false;
    }
    std::scoped_lock lock(g_log_mutex);
    CleanupExpiredLogs(LogDirectory(), days);
    return true;
}

void DiagnosticLog(std::string_view message) {
    std::scoped_lock lock(g_log_mutex);
    const std::wstring path = DiagnosticLogPath();
    if (path.empty()) {
        return;
    }
    CleanupExpiredLogs(LogDirectory(), DiagnosticLogRetentionDays());
    RotateIfNeeded(path);

    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }

    std::string line = Prefix();
    line.append(message);
    line.append("\r\n");
    DWORD written{};
    WriteFile(file, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
    CloseHandle(file);
}

void DiagnosticLog(std::wstring_view message) {
    DiagnosticLog(ToUtf8(message));
}

void DiagnosticLogStatus(std::string_view operation, unsigned long status) {
    std::string message(operation);
    message += " status=";
    message += std::to_string(status);
    DiagnosticLog(message);
}
