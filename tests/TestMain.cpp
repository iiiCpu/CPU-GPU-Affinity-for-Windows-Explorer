// Unit tests for the pure/core parts of DeviceAffinity and a small console entry point.
// Build: see CMakeLists.txt. Run: device_affinity_tests.exe [--filter <substring>]

#include "Affinity.h"
#include "Capabilities.h"
#include "Console.h"
#include "CpuTopology.h"
#include "EnvBlock.h"
#include "Gpu.h"
#include "GpuPreferences.h"
#include "LaunchOptions.h"
#include "Localization.h"
#include "LocalizationData.h"
#include "PathUtil.h"
#include "PreviewOptions.h"
#include "Registry.h"
#include "Settings.h"
#include "StringUtil.h"
#include "Types.h"

#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <intrin.h>
#include <string>
#include <vector>

namespace {

using namespace da;

int g_checks = 0;
int g_failures = 0;
std::wstring g_currentTest;
std::wstring g_filter;

std::wstring Format(const wchar_t* format, ...) {
    wchar_t buffer[2048]{};
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(buffer, _TRUNCATE, format, args);
    va_end(args);
    return buffer;
}

void ReportFailure(int line, const std::wstring& message) {
    ++g_failures;
    WriteStandardError(Format(L"FAIL [%s] line %d: %s\n", g_currentTest.c_str(), line, message.c_str()));
}

void Check(bool condition, int line, const wchar_t* expression) {
    ++g_checks;
    if (!condition) {
        ReportFailure(line, expression);
    }
}

void CheckEqStr(int line, const wchar_t* expression, const std::wstring& actual, const std::wstring& expected) {
    ++g_checks;
    if (actual != expected) {
        ReportFailure(line, Format(L"%s\n    actual:   [%s]\n    expected: [%s]", expression, actual.c_str(),
                                   expected.c_str()));
    }
}

void CheckEqInt(int line, const wchar_t* expression, long long actual, long long expected) {
    ++g_checks;
    if (actual != expected) {
        ReportFailure(line, Format(L"%s\n    actual:   %lld\n    expected: %lld", expression, actual, expected));
    }
}

#define CHECK(cond) Check((cond), __LINE__, L#cond)
#define CHECK_EQ_STR(actual, expected) CheckEqStr(__LINE__, L#actual, (actual), (expected))
#define CHECK_EQ_INT(actual, expected) \
    CheckEqInt(__LINE__, L#actual, static_cast<long long>(actual), static_cast<long long>(expected))

struct TestCase {
    const wchar_t* name;
    void (*run)();
};

std::vector<TestCase>& Tests() {
    static std::vector<TestCase> tests;
    return tests;
}

struct RegisterTest {
    RegisterTest(const wchar_t* name, void (*run)()) { Tests().push_back(TestCase{name, run}); }
};

#define TEST(name)                                     \
    void name();                                       \
    const RegisterTest register_##name(L#name, &name); \
    void name()

// ---------------------------------------------------------------------------------------------

TEST(Affinity_ParseAndSerialize) {
    const auto empty = ParseSelection(L"");
    CHECK(empty.has_value());
    CHECK(empty->empty());

    const auto spaces = ParseSelection(L"   ");
    CHECK(spaces.has_value() && spaces->empty());

    const auto single = ParseSelection(L"0:000000000000FFFF");
    CHECK(single.has_value());
    CHECK_EQ_INT(single->size(), 1);
    if (single && !single->empty()) {
        CHECK_EQ_INT((*single)[0].group, 0);
        CHECK_EQ_INT((*single)[0].mask, 0xFFFF);
    }

    const AffinitySelection merged = NormalizeSelection(AffinitySelection{{1, 3}, {0, 0x10}, {0, 0x0F}, {2, 0}});
    CHECK_EQ_STR(SerializeSelection(merged), L"0:000000000000001F;1:0000000000000003");

    const auto parsedMerged = ParseSelection(L" 0:ff , 2:1 ; 0:1 ");
    CHECK(parsedMerged.has_value());
    if (parsedMerged) {
        CHECK_EQ_STR(SerializeSelection(*parsedMerged), L"0:00000000000000FF;2:0000000000000001");
    }

    const auto allBits = ParseSelection(L"0:FFFFFFFFFFFFFFFF");
    CHECK(allBits.has_value());
    if (allBits && allBits->size() == 1) {
        CHECK_EQ_STR(SerializeSelection(*allBits), L"0:FFFFFFFFFFFFFFFF");
    }

    const auto multiGroup = ParseSelection(L"0:00000000000000FF;1:00000000000000FF");
    CHECK(multiGroup.has_value() && multiGroup->size() == 2);

    CHECK(!ParseSelection(L"0:").has_value());
    CHECK(!ParseSelection(L":FF").has_value());
    CHECK(!ParseSelection(L"0:GG").has_value());
    CHECK(!ParseSelection(L"70000:1").has_value());
    CHECK(!ParseSelection(L"0:12345678901234567").has_value());
    CHECK(!ParseSelection(L"0:1:2").has_value());
    CHECK(!ParseSelection(L"0x1:FF").has_value());
    CHECK(!ParseSelection(L"garbage").has_value());
}

TEST(Settings_ParseAndSerialize) {
    CHECK_EQ_STR(SerializeSettings(AppSettings{}), L"");
    CHECK_EQ_STR(SerializeSettings(AppSettings{{{0, 0xFF}}, 4}), L"v=1;affinity=0:00000000000000FF;threads=4;");
    CHECK_EQ_STR(SerializeSettings(AppSettings{{{0, 0x3}}, 0}), L"v=1;affinity=0:0000000000000003;");
    CHECK_EQ_STR(SerializeSettings(AppSettings{{}, 2}), L"v=1;threads=2;");

    const auto parsed = ParseSettings(L"v=1;affinity=0:00000000000000FF;threads=4;");
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK_EQ_INT(parsed->maxThreads, 4);
        CHECK_EQ_STR(SerializeSettings(*parsed), L"v=1;affinity=0:00000000000000FF;threads=4;");
    }

    const auto noTrailing = ParseSettings(L"v=1;threads=2");
    CHECK(noTrailing.has_value());
    if (noTrailing) {
        CHECK_EQ_INT(noTrailing->maxThreads, 2);
        CHECK(noTrailing->affinity.empty());
    }

    const auto withUnknown = ParseSettings(L"v=1;future=value;threads=7;");
    CHECK(withUnknown.has_value());
    if (withUnknown) {
        CHECK_EQ_INT(withUnknown->maxThreads, 7);
    }

    const auto empty = ParseSettings(L"");
    CHECK(empty.has_value() && empty->IsDefault());

    CHECK(!ParseSettings(L"v=2;threads=2").has_value());
    CHECK(!ParseSettings(L"threads=abc").has_value());
    CHECK(!ParseSettings(L"threads=5000").has_value());
    CHECK(!ParseSettings(L"garbage").has_value());
    CHECK(!ParseSettings(L"affinity=broken").has_value());
}

TEST(Regression_SettingsMultiGroupRoundTrip) {
    // Regression: SerializeSettings and ParseSettings must accept each other's output.
    const AppSettings input{{{0, 0x0F}, {1, 0x03}}, 4};
    const std::wstring raw = SerializeSettings(input);
    const auto parsed = ParseSettings(raw);
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK_EQ_INT(parsed->affinity.size(), 2);
        CHECK_EQ_INT(parsed->maxThreads, 4);
        CHECK_EQ_STR(SerializeSettings(*parsed), raw);
    }
}

TEST(Regression_NormalizeSettingsDoesNotFailOpen) {
    // Regression: a selection that no longer intersects the topology must not silently become
    // unrestricted affinity.
    CpuTopology topology;
    topology.groups = {{0, 1}};
    const AppSettings normalized = NormalizeSettings(AppSettings{{{1, 1}}, 0}, topology);
    CHECK(!normalized.IsDefault());
}

TEST(Settings_NormalizeAndStore) {
    const CpuTopology topology = DetectCpuTopology();
    CHECK(topology.LogicalCpuCount() > 1);
    const AffinitySelection all = topology.groups;
    CHECK(NormalizeSettings(AppSettings{all, 0}, topology).IsDefault());
    CHECK(!NormalizeSettings(AppSettings{{{0, 1}}, 0}, topology).IsDefault());

    // Bits outside the active topology are dropped.
    const AppSettings outside = NormalizeSettings(AppSettings{{{60, 0xFF}, {0, 1}}, 0}, topology);
    CHECK_EQ_INT(outside.affinity.size(), 1);

    CHECK_EQ_INT(NormalizeSettings(AppSettings{{}, kMaxAllowedThreadLimit}, topology).maxThreads,
                 kMaxAllowedThreadLimit);
    CHECK_EQ_INT(NormalizeSettings(AppSettings{{}, kMaxAllowedThreadLimit + 1}, topology).maxThreads, 0);

    const std::wstring subKey = L"Software\\DeviceAffinity\\Tests\\" + std::to_wstring(GetCurrentProcessId()) + L"_settings";
    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
    const SettingsStore store(subKey);
    const std::wstring exePath = L"C:\\Test Folder\\app.exe";

    AppSettings loaded;
    CHECK(store.Load(exePath, topology, loaded));
    CHECK(loaded.IsDefault());

    AppSettings toSave{{{0, 0x5}}, 3};
    std::wstring error;
    CHECK(store.Save(exePath, toSave, topology, &error));
    std::wstring raw;
    CHECK(reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK_EQ_STR(raw, L"v=1;affinity=0:0000000000000005;threads=3;");

    CHECK(store.Load(exePath, topology, loaded));
    CHECK_EQ_INT(loaded.maxThreads, 3);
    CHECK_EQ_STR(SerializeSelection(loaded.affinity), L"0:0000000000000005");
    // Value names are case-insensitive in the registry.
    AppSettings loadedLower;
    CHECK(store.Load(L"c:\\test folder\\APP.EXE", topology, loadedLower));
    CHECK_EQ_INT(loadedLower.maxThreads, 3);

    // Saving defaults removes the value entirely.
    CHECK(store.Save(exePath, AppSettings{}, topology, &error));
    CHECK(!reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK(reg::KeyExists(HKEY_CURRENT_USER, subKey));

    // Malformed stored data is treated as default.
    CHECK(reg::SetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), L"garbage"));
    CHECK(store.Load(exePath, topology, loaded));
    CHECK(loaded.IsDefault());

    // Saving everything (full mask) is normalized to default and deletes the value.
    CHECK(reg::SetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), L"v=1;threads=2;"));
    CHECK(store.Save(exePath, AppSettings{topology.groups, 0}, topology, &error));
    CHECK(!reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));

    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
    CHECK(!reg::KeyExists(HKEY_CURRENT_USER, subKey));
}

TEST(Regression_SettingsLoadFailurePreservesOutput) {
    // Regression: a registry read/type error must not replace the caller's settings with defaults.
    const std::wstring subKey =
        L"Software\\DeviceAffinity\\Tests\\" + std::to_wstring(GetCurrentProcessId()) + L"_load_failure";
    const std::wstring exePath = L"C:\\Test Folder\\load-failure.exe";
    reg::DeleteTree(HKEY_CURRENT_USER, subKey);

    HKEY key = nullptr;
    const LONG created = RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0, KEY_SET_VALUE,
                                         nullptr, &key, nullptr);
    CHECK_EQ_INT(created, ERROR_SUCCESS);
    if (created != ERROR_SUCCESS) {
        return;
    }
    const DWORD wrongType = 123;
    const LONG wrote = RegSetValueExW(key, exePath.c_str(), 0, REG_DWORD,
                                      reinterpret_cast<const BYTE*>(&wrongType), sizeof(wrongType));
    RegCloseKey(key);
    CHECK_EQ_INT(wrote, ERROR_SUCCESS);
    if (wrote != ERROR_SUCCESS) {
        reg::DeleteTree(HKEY_CURRENT_USER, subKey);
        return;
    }

    AppSettings loaded{{{0, 1}}, 7};
    const AppSettings before = loaded;
    std::wstring error;
    CHECK(!SettingsStore(subKey).Load(exePath, CpuTopology{}, loaded, &error));
    CHECK(!error.empty());
    CHECK_EQ_INT(loaded.affinity.size(), before.affinity.size());
    CHECK_EQ_INT(loaded.maxThreads, before.maxThreads);

    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
}

TEST(Regression_RegistryDeleteInvalidHandle) {
    // Regression: only a missing key/value is a successful deletion. An invalid root handle must
    // report an error rather than being treated as success.
    const HKEY invalidRoot = reinterpret_cast<HKEY>(static_cast<ULONG_PTR>(1));
    CHECK(!reg::DeleteValue(invalidRoot, L"Software\\DeviceAffinity\\Tests", L"value"));
}

TEST(GpuPreferences_Parse) {
    CHECK(ParseGpuPreferenceValue(L"").kind == GpuChoiceKind::Default);
    CHECK(ParseGpuPreferenceValue(L"GpuPreference=0;").kind == GpuChoiceKind::Default);
    CHECK(ParseGpuPreferenceValue(L"GpuPreference=1;").kind == GpuChoiceKind::PowerSaving);
    CHECK(ParseGpuPreferenceValue(L"GpuPreference=2;").kind == GpuChoiceKind::HighPerformance);
    CHECK(ParseGpuPreferenceValue(L"AutoHDREnable=1;GpuPreference=2;").kind == GpuChoiceKind::HighPerformance);

    const GpuChoice specific =
        ParseGpuPreferenceValue(L"SpecificAdapter=10de&2206&00001358;GpuPreference=1073741824;");
    CHECK(specific.kind == GpuChoiceKind::Specific);
    CHECK_EQ_STR(specific.adapterId, L"10DE&2206&00001358");

    // SpecificAdapter without the specific flag is ignored.
    CHECK(ParseGpuPreferenceValue(L"SpecificAdapter=10DE&2206&00001358;GpuPreference=2;").kind ==
          GpuChoiceKind::HighPerformance);
    CHECK(ParseGpuPreferenceValue(L"GpuPreference=1073741824;").kind == GpuChoiceKind::Default);
}

TEST(GpuPreferences_Merge) {
    bool shouldDelete = false;

    std::wstring merged =
        MergeGpuPreferenceValue(L"AutoHDREnable=1;GpuPreference=1;", GpuChoice{GpuChoiceKind::HighPerformance, L""},
                                shouldDelete);
    CHECK_EQ_STR(merged, L"AutoHDREnable=1;GpuPreference=2;");
    CHECK(!shouldDelete);

    merged = MergeGpuPreferenceValue(L"AutoHDREnable=1;GpuPreference=2;", GpuChoice{}, shouldDelete);
    CHECK_EQ_STR(merged, L"AutoHDREnable=1;");
    CHECK(!shouldDelete);

    merged = MergeGpuPreferenceValue(L"GpuPreference=1;", GpuChoice{}, shouldDelete);
    CHECK(shouldDelete);
    CHECK_EQ_STR(merged, L"");

    merged = MergeGpuPreferenceValue(L"", GpuChoice{}, shouldDelete);
    CHECK(shouldDelete);

    merged = MergeGpuPreferenceValue(L"", GpuChoice{GpuChoiceKind::PowerSaving, L""}, shouldDelete);
    CHECK_EQ_STR(merged, L"GpuPreference=1;");
    CHECK(!shouldDelete);

    merged = MergeGpuPreferenceValue(
        L"SpecificAdapter=10DE&2206&00001358;GpuPreference=1073741824;AutoHDREnable=1;",
        GpuChoice{GpuChoiceKind::Specific, L"1002&164e&0000d000"}, shouldDelete);
    CHECK_EQ_STR(merged, L"AutoHDREnable=1;SpecificAdapter=1002&164E&0000D000;GpuPreference=1073741824;");
    CHECK(!shouldDelete);

    merged = MergeGpuPreferenceValue(L"SpecificAdapter=10DE&2206&00001358;GpuPreference=1073741824;",
                                     GpuChoice{GpuChoiceKind::PowerSaving, L""}, shouldDelete);
    CHECK_EQ_STR(merged, L"GpuPreference=1;");

    // Around-trip of every parsed value.
    CHECK(ParseGpuPreferenceValue(merged).kind == GpuChoiceKind::PowerSaving);
}

TEST(GpuPreferences_RegistryRoundTrip) {
    const std::wstring subKey =
        L"Software\\DeviceAffinity\\Tests\\" + std::to_wstring(GetCurrentProcessId()) + L"_gpu";
    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
    const std::wstring exePath = L"C:\\Test Folder\\gpu app.exe";

    // Existing unrelated tokens must survive a whole write cycle.
    CHECK(reg::SetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), L"AutoHDREnable=1;GpuPreference=1;"));
    CHECK(WriteGpuPreference(exePath, GpuChoice{GpuChoiceKind::HighPerformance, L""}, nullptr, subKey));

    std::wstring raw;
    CHECK(reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK_EQ_STR(raw, L"AutoHDREnable=1;GpuPreference=2;");
    CHECK(ReadGpuPreference(exePath, subKey).kind == GpuChoiceKind::HighPerformance);

    const std::wstring adapter = L"10DE&2206&00001358";
    CHECK(WriteGpuPreference(exePath, GpuChoice{GpuChoiceKind::Specific, adapter}, nullptr, subKey));
    CHECK(reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK_EQ_STR(raw, L"AutoHDREnable=1;SpecificAdapter=10DE&2206&00001358;GpuPreference=1073741824;");
    const GpuChoice specific = ReadGpuPreference(exePath, subKey);
    CHECK(specific.kind == GpuChoiceKind::Specific);
    CHECK_EQ_STR(specific.adapterId, adapter);

    // Default removes the GPU tokens but keeps unrelated ones.
    CHECK(WriteGpuPreference(exePath, GpuChoice{}, nullptr, subKey));
    CHECK(reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK_EQ_STR(raw, L"AutoHDREnable=1;");

    // Default with no remaining tokens deletes the registry value.
    CHECK(reg::SetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), L"GpuPreference=1;"));
    CHECK(WriteGpuPreference(exePath, GpuChoice{}, nullptr, subKey));
    CHECK(!reg::GetString(HKEY_CURRENT_USER, subKey, exePath.c_str(), raw));
    CHECK(ReadGpuPreference(exePath, subKey).kind == GpuChoiceKind::Default);

    // Writing default for a missing value is a no-op success.
    CHECK(WriteGpuPreference(L"C:\\missing.exe", GpuChoice{}, nullptr, subKey));
    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
}

TEST(Regression_GpuReadFailureIsNotDefault) {
    const std::wstring subKey =
        L"Software\\DeviceAffinity\\Tests\\" + std::to_wstring(GetCurrentProcessId()) + L"_gpu_read_failure";
    const std::wstring exePath = L"C:\\Test Folder\\gpu-read-failure.exe";
    reg::DeleteTree(HKEY_CURRENT_USER, subKey);

    GpuChoice choice{GpuChoiceKind::HighPerformance, L""};
    std::wstring error;
    // A missing key/value is a valid default, not an I/O failure.
    CHECK(TryReadGpuPreference(exePath, choice, &error, subKey));
    CHECK(choice.kind == GpuChoiceKind::Default);
    CHECK(error.empty());

    HKEY key = nullptr;
    const LONG created = RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, 0, KEY_SET_VALUE,
                                        nullptr, &key, nullptr);
    CHECK_EQ_INT(created, ERROR_SUCCESS);
    if (created != ERROR_SUCCESS) {
        return;
    }
    const DWORD wrongType = 123;
    const LONG wrote = RegSetValueExW(key, exePath.c_str(), 0, REG_DWORD,
                                      reinterpret_cast<const BYTE*>(&wrongType), sizeof(wrongType));
    RegCloseKey(key);
    CHECK_EQ_INT(wrote, ERROR_SUCCESS);
    if (wrote != ERROR_SUCCESS) {
        reg::DeleteTree(HKEY_CURRENT_USER, subKey);
        return;
    }

    choice = GpuChoice{GpuChoiceKind::PowerSaving, L""};
    CHECK(!TryReadGpuPreference(exePath, choice, &error, subKey));
    CHECK(!error.empty());
    // The caller's last known value must remain untouched on failure.
    CHECK(choice.kind == GpuChoiceKind::PowerSaving);

    reg::DeleteTree(HKEY_CURRENT_USER, subKey);
}

TEST(Capabilities_Gating) {
    auto inputs = [](uint32_t build, size_t cpus, size_t gpus) {
        CapabilityInputs value;
        value.os = OsVersion{10, 0, build};
        value.logicalCpuCount = cpus;
        value.gpuCount = gpus;
        value.threadHookSupported = true;
        value.specificGpuOptionAllowed = true;
        return value;
    };

    // Modern Windows 10 with several CPUs and GPUs: no specific adapter before 22H2.
    FeatureAvailability f = EvaluateAvailability(inputs(19045, 16, 2));
    CHECK(f.cpuAffinity && f.threadLimit && f.gpuPreference && !f.specificGpu && f.Any());

    // Windows 11 22H2 adds the specific adapter option.
    f = EvaluateAvailability(inputs(22621, 16, 2));
    CHECK(f.cpuAffinity && f.threadLimit && f.gpuPreference && f.specificGpu);

    f = EvaluateAvailability(inputs(22631, 16, 2));
    CHECK(f.specificGpu);

    // Single GPU: GPU section is hidden.
    f = EvaluateAvailability(inputs(22631, 16, 1));
    CHECK(f.cpuAffinity && f.threadLimit && !f.gpuPreference && !f.specificGpu && f.Any());

    // Single logical CPU: CPU and thread sections are hidden.
    f = EvaluateAvailability(inputs(22631, 1, 2));
    CHECK(!f.cpuAffinity && !f.threadLimit && f.gpuPreference && f.specificGpu && f.Any());

    // Nothing applicable: page must be hidden.
    f = EvaluateAvailability(inputs(22631, 1, 1));
    CHECK(!f.Any());

    // Hook not supported (for example ARM64): only the thread limit disappears.
    CapabilityInputs noHook = inputs(22631, 8, 1);
    noHook.threadHookSupported = false;
    f = EvaluateAvailability(noHook);
    CHECK(f.cpuAffinity && !f.threadLimit && !f.gpuPreference && f.Any());

    // The OS disables the specific GPU option in GraphicsSettings.
    CapabilityInputs noSpecific = inputs(22631, 8, 2);
    noSpecific.specificGpuOptionAllowed = false;
    f = EvaluateAvailability(noSpecific);
    CHECK(f.gpuPreference && !f.specificGpu);

    // Windows 10 1803 is the GPU preference threshold (build 17134).
    CHECK(!EvaluateAvailability(inputs(17133, 8, 2)).gpuPreference);
    CHECK(EvaluateAvailability(inputs(17134, 8, 2)).gpuPreference);

    // Windows 7 SP1: CPU features work, modern GPU preferences and specific adapter do not.
    CapabilityInputs win7 = inputs(7601, 8, 2);
    win7.os = OsVersion{6, 1, 7601};
    f = EvaluateAvailability(win7);
    CHECK(f.cpuAffinity && f.threadLimit && !f.gpuPreference && !f.specificGpu && f.Any());

    // Pre-Windows 7 is unsupported entirely.
    CapabilityInputs vista = inputs(6002, 8, 2);
    vista.os = OsVersion{6, 0, 6002};
    CHECK(!EvaluateAvailability(vista).Any());

    // Zero CPUs or GPUs never enables anything.
    CHECK(!EvaluateAvailability(inputs(22631, 0, 2)).cpuAffinity);
    CHECK(!EvaluateAvailability(inputs(22631, 8, 0)).gpuPreference);
}

TEST(PathAndString_Utilities) {
    CHECK(HasExeExtension(L"C:\\Windows\\notepad.exe"));
    CHECK(HasExeExtension(L"app.EXE"));
    CHECK(!HasExeExtension(L"app.exe.txt"));
    CHECK(!HasExeExtension(L"folder.exe\\file"));
    CHECK(!HasExeExtension(L"app"));
    CHECK_EQ_STR(ParentDirectory(L"C:\\Windows\\notepad.exe"), L"C:\\Windows");
    CHECK_EQ_STR(ParentDirectory(L"C:\\a.exe"), L"C:\\");
    CHECK_EQ_STR(ParentDirectory(L"a.exe"), L"");
    CHECK_EQ_STR(FileNamePart(L"C:\\Windows\\notepad.exe"), L"notepad.exe");
    CHECK_EQ_STR(JoinPath(L"C:\\dir", L"file.exe"), L"C:\\dir\\file.exe");
    CHECK_EQ_STR(JoinPath(L"C:\\dir\\", L"file.exe"), L"C:\\dir\\file.exe");
    CHECK(PathsEqual(L"C:\\A\\b.exe", L"c:\\a\\B.EXE"));
    CHECK(!PathsEqual(L"C:\\A\\b.exe", L"C:\\A\\c.exe"));

    CHECK_EQ_STR(QuoteArgument(L"simple"), L"simple");
    CHECK_EQ_STR(QuoteArgument(L""), L"\"\"");
    CHECK_EQ_STR(QuoteArgument(L"C:\\Program Files\\app.exe"), L"\"C:\\Program Files\\app.exe\"");
    CHECK_EQ_STR(QuoteArgument(L"a\"b"), L"\"a\\\"b\"");
    CHECK_EQ_STR(QuoteArgument(L"a\\b"), L"a\\b");
    CHECK_EQ_STR(QuoteArgument(L"C:\\dir with space\\"), L"\"C:\\dir with space\\\\\"");
    CHECK_EQ_STR(BuildCommandLine(L"C:\\Program Files\\a.exe", L"--x \"y z\""),
                 L"\"C:\\Program Files\\a.exe\" --x \"y z\"");
    CHECK_EQ_STR(BuildCommandLine(L"C:\\a.exe", L""), L"C:\\a.exe");

    uint32_t value = 0;
    CHECK(ParseUInt32(L" 42 ", value) && value == 42);
    CHECK(!ParseUInt32(L"", value));
    CHECK(!ParseUInt32(L"-1", value));
    CHECK(!ParseUInt32(L"12a", value));
    CHECK(!ParseUInt32(L"99999999999999", value));
}

TEST(EnvBlock_Build) {
    const std::vector<std::wstring> base = {
        L"PATH=C:\\Windows",
        L"DEVICE_AFFINITY_THREAD_LIMIT=9",
        L"Zeta=last",
        L"alpha=first",
        L"=C:=C:\\work",
    };
    const std::vector<wchar_t> block =
        BuildEnvironmentBlock(base, {kThreadLimitEnvVar}, {{kThreadLimitEnvVar, L"4"}, {L"NewVar", L"x"}});

    std::wstring value;
    CHECK(FindEnvironmentEntry(block, kThreadLimitEnvVar, value));
    CHECK_EQ_STR(value, L"4");
    CHECK(FindEnvironmentEntry(block, L"ALPHA", value));
    CHECK_EQ_STR(value, L"first");
    CHECK(FindEnvironmentEntry(block, L"Zeta", value));
    CHECK_EQ_STR(value, L"last");
    CHECK(FindEnvironmentEntry(block, L"NewVar", value));
    CHECK_EQ_STR(value, L"x");
    CHECK(FindEnvironmentEntry(block, L"PATH", value));
    CHECK_EQ_STR(value, L"C:\\Windows");

    // Block ends with two nulls and contains exactly 6 entries.
    CHECK(block.size() >= 2);
    CHECK(block[block.size() - 1] == L'\0');
    CHECK(block[block.size() - 2] == L'\0');
    size_t entryCount = 0;
    for (size_t i = 0; i + 1 < block.size(); ++i) {
        if (block[i] == L'\0') {
            ++entryCount;
        }
    }
    CHECK_EQ_INT(entryCount, 6);

    // Entries are sorted case-insensitively by name: alpha, DEVICE_AFFINITY_THREAD_LIMIT, NewVar, PATH, Zeta.
    std::vector<std::wstring> names;
    const wchar_t* current = block.data();
    while (*current != L'\0') {
        const std::wstring entry(current);
        current += entry.size() + 1;
        const size_t eq = entry.find(L'=');
        names.push_back(eq == std::wstring::npos ? entry : entry.substr(0, eq));
    }
    CHECK_EQ_INT(names.size(), 6);
    if (names.size() == 6) {
        // The per-drive "=C:" entry has an empty name and sorts first, like in the system block.
        CHECK(names[0].empty());
        CHECK(EqualsNoCase(names[1], L"alpha"));
        CHECK(EqualsNoCase(names[2], kThreadLimitEnvVar));
        CHECK(EqualsNoCase(names[3], L"NewVar"));
        CHECK(EqualsNoCase(names[4], L"PATH"));
        CHECK(EqualsNoCase(names[5], L"Zeta"));
    }

    // Without a limit the variable is simply absent.
    const std::vector<wchar_t> noLimit = BuildEnvironmentBlock(base, {kThreadLimitEnvVar}, {});
    CHECK(!FindEnvironmentEntry(noLimit, kThreadLimitEnvVar, value));

    // Production helper picks up the current environment.
    const std::vector<wchar_t> productionBlock = BuildChildEnvironmentBlock(3);
    CHECK(FindEnvironmentEntry(productionBlock, kThreadLimitEnvVar, value));
    CHECK_EQ_STR(value, L"3");

    const std::wstring readyName = L"Local\\DeviceAffinityHookReady_Test";
    const std::vector<wchar_t> readyBlock = BuildChildEnvironmentBlock(3, readyName);
    CHECK(FindEnvironmentEntry(readyBlock, kHookReadyEventEnvVar, value));
    CHECK_EQ_STR(value, readyName);
    const std::vector<wchar_t> noControlBlock = BuildChildEnvironmentBlock(0);
    CHECK(!FindEnvironmentEntry(noControlBlock, kThreadLimitEnvVar, value));
    CHECK(!FindEnvironmentEntry(noControlBlock, kHookReadyEventEnvVar, value));
}

TEST(PreviewArguments_Parse) {
    PreviewOptions options;
    std::wstring error;
    const wchar_t* valid[] = {L"preview.exe", L"--cpu-demo", L"hybrid", L"C:\\Apps\\app.exe"};
    CHECK(ParsePreviewArguments(4, valid, true, options, error));
    CHECK_EQ_STR(options.cpuDemo, L"hybrid");
    CHECK_EQ_STR(options.exePath, L"C:\\Apps\\app.exe");
    CHECK(!options.help);

    const wchar_t* equals[] = {L"preview.exe", L"--cpu-demo=dual"};
    CHECK(ParsePreviewArguments(2, equals, true, options, error));
    CHECK_EQ_STR(options.cpuDemo, L"dual");

    const wchar_t* missing[] = {L"preview.exe", L"--cpu-demo"};
    CHECK(!ParsePreviewArguments(2, missing, true, options, error));
    CHECK(!error.empty());

    const wchar_t* unknown[] = {L"preview.exe", L"--unknown"};
    CHECK(!ParsePreviewArguments(2, unknown, true, options, error));
    CHECK(!error.empty());

    const wchar_t* extra[] = {L"preview.exe", L"one.exe", L"two.exe"};
    CHECK(!ParsePreviewArguments(3, extra, true, options, error));
    CHECK(!error.empty());

    const wchar_t* releaseDemo[] = {L"preview.exe", L"--cpu-demo=hybrid"};
    CHECK(!ParsePreviewArguments(2, releaseDemo, false, options, error));
    CHECK(!error.empty());

    const wchar_t* help[] = {L"preview.exe", L"--help"};
    CHECK(ParsePreviewArguments(2, help, true, options, error));
    CHECK(options.help);
}

TEST(LauncherArguments_Parse) {
    LauncherInvocation invocation;
    bool help = false;
    std::wstring error;

    CHECK(ParseLauncherArguments(L"\"C:\\dist\\launcher.exe\" \"C:\\Program Files\\app.exe\" --x \"y z\"", invocation,
                                 help, &error));
    CHECK(!help);
    CHECK(!invocation.wait);
    CHECK(!invocation.quiet);
    CHECK_EQ_STR(invocation.targetPath, L"C:\\Program Files\\app.exe");
    CHECK_EQ_STR(invocation.extraArguments, L"--x \"y z\"");

    CHECK(ParseLauncherArguments(L"launcher.exe --wait --quiet app.exe", invocation, help, &error));
    CHECK(invocation.wait && invocation.quiet);
    CHECK_EQ_STR(invocation.targetPath, L"app.exe");
    CHECK_EQ_STR(invocation.extraArguments, L"");

    CHECK(ParseLauncherArguments(L"launcher.exe -- app.exe -a", invocation, help, &error));
    CHECK_EQ_STR(invocation.targetPath, L"app.exe");
    CHECK_EQ_STR(invocation.extraArguments, L"-a");

    CHECK(ParseLauncherArguments(
        L"launcher.exe --working-directory \"C:\\Work Dir\" --show-command 2 -- app.exe -a", invocation, help,
        &error));
    CHECK(invocation.hasWorkingDirectory);
    CHECK_EQ_STR(invocation.workingDirectory, L"C:\\Work Dir");
    CHECK(invocation.hasShowCommand);
    CHECK_EQ_INT(invocation.showCommand, SW_SHOWMINIMIZED);
    CHECK_EQ_STR(invocation.targetPath, L"app.exe");
    CHECK_EQ_STR(invocation.extraArguments, L"-a");

    CHECK(ParseLauncherArguments(L"launcher.exe --help", invocation, help, &error));
    CHECK(help);

    CHECK(!ParseLauncherArguments(L"launcher.exe", invocation, help, &error));
    CHECK(!error.empty());
    CHECK(!ParseLauncherArguments(L"launcher.exe --bogus app.exe", invocation, help, &error));

    // A parse error after --quiet must retain the flag so the caller does not show an error window.
    CHECK(!ParseLauncherArguments(L"launcher.exe --quiet", invocation, help, &error));
    CHECK(invocation.quiet);
    CHECK(!error.empty());

    CHECK_EQ_STR(GetRawArgumentTail(L"\"C:\\dist\\launcher.exe\" --wait \"C:\\a b\\app.exe\" --x"), L"--wait \"C:\\a b\\app.exe\" --x");

    // Resolve a real .exe path (the test executable itself).
    const std::wstring self = GetModuleFilePath(nullptr);
    LauncherInvocation selfInvocation;
    selfInvocation.targetPath = self;
    selfInvocation.extraArguments = L"--threads 3";
    ResolvedTarget target;
    CHECK(ResolveTargetPath(selfInvocation, target, &error));
    CHECK(PathsEqual(target.exePath, self));
    CHECK_EQ_STR(target.arguments, L"--threads 3");
    CHECK(target.workingDirectory.empty());

    selfInvocation.hasWorkingDirectory = true;
    selfInvocation.workingDirectory = L"C:\\Resolved Working Directory";
    selfInvocation.hasShowCommand = true;
    selfInvocation.showCommand = SW_SHOWMAXIMIZED;
    CHECK(ResolveTargetPath(selfInvocation, target, &error));
    CHECK_EQ_STR(target.workingDirectory, L"C:\\Resolved Working Directory");
    CHECK_EQ_INT(target.showCommand, SW_SHOWMAXIMIZED);

    LauncherInvocation missing;
    missing.targetPath = L"C:\\definitely-missing-dir\\missing.exe";
    CHECK(!ResolveTargetPath(missing, target, &error));
    CHECK(!error.empty());

    LauncherInvocation wrongType;
    wrongType.targetPath = self + L".txt";
    CHECK(!ResolveTargetPath(wrongType, target, &error));
}

TEST(Regression_LauncherRelativeWorkingDirectory) {
    // Delegation starts the x86 helper in its own module directory. Resolve a relative working
    // directory now, while the original launcher's current directory is still in effect.
    LauncherInvocation invocation;
    invocation.targetPath = GetModuleFilePath(nullptr);
    invocation.hasWorkingDirectory = true;
    invocation.workingDirectory = L"relative-working-directory";

    ResolvedTarget target;
    std::wstring error;
    CHECK(ResolveTargetPath(invocation, target, &error));
    CHECK_EQ_STR(target.workingDirectory, CanonicalizePath(invocation.workingDirectory));
    CHECK(!target.workingDirectory.empty());
    CHECK(target.workingDirectory[0] != L'.');
}

TEST(Regression_LauncherPartiallyQuotedTarget) {
    // Regression: Windows command-line quoting may occur in the middle of a token.
    LauncherInvocation invocation;
    bool help = false;
    std::wstring error;
    CHECK(ParseLauncherArguments(L"launcher.exe C:\\Program\" Files\"\\app.exe", invocation, help, &error));
    CHECK_EQ_STR(invocation.targetPath, L"C:\\Program Files\\app.exe");
    CHECK_EQ_STR(invocation.extraArguments, L"");
}

size_t CountPhysicalPackages() {
    ULONG length = 0;
    if (!GetLogicalProcessorInformationEx(RelationProcessorPackage, nullptr, &length) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return 0;
    }
    if (length == 0) {
        return 0;
    }
    std::vector<BYTE> buffer(length);
    if (!GetLogicalProcessorInformationEx(RelationProcessorPackage,
                                          reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()),
                                          &length)) {
        return 0;
    }
    size_t count = 0;
    const BYTE* current = buffer.data();
    const BYTE* end = buffer.data() + length;
    while (current + 2 * sizeof(DWORD) <= end) {
        const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(current);
        if (info->Size < 2 * sizeof(DWORD) || current + info->Size > end) {
            break;
        }
        if (info->Relationship == RelationProcessorPackage) {
            ++count;
        }
        current += info->Size;
    }
    return count;
}

TEST(Topology_Detect) {
    const CpuTopology topology = DetectCpuTopology();
    const DWORD activeAcrossGroups = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    CHECK_EQ_INT(topology.LogicalCpuCount(), activeAcrossGroups);
    CHECK(topology.PhysicalCoreCount() >= 1);
    CHECK(!topology.groups.empty());

    size_t sumFromGroups = 0;
    for (const GroupMask& group : topology.groups) {
        sumFromGroups += static_cast<size_t>(__popcnt64(group.mask));
    }
    CHECK_EQ_INT(sumFromGroups, topology.LogicalCpuCount());

    CHECK(topology.CoversAll(topology.groups));
    CHECK(topology.CoversAll({}));

    const auto all = ParseSelection(SerializeSelection(topology.groups));
    CHECK(all.has_value());
    if (all) {
        CHECK_EQ_STR(SerializeSelection(*all), SerializeSelection(topology.groups));
        CHECK(topology.CoversAll(*all));
    }

    CHECK(topology.Intersect({{60, 0xFF}}).empty());
    CHECK(topology.Intersect({{0, 1}}).size() == 1);

    // Physical processor numbers (CPU<N>) come from RelationProcessorPackage, not from logical
    // processor numbers: on a single-socket machine every core and thread belongs to CPU0.
    const size_t packageCount = CountPhysicalPackages();
    std::vector<uint32_t> usedProcessors;
    uint32_t seen = 0;
    for (const CpuCore& core : topology.cores) {
        CHECK(!core.threads.empty());
        if (packageCount > 0) {
            CHECK(core.processorIndex < packageCount);
        }
        if (std::find(usedProcessors.begin(), usedProcessors.end(), core.processorIndex) == usedProcessors.end()) {
            usedProcessors.push_back(core.processorIndex);
        }
        uint8_t expectedThreadIndex = 0;
        for (const LogicalCpu& cpu : core.threads) {
            CHECK_EQ_INT(cpu.coreIndex, core.index);
            CHECK_EQ_INT(cpu.threadIndex, expectedThreadIndex++);
            CHECK_EQ_INT(cpu.globalIndex, static_cast<uint32_t>(cpu.group) * 64u + cpu.indexInGroup);
            const LogicalCpu* found = topology.FindCpu(cpu.globalIndex);
            CHECK(found != nullptr && found->coreIndex == core.index && found->indexInGroup == cpu.indexInGroup);
            ++seen;
        }
    }
    CHECK_EQ_INT(seen, topology.LogicalCpuCount());
    CHECK(topology.FindCpu(100000) == nullptr);
    if (packageCount > 0) {
        CHECK_EQ_INT(usedProcessors.size(), packageCount);
    }

    // Grouping by physical processor: ascending CPU numbers, each core listed exactly once,
    // performance cores first inside each processor and efficiency cores only when present.
    const std::vector<CpuProcessorGroup> byProcessor = GroupCoresByProcessor(topology);
    CHECK_EQ_INT(byProcessor.size(), usedProcessors.size());
    size_t groupedCores = 0;
    uint32_t previousProcessor = 0;
    bool firstProcessor = true;
    for (const CpuProcessorGroup& processor : byProcessor) {
        if (!firstProcessor) {
            CHECK(processor.processorIndex > previousProcessor);
        }
        firstProcessor = false;
        previousProcessor = processor.processorIndex;
        CHECK(!processor.groups.empty());
        size_t expectedInProcessor = 0;
        uint8_t minimumClass = 255;
        for (const CpuCore& core : topology.cores) {
            if (core.processorIndex == processor.processorIndex) {
                ++expectedInProcessor;
                minimumClass = (std::min)(minimumClass, core.efficiencyClass);
            }
        }
        size_t listed = 0;
        for (size_t g = 0; g < processor.groups.size(); ++g) {
            const CpuCoreGroup& group = processor.groups[g];
            CHECK(!group.coreIndices.empty());
            CHECK_EQ_INT(group.efficiency, g > 0);
            for (uint32_t index : group.coreIndices) {
                CHECK(index < topology.cores.size());
                if (index < topology.cores.size()) {
                    CHECK_EQ_INT(topology.cores[index].processorIndex, processor.processorIndex);
                    CHECK_EQ_INT(topology.cores[index].efficiencyClass == minimumClass, !group.efficiency);
                }
                ++listed;
            }
        }
        CHECK_EQ_INT(listed, expectedInProcessor);
        groupedCores += listed;
    }
    CHECK_EQ_INT(groupedCores, topology.cores.size());
}

TEST(Topology_GroupByProcessor) {
    auto makeCore = [](uint32_t index, uint32_t processor, uint8_t efficiencyClass) {
        CpuCore core;
        core.index = index;
        core.processorIndex = processor;
        core.efficiencyClass = efficiencyClass;
        LogicalCpu cpu;
        cpu.globalIndex = index;
        cpu.coreIndex = index;
        core.threads.push_back(cpu);
        return core;
    };

    // Deliberately unsorted cores: two physical processors with different core mixes.
    CpuTopology topology;
    topology.cores.push_back(makeCore(0, 1, 1));  // CPU1 efficiency
    topology.cores.push_back(makeCore(1, 0, 0));  // CPU0 performance
    topology.cores.push_back(makeCore(2, 1, 0));  // CPU1 performance
    topology.cores.push_back(makeCore(3, 0, 0));  // CPU0 performance
    topology.cores.push_back(makeCore(4, 0, 1));  // CPU0 efficiency
    const std::vector<CpuProcessorGroup> byProcessor = GroupCoresByProcessor(topology);
    CHECK_EQ_INT(byProcessor.size(), 2);
    if (byProcessor.size() == 2) {
        CHECK_EQ_INT(byProcessor[0].processorIndex, 0);
        CHECK_EQ_INT(byProcessor[0].groups.size(), 2);
        if (byProcessor[0].groups.size() == 2) {
            CHECK(!byProcessor[0].groups[0].efficiency);
            CHECK(byProcessor[0].groups[0].coreIndices == (std::vector<uint32_t>{1, 3}));
            CHECK(byProcessor[0].groups[1].efficiency);
            CHECK(byProcessor[0].groups[1].coreIndices == (std::vector<uint32_t>{4}));
        }
        CHECK_EQ_INT(byProcessor[1].processorIndex, 1);
        CHECK_EQ_INT(byProcessor[1].groups.size(), 2);
        if (byProcessor[1].groups.size() == 2) {
            CHECK(!byProcessor[1].groups[0].efficiency);
            CHECK(byProcessor[1].groups[0].coreIndices == (std::vector<uint32_t>{2}));
            CHECK(byProcessor[1].groups[1].efficiency);
            CHECK(byProcessor[1].groups[1].coreIndices == (std::vector<uint32_t>{0}));
        }
    }

    // A non-hybrid single processor has only the performance group.
    CpuTopology single;
    single.cores.push_back(makeCore(0, 0, 0));
    single.cores.push_back(makeCore(1, 0, 0));
    const std::vector<CpuProcessorGroup> singleGroups = GroupCoresByProcessor(single);
    CHECK_EQ_INT(singleGroups.size(), 1);
    if (singleGroups.size() == 1) {
        CHECK_EQ_INT(singleGroups[0].processorIndex, 0);
        CHECK_EQ_INT(singleGroups[0].groups.size(), 1);
        if (singleGroups[0].groups.size() == 1) {
            CHECK(!singleGroups[0].groups[0].efficiency);
            CHECK(singleGroups[0].groups[0].coreIndices == (std::vector<uint32_t>{0, 1}));
        }
    }

    // Empty topology: no processors, no groups.
    CHECK(GroupCoresByProcessor(CpuTopology{}).empty());
}

TEST(Localization_EnglishAndRussian) {
    SetLocalizationLanguage(LocalizedLanguage::English);
    CHECK_EQ_STR(LocalizeText(L"Привязка устройств"), L"Device affinity");
    CHECK_EQ_STR(LocalizeText(L"Не удалось запустить «"), L"Failed to launch \"");
    const std::wstring quoted = L"Не удалось запустить «" + std::wstring(L"C:\\app.exe") + L"»: " +
                                L"не может быть применён.";
    CHECK_EQ_STR(LocalizeText(quoted), L"Failed to launch \"C:\\app.exe\": cannot be applied.");
    const std::wstring quotedRussianPath = L"Не удалось запустить «C:\\Привязка устройств\\app.exe»: "
                                           L"не может быть применён.";
    CHECK_EQ_STR(LocalizeText(quotedRussianPath),
                 L"Failed to launch \"C:\\Привязка устройств\\app.exe\": cannot be applied.");
    const std::wstring unquotedPath = L"Приложение не найдено: C:\\Привязка устройств\\app.exe";
    CHECK_EQ_STR(LocalizeText(unquotedPath), L"Application not found: C:\\Привязка устройств\\app.exe");
    CHECK_EQ_STR(LocalizeText(L"Привязка устройств — notepad.exe"), L"Device affinity — notepad.exe");
    const std::wstring relativePath = L"Приложение не найдено: Привязка устройств app.exe";
    CHECK_EQ_STR(LocalizeTextPreservingDynamic(relativePath, {L"Привязка устройств app.exe"}),
                 L"Application not found: Привязка устройств app.exe");
    const std::wstring dynamicTooltip = L"Процессор: Привязка устройств\r\nВсе потоки выключены";
    CHECK_EQ_STR(LocalizeTextPreservingDynamic(dynamicTooltip, {L"Привязка устройств"}),
                 L"Processor: Привязка устройств\r\nAll threads are disabled");
    CHECK_EQ_STR(LocalizeText(L"ОК"), L"OK");
    CHECK_EQ_STR(LocalizeText(L"Отмена"), L"Cancel");
    CHECK_EQ_STR(LocalizeText(L"При&менить"), L"&Apply");
    CHECK_EQ_STR(LocalizeText(L"Справка"), L"Help");
    CHECK_EQ_STR(LocalizeText(L"16 ГБ"), L"16 GB");
    CHECK_EQ_STR(LocalizeText(L"512 МБ"), L"512 MB");
    CHECK_EQ_STR(LocalizeText(L"Неизвестная фраза"), L"Неизвестная фраза");

    SetLocalizationLanguage(LocalizedLanguage::Russian);
    CHECK_EQ_STR(LocalizeText(L"Привязка устройств"), L"Привязка устройств");
    CHECK_EQ_STR(LocalizeText(quoted), quoted);
    SetLocalizationLanguage(LocalizedLanguage::Count);
}

TEST(Localization_CatalogsAndCultureNames) {
    struct CatalogCheck {
        LocalizedLanguage language;
        const wchar_t* title;
    };
    const CatalogCheck checks[] = {
        {LocalizedLanguage::English, L"Device affinity"},
        {LocalizedLanguage::Ukrainian, L"Прив’язка пристроїв"},
        {LocalizedLanguage::German, L"Gerätezuordnung"},
        {LocalizedLanguage::French, L"Affinité des périphériques"},
        {LocalizedLanguage::Spanish, L"Afinidad de dispositivos"},
        {LocalizedLanguage::Italian, L"Affinità dei dispositivi"},
        {LocalizedLanguage::Portuguese, L"Afinidade de dispositivos"},
        {LocalizedLanguage::Polish, L"Powiązanie urządzeń"},
        {LocalizedLanguage::Dutch, L"Apparaatkoppeling"},
        {LocalizedLanguage::ChineseSimplified, L"设备亲和性"},
        {LocalizedLanguage::Japanese, L"デバイスアフィニティ"},
        {LocalizedLanguage::Korean, L"기기 친화성"},
    };
    for (const CatalogCheck& check : checks) {
        SetLocalizationLanguage(check.language);
        CHECK_EQ_STR(LocalizeText(L"Привязка устройств"), check.title);
        // Every catalog must translate at least the composed launcher message as well. A missing
        // entry is allowed to fall back to English, but it must not remain Russian.
        CHECK(LocalizeText(L"Не удалось запустить «") != L"Не удалось запустить «");
        CHECK(LocalizeText(L"Все потоки выключены") != L"Все потоки выключены");
        CHECK(LocalizeText(L"Агент запущен: привязка CPU применяется к новым процессам автоматически.") !=
              L"Агент запущен: привязка CPU применяется к новым процессам автоматически.");
        CHECK(LocalizeText(L"16 ГБ").find(L"ГБ") == std::wstring::npos);
    }

    wchar_t oldValue[64]{};
    const DWORD oldLength = GetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", oldValue,
                                                    static_cast<DWORD>(std::size(oldValue)));
    const bool hadOldValue = oldLength > 0 && oldLength < std::size(oldValue);
    const std::wstring saved = hadOldValue ? std::wstring(oldValue) : std::wstring();
    SetLocalizationLanguage(LocalizedLanguage::Count);
    SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", L"de-DE");
    CHECK(GetLocalizationLanguage() == LocalizedLanguage::German);
    SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", L"ru-RU");
    CHECK(GetLocalizationLanguage() == LocalizedLanguage::Russian);
    SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", L"zh-CN");
    CHECK(GetLocalizationLanguage() == LocalizedLanguage::ChineseSimplified);
    const std::wstring longCulture = L"de-DE-" + std::wstring(100, L'x');
    SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", longCulture.c_str());
    CHECK(GetLocalizationLanguage() == LocalizedLanguage::German);
    SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", L"unsupported");
    CHECK(GetLocalizationLanguage() == LocalizedLanguage::English);
    if (hadOldValue) {
        SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", saved.c_str());
    } else {
        SetEnvironmentVariableW(L"DEVICE_AFFINITY_LANG", nullptr);
    }
    SetLocalizationLanguage(LocalizedLanguage::Count);
}

TEST(Localization_AllKnownPhrasesHaveTranslation) {
    // Every non-Russian catalog is self-contained: native visible UI where available and English
    // fallback elsewhere. Check the exact selected translation (some words are legitimately identical
    // in Ukrainian, for example «Ядро» and «Потоки»).
    for (const LocalizedStringCatalog& catalog : kLocalizedStringCatalogs) {
        if (catalog.language == LocalizedLanguage::Russian) {
            continue;
        }
        SetLocalizationLanguage(catalog.language);
        for (size_t i = 0; i < catalog.count; ++i) {
            CHECK_EQ_STR(LocalizeText(kEnglishCatalog[i].source), catalog.entries[i].translation);
        }
    }
    SetLocalizationLanguage(LocalizedLanguage::Count);
}

TEST(Gpu_Enumerate) {
    const std::vector<GpuAdapter> gpus = EnumerateHardwareGpus();
    for (const GpuAdapter& gpu : gpus) {
        CHECK(!gpu.description.empty());
        CHECK((gpu.vendorId == 0x1414 && gpu.deviceId == 0x008C) == false);
        CHECK_EQ_INT(gpu.specificId.size(), 18);  // VVVV&DDDD&SSSSSSSS
        CHECK_EQ_STR(gpu.specificId, FormatAdapterId(gpu.vendorId, gpu.deviceId, gpu.subSysId));
        CHECK(FormatGpuDisplayName(gpu).find(gpu.description) == 0);
    }
    CHECK_EQ_STR(FormatAdapterId(0x10de, 0x2206, 0x1358), L"10DE&2206&00001358");
    CHECK_EQ_STR(FormatAdapterId(0x8086, 0x3e92, 0x0), L"8086&3E92&00000000");
    CHECK_EQ_STR(FormatGpuMemory(16ull * 1024 * 1024 * 1024), L"16 ГБ");
    CHECK_EQ_STR(FormatGpuMemory(12ull * 1024 * 1024 * 1024), L"12 ГБ");
    CHECK_EQ_STR(FormatGpuMemory(1536ull * 1024 * 1024), L"1.5 ГБ");
    CHECK_EQ_STR(FormatGpuMemory(512ull * 1024 * 1024), L"512 МБ");
    CHECK_EQ_STR(FormatGpuMemory(0), L"");
}

TEST(System_Environment) {
    const OsVersion version = GetOsVersion();
    WriteStandardOutput(Format(L"  OS: %s, logical CPUs: %zu, hardware GPUs: %zu, specific GPU option allowed: %s\n",
                               version.ToString().c_str(), DetectCpuTopology().LogicalCpuCount(),
                               EnumerateHardwareGpus().size(), IsSpecificGpuOptionAllowed() ? L"yes" : L"no"));
    CHECK(version.major >= 6);
    CHECK(version.build > 0 || version.major == 6);
    const Capabilities caps = DetectCapabilities();
    CHECK_EQ_INT(caps.features.cpuAffinity, caps.cpu.LogicalCpuCount() > 1 && version.IsAtLeast(6, 1));
    CHECK_EQ_INT(caps.features.gpuPreference, caps.gpus.size() > 1 && version.IsAtLeast(10, 0, 17134));
    CHECK_EQ_STR(PathsEqual(GetModuleFilePath(nullptr), GetModuleFilePath(nullptr)) ? L"same" : L"diff", L"same");
}

int RunUnitTests(const std::wstring& filter) {
    int ran = 0;
    for (const TestCase& test : Tests()) {
        const std::wstring name = test.name;
        if (!filter.empty() && name.find(filter) == std::wstring::npos) {
            continue;
        }
        g_currentTest = name;
        test.run();
        ++ran;
    }
    const std::wstring summary = Format(L"%d tests, %d checks, %d failures\n", ran, g_checks, g_failures);
    if (g_failures == 0) {
        WriteStandardOutput(L"ALL PASSED: " + summary);
        return 0;
    }
    WriteStandardError(L"FAILED: " + summary);
    return 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--filter" && i + 1 < argc) {
            g_filter = argv[++i];
        }
    }
    return RunUnitTests(g_filter);
}
