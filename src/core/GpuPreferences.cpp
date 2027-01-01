#include "GpuPreferences.h"

#include "Registry.h"

#include <algorithm>
#include <cwctype>
#include <vector>

namespace da {

namespace {

std::wstring Trim(std::wstring_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::iswspace(text[begin]) != 0) {
        ++begin;
    }
    while (end > begin && std::iswspace(text[end - 1]) != 0) {
        --end;
    }
    return std::wstring(text.substr(begin, end - begin));
}

bool EqualsNoCase(const std::wstring& a, const wchar_t* b) {
    return _wcsicmp(a.c_str(), b) == 0;
}

std::wstring ToUpper(std::wstring text) {
    for (wchar_t& c : text) {
        c = static_cast<wchar_t>(std::towupper(c));
    }
    return text;
}

struct Token {
    std::wstring key;
    std::wstring value;
    std::wstring raw;
};

std::vector<Token> SplitTokens(const std::wstring& value) {
    std::vector<Token> tokens;
    size_t pos = 0;
    while (pos <= value.size()) {
        size_t end = value.find(L';', pos);
        if (end == std::wstring::npos) {
            end = value.size();
        }
        const std::wstring raw = Trim(std::wstring_view(value).substr(pos, end - pos));
        if (!raw.empty()) {
            Token token;
            token.raw = raw;
            const size_t eq = raw.find(L'=');
            if (eq == std::wstring::npos) {
                token.key = raw;
            } else {
                token.key = Trim(std::wstring_view(raw).substr(0, eq));
                token.value = Trim(std::wstring_view(raw).substr(eq + 1));
            }
            tokens.push_back(std::move(token));
        }
        if (end == value.size()) {
            break;
        }
        pos = end + 1;
    }
    return tokens;
}

bool IsGpuKey(const std::wstring& key) {
    return EqualsNoCase(key, L"GpuPreference") || EqualsNoCase(key, L"SpecificAdapter");
}

}  // namespace

GpuChoice ParseGpuPreferenceValue(const std::wstring& value) {
    GpuChoice result;
    std::wstring preference;
    std::wstring specificAdapter;

    for (const Token& token : SplitTokens(value)) {
        if (EqualsNoCase(token.key, L"GpuPreference")) {
            preference = token.value;
        } else if (EqualsNoCase(token.key, L"SpecificAdapter")) {
            specificAdapter = ToUpper(token.value);
        }
    }

    if (!specificAdapter.empty() && preference == std::to_wstring(kGpuPreferenceSpecific)) {
        result.kind = GpuChoiceKind::Specific;
        result.adapterId = specificAdapter;
        return result;
    }
    if (preference == L"1") {
        result.kind = GpuChoiceKind::PowerSaving;
    } else if (preference == L"2") {
        result.kind = GpuChoiceKind::HighPerformance;
    } else {
        result.kind = GpuChoiceKind::Default;
    }
    return result;
}

std::wstring MergeGpuPreferenceValue(const std::wstring& existing, const GpuChoice& choice, bool& shouldDelete) {
    std::vector<std::wstring> tokens;
    for (const Token& token : SplitTokens(existing)) {
        if (!IsGpuKey(token.key)) {
            tokens.push_back(token.raw);
        }
    }

    GpuChoice effective = choice;
    if (effective.kind == GpuChoiceKind::Specific) {
        effective.adapterId = ToUpper(effective.adapterId);
        if (effective.adapterId.empty()) {
            effective.kind = GpuChoiceKind::Default;
        }
    }

    switch (effective.kind) {
        case GpuChoiceKind::PowerSaving:
            tokens.push_back(L"GpuPreference=1");
            break;
        case GpuChoiceKind::HighPerformance:
            tokens.push_back(L"GpuPreference=2");
            break;
        case GpuChoiceKind::Specific:
            tokens.push_back(L"SpecificAdapter=" + effective.adapterId);
            tokens.push_back(L"GpuPreference=" + std::to_wstring(kGpuPreferenceSpecific));
            break;
        case GpuChoiceKind::Default:
        default:
            break;
    }

    shouldDelete = tokens.empty();
    if (shouldDelete) {
        return std::wstring();
    }

    std::wstring merged;
    for (const std::wstring& token : tokens) {
        merged += token;
        merged.push_back(L';');
    }
    return merged;
}

GpuChoice ReadGpuPreference(const std::wstring& exePath, const std::wstring& subKey) {
    GpuChoice choice;
    (void)TryReadGpuPreference(exePath, choice, nullptr, subKey);
    return choice;
}

bool TryReadGpuPreference(const std::wstring& exePath, GpuChoice& choice, std::wstring* error,
                          const std::wstring& subKey) {
    if (error != nullptr) {
        error->clear();
    }

    std::wstring raw;
    std::wstring readError;
    if (!reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw, &readError)) {
        if (!readError.empty()) {
            if (error != nullptr) {
                *error = readError;
            }
            // Do not replace the caller's last known good value on an I/O or type error.
            return false;
        }
        choice = GpuChoice{};  // Missing value: default preference.
        return true;
    }

    choice = ParseGpuPreferenceValue(raw);
    return true;
}

bool WriteGpuPreference(const std::wstring& exePath, const GpuChoice& choice, std::wstring* error,
                        const std::wstring& subKey) {
    std::wstring existing;
    const bool hasExisting = reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), existing, error);
    if (!hasExisting && error != nullptr && !error->empty()) {
        return false;
    }

    bool shouldDelete = false;
    const std::wstring merged = MergeGpuPreferenceValue(hasExisting ? existing : L"", choice, shouldDelete);
    if (shouldDelete) {
        if (!hasExisting) {
            return true;
        }
        if (!reg::DeleteValue(HKEY_CURRENT_USER, subKey, exePath.c_str())) {
            if (error != nullptr) {
                *error = L"Не удалось удалить значение UserGpuPreferences.";
            }
            return false;
        }
        return true;
    }
    return reg::SetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), merged, error);
}

}  // namespace da
