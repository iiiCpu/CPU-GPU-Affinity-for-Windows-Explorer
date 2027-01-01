#pragma once

#include <string>

namespace da {

// Appends a diagnostic line to the file named by the DEVICE_AFFINITY_LOG environment variable.
// Used only when the variable is set; otherwise logging is a no-op. Safe to call from DllMain
// (only kernel32 file APIs and no CRT heap heavy lifting beyond std::wstring).
void LogLine(const wchar_t* tag, const std::wstring& message);

// Same, but writes to an explicit path.
void LogLineTo(const std::wstring& path, const wchar_t* tag, const std::wstring& message);

}  // namespace da
