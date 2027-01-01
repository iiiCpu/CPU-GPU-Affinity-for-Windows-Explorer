#include "Log.h"

#include "StringUtil.h"
#include "Types.h"

#include <windows.h>

namespace da {

void LogLine(const wchar_t* tag, const std::wstring& message) {
    wchar_t path[MAX_PATH * 4]{};
    const DWORD length = GetEnvironmentVariableW(kLogEnvVar, path, static_cast<DWORD>(std::size(path)));
    if (length == 0 || length >= std::size(path)) {
        return;
    }
    LogLineTo(path, tag, message);
}

void LogLineTo(const std::wstring& path, const wchar_t* tag, const std::wstring& message) {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t prefix[64]{};
    swprintf_s(prefix, L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%u] [%s] ", now.wYear, now.wMonth, now.wDay, now.wHour,
               now.wMinute, now.wSecond, now.wMilliseconds, static_cast<unsigned>(GetCurrentProcessId()), tag);

    // Logs are diagnostic output, not UI. Keep the original technical message so the hook DLL
    // does not need to load user32 or initialize localization inside an arbitrary target process.
    const std::string utf8 = WideToUtf8(std::wstring(prefix) + message + L"\r\n");
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    DWORD written = 0;
    WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    CloseHandle(file);
}

}  // namespace da
