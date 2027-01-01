#include "Settings.h"

#include "Registry.h"

#include <cwctype>
#include <string_view>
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

bool ParseUnsigned(const std::wstring& text, uint64_t maxValue, uint64_t& value) {
    if (text.empty()) {
        return false;
    }
    uint64_t result = 0;
    for (wchar_t c : text) {
        if (c < L'0' || c > L'9') {
            return false;
        }
        result = result * 10 + static_cast<uint64_t>(c - L'0');
        if (result > maxValue) {
            return false;
        }
    }
    value = result;
    return true;
}

}  // namespace

AppSettings NormalizeSettings(AppSettings settings, const CpuTopology& topology) {
    const AffinitySelection requested = settings.affinity;
    settings.affinity = topology.Intersect(settings.affinity);
    if (settings.affinity.empty()) {
        if (!requested.empty()) {
            // Fail closed: if none of the requested CPUs remain, do not silently turn the
            // selection into unrestricted affinity. Applying the retained selection will report
            // an error instead of running the process without its saved restriction.
            settings.affinity = requested;
        }
    } else if (topology.CoversAll(settings.affinity)) {
        settings.affinity.clear();
    }
    if (settings.maxThreads > kMaxAllowedThreadLimit) {
        settings.maxThreads = 0;
    }
    return settings;
}

std::wstring SerializeSettings(const AppSettings& settings) {
    const AffinitySelection normalized = NormalizeSelection(settings.affinity);
    if (normalized.empty() && settings.maxThreads == 0) {
        return std::wstring();
    }

    std::wstring result = L"v=1;";
    if (!normalized.empty()) {
        result += L"affinity=" + SerializeSelection(normalized) + L";";
    }
    if (settings.maxThreads != 0) {
        result += L"threads=" + std::to_wstring(settings.maxThreads) + L";";
    }
    return result;
}

std::optional<AppSettings> ParseSettings(const std::wstring& raw) {
    AppSettings settings;
    if (Trim(raw).empty()) {
        return settings;
    }

    // Split the outer key=value tokens first. Affinity is the one value that may itself contain
    // semicolon-separated group:mask entries; those continuation tokens are consumed below.
    std::vector<std::wstring> tokens;
    size_t pos = 0;
    while (pos <= raw.size()) {
        size_t end = raw.find(L';', pos);
        if (end == std::wstring::npos) {
            end = raw.size();
        }
        tokens.push_back(Trim(std::wstring_view(raw).substr(pos, end - pos)));
        if (end == raw.size()) {
            break;
        }
        pos = end + 1;
    }

    for (size_t i = 0; i < tokens.size(); ++i) {
        const std::wstring& token = tokens[i];
        if (token.empty()) {
            continue;
        }
        const size_t eq = token.find(L'=');
        if (eq == std::wstring::npos) {
            return std::nullopt;
        }
        const std::wstring key = Trim(std::wstring_view(token).substr(0, eq));
        std::wstring value = Trim(std::wstring_view(token).substr(eq + 1));

        if (_wcsicmp(key.c_str(), L"v") == 0) {
            if (value != L"1") {
                return std::nullopt;
            }
        } else if (_wcsicmp(key.c_str(), L"affinity") == 0) {
            // A serialized multi-group value looks like:
            //   affinity=0:FF;1:03;threads=4;
            // Consume only following tokens without '='; a following key=value token starts the
            // next outer setting and must be left for the main loop.
            while (i + 1 < tokens.size()) {
                const std::wstring& next = tokens[i + 1];
                if (next.empty()) {
                    ++i;
                    continue;
                }
                if (next.find(L'=') != std::wstring::npos) {
                    break;
                }
                value += L";" + next;
                ++i;
            }
            const auto parsed = ParseSelection(value);
            if (!parsed.has_value()) {
                return std::nullopt;
            }
            settings.affinity = NormalizeSelection(*parsed);
        } else if (_wcsicmp(key.c_str(), L"threads") == 0) {
            uint64_t threads = 0;
            if (!ParseUnsigned(value, kMaxAllowedThreadLimit, threads)) {
                return std::nullopt;
            }
            settings.maxThreads = static_cast<uint32_t>(threads);
        }
    }

    return settings;
}

SettingsStore::SettingsStore(std::wstring subKey) : subKey_(std::move(subKey)) {}

bool SettingsStore::Load(const std::wstring& exePath, const CpuTopology& topology, AppSettings& settings,
                         std::wstring* error) const {
    std::wstring raw;
    std::wstring readError;
    if (!reg::GetString(HKEY_CURRENT_USER, subKey_, exePath.c_str(), raw, &readError)) {
        if (!readError.empty()) {
            if (error != nullptr) {
                *error = readError;
            }
            // Do not overwrite the caller's last known good settings on an I/O error.
            return false;
        }
        settings = AppSettings{};
        return true;  // Missing value: default settings.
    }

    const auto parsed = ParseSettings(raw);
    if (!parsed.has_value()) {
        settings = AppSettings{};
        return true;  // Malformed value: treat as default rather than breaking the property page.
    }
    settings = NormalizeSettings(*parsed, topology);
    return true;
}

bool SettingsStore::Save(const std::wstring& exePath, const AppSettings& settings, const CpuTopology& topology,
                         std::wstring* error) const {
    const AppSettings normalized = NormalizeSettings(settings, topology);
    const std::wstring raw = SerializeSettings(normalized);
    if (raw.empty()) {
        if (!reg::DeleteValue(HKEY_CURRENT_USER, subKey_, exePath.c_str())) {
            if (error != nullptr) {
                *error = L"Не удалось удалить параметры приложения из реестра.";
            }
            return false;
        }
        return true;
    }
    return reg::SetString(HKEY_CURRENT_USER, subKey_, exePath.c_str(), raw, error);
}

}  // namespace da
