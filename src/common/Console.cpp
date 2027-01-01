#include "Console.h"

#include "Localization.h"
#include "StringUtil.h"

#include <windows.h>

namespace da {

namespace {

void WriteToHandle(DWORD stdHandle, const std::wstring& text, bool localize) {
    if (text.empty()) {
        return;
    }
    const std::wstring localized = localize ? LocalizeText(text) : text;
    HANDLE handle = GetStdHandle(stdHandle);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return;
    }

    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode)) {
        DWORD written = 0;
        WriteConsoleW(handle, localized.data(), static_cast<DWORD>(localized.size()), &written, nullptr);
        return;
    }

    const std::string utf8 = WideToUtf8(localized);
    DWORD written = 0;
    WriteFile(handle, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
}

}  // namespace

void WriteStandardError(const std::wstring& text) {
    WriteToHandle(STD_ERROR_HANDLE, text, true);
}

void WriteStandardErrorRaw(const std::wstring& text) {
    WriteToHandle(STD_ERROR_HANDLE, text, false);
}

void WriteStandardOutput(const std::wstring& text) {
    WriteToHandle(STD_OUTPUT_HANDLE, text, true);
}

}  // namespace da
