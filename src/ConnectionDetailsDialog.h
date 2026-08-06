#pragma once

#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

void ShowConnectionDetailsDialog(HWND parent, std::uint32_t pid, const std::wstring& process_name);
void ShowConnectionDetailsDialog(HWND parent, const std::vector<std::uint32_t>& pids, const std::wstring& process_name);
