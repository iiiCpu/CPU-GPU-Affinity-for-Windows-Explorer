#pragma once

#include <string>

namespace da {

// Writes text to the standard error stream. Uses WriteConsoleW when stderr is a console and
// UTF-8 WriteFile when it is redirected. Does nothing when the handle is not available.
void WriteStandardError(const std::wstring& text);

// Writes an already localized message without applying the catalog a second time.
void WriteStandardErrorRaw(const std::wstring& text);

// Same for standard output.
void WriteStandardOutput(const std::wstring& text);

}  // namespace da
