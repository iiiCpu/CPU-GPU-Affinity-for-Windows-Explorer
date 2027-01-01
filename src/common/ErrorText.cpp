#include "ErrorText.h"

namespace da {

namespace {

std::wstring TrimMessage(std::wstring text) {
    while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ' || text.back() == L'\t')) {
        text.pop_back();
    }
    return text;
}

}  // namespace

std::wstring FormatWin32Error(DWORD error) {
    if (error == 0) {
        return L"OK";
    }

    LPWSTR buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, error, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPWSTR>(&buffer), 0,
        nullptr);
    if (length == 0 || buffer == nullptr) {
        return L"код ошибки " + std::to_wstring(error);
    }

    std::wstring message(buffer, length);
    LocalFree(buffer);
    message = TrimMessage(std::move(message));
    return message + L" (код " + std::to_wstring(error) + L")";
}

std::wstring FormatHResult(HRESULT hr) {
    if (SUCCEEDED(hr)) {
        return L"OK";
    }
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) {
        return FormatWin32Error(static_cast<DWORD>(HRESULT_CODE(hr)));
    }

    LPWSTR buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, static_cast<DWORD>(hr), MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    if (length == 0 || buffer == nullptr) {
        wchar_t code[32]{};
        swprintf_s(code, L"0x%08X", static_cast<unsigned int>(hr));
        return L"HRESULT " + std::wstring(code);
    }

    std::wstring message(buffer, length);
    LocalFree(buffer);
    return TrimMessage(std::move(message));
}

}  // namespace da
