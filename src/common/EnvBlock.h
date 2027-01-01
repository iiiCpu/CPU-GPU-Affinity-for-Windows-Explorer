#pragma once

#include <string>
#include <utility>
#include <vector>

namespace da {

// Builds a sorted, double-null-terminated Unicode environment block for CreateProcessW.
//   removeNames  - variables removed from the parent environment (case-insensitive).
//   setVariables - variables added or replaced (in order, later duplicates win).
// baseEntries is exposed for tests; production code passes the parent environment.
std::vector<wchar_t> BuildEnvironmentBlock(const std::vector<std::wstring>& baseEntries,
                                           const std::vector<std::wstring>& removeNames,
                                           const std::vector<std::pair<std::wstring, std::wstring>>& setVariables);

// Captures the current process environment (each entry as "NAME=VALUE").
std::vector<std::wstring> CaptureCurrentEnvironment();

// Convenience wrapper: removes the launcher/hook control variables and sets the requested values.
// readyEventName is empty when no hook readiness event is needed.
std::vector<wchar_t> BuildChildEnvironmentBlock(uint32_t threadLimit,
                                                const std::wstring& readyEventName = std::wstring());

#ifndef NDEBUG
// Debug-only test helper: returns the value of NAME in a block built by BuildEnvironmentBlock.
bool FindEnvironmentEntry(const std::vector<wchar_t>& block, const std::wstring& name, std::wstring& value);
#endif

}  // namespace da
