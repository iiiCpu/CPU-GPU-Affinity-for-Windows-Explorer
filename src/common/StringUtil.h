#pragma once

#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

namespace da {

std::wstring Trim(std::wstring_view text);
bool EqualsNoCase(const std::wstring& a, const wchar_t* b);
bool EqualsNoCase(const std::wstring& a, const std::wstring& b);
bool StartsWithNoCase(const std::wstring& text, const wchar_t* prefix);
std::wstring ToUpper(std::wstring text);

// Quotes one argument according to the CommandLineToArgvW rules. Empty strings become "".
std::wstring QuoteArgument(const std::wstring& argument);

// Joins an executable path and already-raw argument strings into a command line.
std::wstring BuildCommandLine(const std::wstring& applicationPath, const std::wstring& rawArguments);

// Best-effort numeric parsing. Accepts decimal digits only, surrounding whitespace is ignored.
bool ParseUInt32(const std::wstring& text, uint32_t& value);

// Converts UTF-8 <-> UTF-16.
std::wstring Utf8ToWide(std::string_view text);
std::string WideToUtf8(std::wstring_view text);

}  // namespace da
