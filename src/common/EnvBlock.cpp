#include "EnvBlock.h"

#include "StringUtil.h"
#include "Types.h"

#include <windows.h>

#include <algorithm>

namespace da {

namespace {

std::wstring EntryName(const std::wstring& entry) {
    if (entry.empty() || entry[0] == L'=') {
        return std::wstring();  // Drive current-directory variables (=C:=C:\...).
    }
    const size_t eq = entry.find(L'=');
    return eq == std::wstring::npos ? entry : entry.substr(0, eq);
}

}  // namespace

std::vector<std::wstring> CaptureCurrentEnvironment() {
    std::vector<std::wstring> entries;
    LPWCH raw = GetEnvironmentStringsW();
    if (raw == nullptr) {
        return entries;
    }
    for (const wchar_t* current = raw; *current != L'\0'; current += wcslen(current) + 1) {
        entries.emplace_back(current);
    }
    FreeEnvironmentStringsW(raw);
    return entries;
}

std::vector<wchar_t> BuildEnvironmentBlock(const std::vector<std::wstring>& baseEntries,
                                           const std::vector<std::wstring>& removeNames,
                                           const std::vector<std::pair<std::wstring, std::wstring>>& setVariables) {
    auto isRemoved = [&](const std::wstring& name) {
        for (const std::wstring& removed : removeNames) {
            if (EqualsNoCase(name, removed.c_str())) {
                return true;
            }
        }
        for (const auto& [nameToSet, unused] : setVariables) {
            (void)unused;
            if (EqualsNoCase(name, nameToSet.c_str())) {
                return true;
            }
        }
        return false;
    };

    std::vector<std::wstring> entries;
    entries.reserve(baseEntries.size() + setVariables.size());
    for (const std::wstring& entry : baseEntries) {
        if (entry.empty()) {
            continue;
        }
        const std::wstring name = EntryName(entry);
        if (!name.empty() && isRemoved(name)) {
            continue;
        }
        entries.push_back(entry);
    }
    for (const auto& [name, value] : setVariables) {
        if (!name.empty()) {
            entries.push_back(name + L"=" + value);
        }
    }

    // Windows expects the block to be sorted case-insensitively by variable name. Use the whole
    // entry as a tie-breaker so the order is deterministic.
    std::sort(entries.begin(), entries.end(), [](const std::wstring& a, const std::wstring& b) {
        const std::wstring nameA = EntryName(a);
        const std::wstring nameB = EntryName(b);
        const int byName = CompareStringOrdinal(nameA.c_str(), static_cast<int>(nameA.size()), nameB.c_str(),
                                                static_cast<int>(nameB.size()), TRUE);
        if (byName != 0 && byName != CSTR_EQUAL) {
            return byName == CSTR_LESS_THAN;
        }
        return CompareStringOrdinal(a.c_str(), static_cast<int>(a.size()), b.c_str(), static_cast<int>(b.size()),
                                    TRUE) == CSTR_LESS_THAN;
    });

    std::vector<wchar_t> block;
    for (const std::wstring& entry : entries) {
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(L'\0');
    }
    if (block.empty()) {
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

std::vector<wchar_t> BuildChildEnvironmentBlock(uint32_t threadLimit, const std::wstring& readyEventName) {
    std::vector<std::pair<std::wstring, std::wstring>> setVariables;
    if (threadLimit > 0) {
        setVariables.emplace_back(kThreadLimitEnvVar, std::to_wstring(threadLimit));
    }
    if (!readyEventName.empty()) {
        setVariables.emplace_back(kHookReadyEventEnvVar, readyEventName);
    }
    return BuildEnvironmentBlock(CaptureCurrentEnvironment(), {kThreadLimitEnvVar, kHookReadyEventEnvVar}, setVariables);
}

#ifndef NDEBUG
bool FindEnvironmentEntry(const std::vector<wchar_t>& block, const std::wstring& name, std::wstring& value) {
    value.clear();
    const wchar_t* current = block.data();
    const wchar_t* end = block.data() + block.size();
    while (current < end && *current != L'\0') {
        const std::wstring entry(current);
        current += entry.size() + 1;
        if (entry.empty() || entry[0] == L'=') {
            continue;
        }
        const size_t eq = entry.find(L'=');
        if (eq == std::wstring::npos) {
            continue;
        }
        if (EqualsNoCase(entry.substr(0, eq), name.c_str())) {
            value = entry.substr(eq + 1);
            return true;
        }
    }
    return false;
}
#endif  // NDEBUG

}  // namespace da
