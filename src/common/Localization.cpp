#include "Localization.h"

#include "LocalizationData.h"

#include <atomic>
#include <cwchar>
#include <cwctype>
#include <vector>

namespace da {

namespace {

const LocalizedStringCatalog* FindCatalog(LocalizedLanguage language) {
    for (const LocalizedStringCatalog& catalog : kLocalizedStringCatalogs) {
        if (catalog.language == language) {
            return &catalog;
        }
    }
    return nullptr;
}

bool IsExecutableExtensionAt(const std::wstring& text, size_t pos) {
    if (pos + 4 > text.size() || text[pos] != L'.') {
        return false;
    }
    const wchar_t first = static_cast<wchar_t>(std::towlower(text[pos + 1]));
    const wchar_t second = static_cast<wchar_t>(std::towlower(text[pos + 2]));
    const wchar_t third = static_cast<wchar_t>(std::towlower(text[pos + 3]));
    return (first == L'e' && second == L'x' && third == L'e') ||
           (first == L'l' && second == L'n' && third == L'k');
}

// Returns the length of a dynamic path/executable token at pos, or zero if pos does not start one.
// The scan is deliberately conservative: quoted values are handled separately above, while an
// unquoted value is protected through its .exe/.lnk extension (paths may contain spaces).
size_t DynamicPathLength(const std::wstring& text, size_t pos) {
    const bool drivePath = pos + 2 < text.size() && std::iswalpha(text[pos]) != 0 && text[pos + 1] == L':' &&
                           (text[pos + 2] == L'\\' || text[pos + 2] == L'/');
    const bool uncPath = pos + 1 < text.size() && text[pos] == L'\\' && text[pos + 1] == L'\\';
    if (!drivePath && !uncPath) {
        return 0;
    }

    size_t firstSpace = std::wstring::npos;
    for (size_t i = pos; i < text.size(); ++i) {
        const wchar_t c = text[i];
        if (c == L'\r' || c == L'\n' || c == L'»' || c == L'"') {
            break;
        }
        if ((c == L' ' || c == L'\t') && firstSpace == std::wstring::npos) {
            firstSpace = i;
        }
        if (IsExecutableExtensionAt(text, i)) {
            return i + 4 - pos;
        }
    }
    if (firstSpace != std::wstring::npos) {
        return firstSpace - pos;
    }
    size_t end = pos;
    while (end < text.size() && text[end] != L'\r' && text[end] != L'\n' && text[end] != L'»' && text[end] != L'"') {
        ++end;
    }
    return end - pos;
}

size_t ExecutableTokenLength(const std::wstring& text, size_t pos) {
    size_t end = pos;
    while (end < text.size() && std::iswspace(text[end]) == 0 && text[end] != L'<' && text[end] != L'>' &&
           text[end] != L'|' && text[end] != L'"' && text[end] != L'«' && text[end] != L'»' &&
           text[end] != L'\r' && text[end] != L'\n') {
        ++end;
    }
    for (size_t i = pos; i + 4 <= end; ++i) {
        if (IsExecutableExtensionAt(text, i)) {
            return i + 4 - pos;
        }
    }
    return 0;
}

// Replaces every known source phrase in text. At each position the longest matching phrase wins;
// when both catalogs contain the same phrase, the primary (active language) catalog wins. Phrases
// missing from the primary catalog are taken from the English fallback catalog, so composed
// strings can mix languages phrase by phrase. Dynamic paths and quoted values are copied verbatim.
std::wstring ReplacePhrases(const std::wstring& text, const LocalizedStringCatalog* primary,
                            const LocalizedStringCatalog* fallback) {
    std::wstring result;
    result.reserve(text.size());
    size_t pos = 0;
    bool insideQuotedValue = false;
    while (pos < text.size()) {
        const LocalizedStringEntry* best = nullptr;
        size_t bestLength = 0;

        if (insideQuotedValue) {
            // A quoted value is normally a path inserted between « and ». Translate only the
            // closing delimiter and the static text after it; never translate the path itself.
            for (const LocalizedStringCatalog* catalog : {primary, fallback}) {
                if (catalog == nullptr) {
                    continue;
                }
                for (size_t i = 0; i < catalog->count; ++i) {
                    const LocalizedStringEntry& entry = catalog->entries[i];
                    const size_t keyLength = std::wcslen(entry.source);
                    if (entry.source[0] == L'»' && keyLength > bestLength && pos + keyLength <= text.size() &&
                        text.compare(pos, keyLength, entry.source) == 0) {
                        best = &entry;
                        bestLength = keyLength;
                    }
                }
            }
            if (best != nullptr) {
                result += best->translation;
                pos += bestLength;
                insideQuotedValue = false;
            } else {
                result.push_back(text[pos]);
                ++pos;
            }
            continue;
        }

        if (const size_t pathLength = DynamicPathLength(text, pos); pathLength > 0) {
            result.append(text, pos, pathLength);
            pos += pathLength;
            continue;
        }
        if (const size_t tokenLength = ExecutableTokenLength(text, pos); tokenLength > 0) {
            result.append(text, pos, tokenLength);
            pos += tokenLength;
            continue;
        }

        for (const LocalizedStringCatalog* catalog : {primary, fallback}) {
            if (catalog == nullptr) {
                continue;
            }
            for (size_t i = 0; i < catalog->count; ++i) {
                const LocalizedStringEntry& entry = catalog->entries[i];
                const size_t keyLength = std::wcslen(entry.source);
                if (keyLength > bestLength && pos + keyLength <= text.size() &&
                    text.compare(pos, keyLength, entry.source) == 0) {
                    best = &entry;
                    bestLength = keyLength;
                }
            }
        }
        if (best != nullptr) {
            result += best->translation;
            const wchar_t* opening = std::wcschr(best->source, L'«');
            const wchar_t* closing = std::wcschr(best->source, L'»');
            if (opening != nullptr && (closing == nullptr || closing < opening)) {
                insideQuotedValue = true;
            }
            pos += bestLength;
        } else {
            result.push_back(text[pos]);
            ++pos;
        }
    }
    return result;
}

LocalizedLanguage LanguageFromName(const wchar_t* name) {
    struct LanguageCode {
        const wchar_t* code;
        LocalizedLanguage language;
    };
    static const LanguageCode codes[] = {
        {L"en", LocalizedLanguage::English},          {L"ru", LocalizedLanguage::Russian},
        {L"uk", LocalizedLanguage::Ukrainian},        {L"de", LocalizedLanguage::German},
        {L"fr", LocalizedLanguage::French},           {L"es", LocalizedLanguage::Spanish},
        {L"it", LocalizedLanguage::Italian},          {L"pt", LocalizedLanguage::Portuguese},
        {L"pl", LocalizedLanguage::Polish},           {L"nl", LocalizedLanguage::Dutch},
        {L"zh", LocalizedLanguage::ChineseSimplified}, {L"ja", LocalizedLanguage::Japanese},
        {L"ko", LocalizedLanguage::Korean},
    };
    // Accept both short codes (en, ru, zh) and Windows/BCP-47 culture names
    // (en-US, ru-RU, zh-CN). Only the primary subtag selects the catalog.
    std::wstring primary = name != nullptr ? name : L"";
    const size_t separator = primary.find_first_of(L"-_");
    if (separator != std::wstring::npos) {
        primary.resize(separator);
    }
    for (const LanguageCode& item : codes) {
        if (_wcsicmp(primary.c_str(), item.code) == 0) {
            return item.language;
        }
    }
    return LocalizedLanguage::English;
}

LocalizedLanguage LanguageFromLangId(LANGID langId) {
    switch (PRIMARYLANGID(langId)) {
        case LANG_RUSSIAN:
            return LocalizedLanguage::Russian;
        case LANG_UKRAINIAN:
            return LocalizedLanguage::Ukrainian;
        case LANG_GERMAN:
            return LocalizedLanguage::German;
        case LANG_FRENCH:
            return LocalizedLanguage::French;
        case LANG_SPANISH:
            return LocalizedLanguage::Spanish;
        case LANG_ITALIAN:
            return LocalizedLanguage::Italian;
        case LANG_PORTUGUESE:
            return LocalizedLanguage::Portuguese;
        case LANG_POLISH:
            return LocalizedLanguage::Polish;
        case LANG_DUTCH:
            return LocalizedLanguage::Dutch;
        case LANG_CHINESE:
            return LocalizedLanguage::ChineseSimplified;
        case LANG_JAPANESE:
            return LocalizedLanguage::Japanese;
        case LANG_KOREAN:
            return LocalizedLanguage::Korean;
        case LANG_ENGLISH:
        default:
            return LocalizedLanguage::English;
    }
}

#ifndef NDEBUG
// -1 means automatic detection; otherwise the overridden language.
std::atomic<int> g_languageOverride = -1;
#endif

}  // namespace

LocalizedLanguage DetectLocalizationLanguage() {
    // Query the required size first: culture names and test overrides are not limited to a fixed
    // 16-character buffer. This also keeps the behavior identical to the PowerShell installer.
    const DWORD length = GetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", nullptr, 0);
    if (length > 0) {
        std::vector<wchar_t> value(static_cast<size_t>(length) + 1, L'\0');
        const DWORD copied = GetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", value.data(), length + 1);
        if (copied > 0 && copied <= length) {
            return LanguageFromName(value.data());
        }
    }
    return LanguageFromLangId(GetUserDefaultUILanguage());
}

LocalizedLanguage GetLocalizationLanguage() {
#ifndef NDEBUG
    const int overrideValue = g_languageOverride.load(std::memory_order_relaxed);
    if (overrideValue >= 0 && overrideValue < static_cast<int>(LocalizedLanguage::Count)) {
        return static_cast<LocalizedLanguage>(overrideValue);
    }
#endif
    return DetectLocalizationLanguage();
}

#ifndef NDEBUG
void SetLocalizationLanguage(LocalizedLanguage language) {
    g_languageOverride.store(language == LocalizedLanguage::Count ? -1 : static_cast<int>(language),
                             std::memory_order_relaxed);
}
#endif

std::wstring LocalizeText(const std::wstring& text) {
    if (text.empty()) {
        return text;
    }
    const LocalizedLanguage language = GetLocalizationLanguage();
    if (language == LocalizedLanguage::Russian) {
        return text;  // The source strings are Russian already.
    }
    const LocalizedStringCatalog* primary = FindCatalog(language);
    const LocalizedStringCatalog* english = FindCatalog(LocalizedLanguage::English);
    if (primary == nullptr && english == nullptr) {
        return text;
    }
    if (primary == english) {
        return ReplacePhrases(text, primary, nullptr);
    }
    return ReplacePhrases(text, primary, english);
}

std::wstring LocalizeTextPreservingDynamic(const std::wstring& text,
                                           const std::vector<std::wstring>& dynamicValues) {
    if (text.empty() || dynamicValues.empty()) {
        return LocalizeText(text);
    }

    std::wstring result;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t bestPos = std::wstring::npos;
        const std::wstring* bestValue = nullptr;
        for (const std::wstring& value : dynamicValues) {
            if (value.empty()) {
                continue;
            }
            const size_t found = text.find(value, pos);
            if (found == std::wstring::npos) {
                continue;
            }
            if (bestValue == nullptr || found < bestPos ||
                (found == bestPos && value.size() > bestValue->size())) {
                bestPos = found;
                bestValue = &value;
            }
        }
        if (bestValue == nullptr) {
            result += LocalizeText(text.substr(pos));
            break;
        }
        result += LocalizeText(text.substr(pos, bestPos - pos));
        result += *bestValue;
        pos = bestPos + bestValue->size();
    }
    return result;
}

}  // namespace da
