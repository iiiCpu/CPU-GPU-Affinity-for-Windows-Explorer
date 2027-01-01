#pragma once

#include <windows.h>
#include <optional>
#include <string>

namespace da::reg {

// Reads a REG_SZ / REG_EXPAND_SZ value. Returns false when the key/value does not exist
// or has an unexpected type. The value is not environment-expanded.
bool GetString(HKEY root, const std::wstring& subKey, const wchar_t* valueName, std::wstring& value,
               std::wstring* error = nullptr);

// Creates the key if needed and writes a REG_SZ value.
bool SetString(HKEY root, const std::wstring& subKey, const wchar_t* valueName, const std::wstring& value,
               std::wstring* error = nullptr);

bool DeleteValue(HKEY root, const std::wstring& subKey, const wchar_t* valueName);

// Deletes subKey and everything below it. A missing key counts as success.
bool DeleteTree(HKEY root, const std::wstring& subKey);

bool KeyExists(HKEY root, const std::wstring& subKey);

// Reads a REG_DWORD value.
std::optional<DWORD> GetDword(HKEY root, const std::wstring& subKey, const wchar_t* valueName);

}  // namespace da::reg
