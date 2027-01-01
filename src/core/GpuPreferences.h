#pragma once

#include "Types.h"

#include <string>

namespace da {

enum class GpuChoiceKind {
    Default,          // Let Windows decide
    PowerSaving,      // GpuPreference=1
    HighPerformance,  // GpuPreference=2
    Specific,         // SpecificAdapter=...;GpuPreference=1073741824
};

struct GpuChoice {
    GpuChoiceKind kind = GpuChoiceKind::Default;
    std::wstring adapterId;  // only for GpuChoiceKind::Specific; uppercase "VVVV&DDDD&SSSSSSSS"

    bool operator==(const GpuChoice&) const = default;
};

// Parses the REG_SZ stored under HKCU\Software\Microsoft\DirectX\UserGpuPreferences.
GpuChoice ParseGpuPreferenceValue(const std::wstring& value);

// Merges a GPU choice into an existing UserGpuPreferences value while preserving unrelated tokens
// (AutoHDREnable, SwapEffectUpgradeEnable, AppStatus, ...). Sets shouldDelete=true when the resulting
// value is empty and the whole registry value should be removed (choice Default, no other tokens).
std::wstring MergeGpuPreferenceValue(const std::wstring& existing, const GpuChoice& choice, bool& shouldDelete);

// Reads the preference for exePath. Missing value means Default. The compatibility wrapper
// returns Default on a read error; TryReadGpuPreference additionally reports that error so callers
// can avoid overwriting an unknown saved preference.
GpuChoice ReadGpuPreference(const std::wstring& exePath, const std::wstring& subKey = kOfficialGpuSubKey);
bool TryReadGpuPreference(const std::wstring& exePath, GpuChoice& choice, std::wstring* error = nullptr,
                          const std::wstring& subKey = kOfficialGpuSubKey);

// Writes the merged preference to HKCU\<subKey>\<exePath>. subKey is exposed for tests.
bool WriteGpuPreference(const std::wstring& exePath, const GpuChoice& choice, std::wstring* error = nullptr,
                        const std::wstring& subKey = kOfficialGpuSubKey);

}  // namespace da
