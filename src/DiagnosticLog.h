#pragma once

#include <string>
#include <string_view>

void DiagnosticLog(std::string_view message);
void DiagnosticLog(std::wstring_view message);
void DiagnosticLogStatus(std::string_view operation, unsigned long status);
std::wstring DiagnosticLogPath();
std::wstring DiagnosticLogDirectory();
bool SetDiagnosticLogDirectory(std::wstring_view directory);
unsigned int DiagnosticLogRetentionDays();
bool SetDiagnosticLogRetentionDays(unsigned int days);
