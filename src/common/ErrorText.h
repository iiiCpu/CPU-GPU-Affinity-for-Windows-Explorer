#pragma once

#include <windows.h>
#include <string>

namespace da {

// Returns a human-readable message for a Win32 error code (without trailing CR/LF).
std::wstring FormatWin32Error(DWORD error);

// Same for an HRESULT.
std::wstring FormatHResult(HRESULT hr);

}  // namespace da
