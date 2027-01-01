#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace da {

// Languages with a translation catalog. English is the default language and the fallback for
// missing translations; the original strings in the code are Russian.
enum class LocalizedLanguage {
    English = 0,
    Russian,
    Ukrainian,
    German,
    French,
    Spanish,
    Italian,
    Portuguese,
    Polish,
    Dutch,
    ChineseSimplified,
    Japanese,
    Korean,
    Count,  // also accepted by SetLocalizationLanguage to restore automatic detection
};

// Detects the language from the DEVICE_AFFINITY_LANG environment variable (en, ru, uk, de, fr,
// es, it, pt, pl, nl, zh, ja, ko) or from the Windows UI language. English is the fallback.
LocalizedLanguage DetectLocalizationLanguage();

// Language used for the current text lookups (automatic detection unless overridden).
LocalizedLanguage GetLocalizationLanguage();

#ifndef NDEBUG
// Debug-only language override for tests and tools. LocalizedLanguage::Count restores automatic
// detection based on the environment and the Windows UI language.
void SetLocalizationLanguage(LocalizedLanguage language);
#endif

// Localizes text with the active catalog. Known Russian source phrases are replaced by their
// translation, including inside longer composed strings (a message plus dynamic details, or
// several sentences joined together). Unknown text is returned unchanged; phrases missing from
// the active catalog fall back to English.
std::wstring LocalizeText(const std::wstring& text);

// Localizes static fragments of a composed message while copying every occurrence of the supplied
// dynamic values verbatim. This is used for paths, filenames, hardware names and other values that
// must never be interpreted as UI source phrases.
std::wstring LocalizeTextPreservingDynamic(const std::wstring& text,
                                           const std::vector<std::wstring>& dynamicValues);

inline std::wstring LocalizeText(const wchar_t* text) {
    return text != nullptr ? LocalizeText(std::wstring(text)) : std::wstring();
}

// Translates the captions of a window and all of its descendants (dialog template labels such as
// group boxes and static texts).
void LocalizeWindowTextTree(HWND hwnd);

// Win32 wrappers with distinct names (to avoid argument-dependent lookup ambiguity with the
// system APIs). They forward to the real APIs after localizing user-visible strings. They live in
// LocalizationWin32.cpp, which requires user32/comctl32 (not used by the hook DLL).
int WINAPI LocalizedMessageBox(HWND hwnd, LPCWSTR text, LPCWSTR caption, UINT type);
BOOL WINAPI LocalizedSetWindowText(HWND hwnd, LPCWSTR text);
LRESULT WINAPI LocalizedSendMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

}  // namespace da
