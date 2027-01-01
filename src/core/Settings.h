#pragma once

#include "Affinity.h"
#include "CpuTopology.h"
#include "Types.h"

#include <optional>
#include <string>

namespace da {

struct AppSettings {
    // Empty means "no restriction" (all logical processors).
    AffinitySelection affinity;
    // 0 means "no limit".
    uint32_t maxThreads = 0;

    bool IsDefault() const { return affinity.empty() && maxThreads == 0; }
};

// Canonicalizes and validates settings against the current CPU topology.
AppSettings NormalizeSettings(AppSettings settings, const CpuTopology& topology);

// Text form stored in HKCU\Software\DeviceAffinity\Applications:
//   v=1;affinity=0:00000000000000FF;threads=4;
// Empty when settings are default.
std::wstring SerializeSettings(const AppSettings& settings);

// Parses SerializeSettings output. Unknown keys are ignored. Returns nullopt on malformed
// affinity/threads/version values.
std::optional<AppSettings> ParseSettings(const std::wstring& raw);

class SettingsStore {
public:
    explicit SettingsStore(std::wstring subKey = kSettingsSubKey);

    // Missing or malformed values are treated as default settings.
    bool Load(const std::wstring& exePath, const CpuTopology& topology, AppSettings& settings,
              std::wstring* error = nullptr) const;

    // Normalizes settings and stores them; deletes the value when settings are default.
    bool Save(const std::wstring& exePath, const AppSettings& settings, const CpuTopology& topology,
              std::wstring* error = nullptr) const;

    const std::wstring& SubKey() const { return subKey_; }

private:
    std::wstring subKey_;
};

}  // namespace da
