#include "Registry.h"

#include "ErrorText.h"

#include <vector>

namespace da::reg {

namespace {

void SetError(std::wstring* error, const wchar_t* what, DWORD code) {
    if (error != nullptr) {
        *error = std::wstring(what) + L": " + FormatWin32Error(code);
    }
}

}  // namespace

bool GetString(HKEY root, const std::wstring& subKey, const wchar_t* valueName, std::wstring& value,
               std::wstring* error) {
    value.clear();

    HKEY key = nullptr;
    LONG status = RegOpenKeyExW(root, subKey.c_str(), 0, KEY_QUERY_VALUE, &key);
    if (status != ERROR_SUCCESS) {
        if (status != ERROR_FILE_NOT_FOUND && status != ERROR_PATH_NOT_FOUND) {
            SetError(error, L"Не удалось открыть раздел реестра", static_cast<DWORD>(status));
        }
        return false;
    }

    DWORD type = 0;
    DWORD size = 0;
    status = RegQueryValueExW(key, valueName, nullptr, &type, nullptr, &size);
    if (status != ERROR_SUCCESS) {
        RegCloseKey(key);
        if (status != ERROR_FILE_NOT_FOUND) {
            SetError(error, L"Не удалось прочитать значение реестра", static_cast<DWORD>(status));
        }
        return false;
    }

    if (type != REG_SZ && type != REG_EXPAND_SZ) {
        RegCloseKey(key);
        if (error != nullptr) {
            *error = L"Неожиданный тип значения реестра";
        }
        return false;
    }

    std::vector<wchar_t> buffer(static_cast<size_t>(size / sizeof(wchar_t)) + 1, L'\0');
    DWORD bufferSize = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    status = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &bufferSize);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS) {
        SetError(error, L"Не удалось прочитать значение реестра", static_cast<DWORD>(status));
        return false;
    }

    buffer.back() = L'\0';
    value.assign(buffer.data());
    return true;
}

bool SetString(HKEY root, const std::wstring& subKey, const wchar_t* valueName, const std::wstring& value,
               std::wstring* error) {
    HKEY key = nullptr;
    LONG status = RegCreateKeyExW(root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr,
                                  &key, nullptr);
    if (status != ERROR_SUCCESS) {
        SetError(error, L"Не удалось создать раздел реестра", static_cast<DWORD>(status));
        return false;
    }

    const DWORD size = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    status = RegSetValueExW(key, valueName, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS) {
        SetError(error, L"Не удалось записать значение реестра", static_cast<DWORD>(status));
        return false;
    }
    return true;
}

bool DeleteValue(HKEY root, const std::wstring& subKey, const wchar_t* valueName) {
    HKEY key = nullptr;
    const LONG openStatus = RegOpenKeyExW(root, subKey.c_str(), 0, KEY_SET_VALUE, &key);
    if (openStatus != ERROR_SUCCESS) {
        return openStatus == ERROR_FILE_NOT_FOUND || openStatus == ERROR_PATH_NOT_FOUND;
    }
    const LONG status = RegDeleteValueW(key, valueName);
    RegCloseKey(key);
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
}

bool DeleteTree(HKEY root, const std::wstring& subKey) {
    const LONG status = RegDeleteTreeW(root, subKey.c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
}

bool KeyExists(HKEY root, const std::wstring& subKey) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }
    RegCloseKey(key);
    return true;
}

std::optional<DWORD> GetDword(HKEY root, const std::wstring& subKey, const wchar_t* valueName) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return std::nullopt;
    }

    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    const LONG status = RegQueryValueExW(key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(data)) {
        return std::nullopt;
    }
    return data;
}

}  // namespace da::reg
