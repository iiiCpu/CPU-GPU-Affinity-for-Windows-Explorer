#pragma once

#include <cstdint>

namespace da {

// Per-user registry locations.
inline constexpr wchar_t kSettingsSubKey[] = L"Software\\DeviceAffinity\\Applications";
inline constexpr wchar_t kInstallOptionsSubKey[] = L"Software\\DeviceAffinity\\Install";
inline constexpr wchar_t kThreadLimitOptionValue[] = L"ThreadLimitEnabled";
inline constexpr wchar_t kOfficialGpuSubKey[] = L"Software\\Microsoft\\DirectX\\UserGpuPreferences";
inline constexpr wchar_t kGraphicsSettingsSubKey[] = L"Software\\Microsoft\\DirectX\\GraphicsSettings";

// Named objects and environment variables shared by the launcher, agent and hook DLL.
inline constexpr wchar_t kAgentMutexName[] = L"Local\\DeviceAffinityAgent";
inline constexpr wchar_t kThreadLimitEnvVar[] = L"DEVICE_AFFINITY_THREAD_LIMIT";
inline constexpr wchar_t kHookReadyEventEnvVar[] = L"DEVICE_AFFINITY_HOOK_READY_EVENT";
inline constexpr wchar_t kHookReadyEventPrefix[] = L"Local\\DeviceAffinityHookReady_";
inline constexpr wchar_t kLogEnvVar[] = L"DEVICE_AFFINITY_LOG";

inline constexpr uint32_t kMaxAllowedThreadLimit = 4096;

// Value of GpuPreference= that means "SpecificAdapter=". It is an undocumented but stable
// value used by Windows Settings on Windows 11 22H2 and newer.
inline constexpr uint32_t kGpuPreferenceSpecific = 1073741824u;  // 0x40000000

// CLSID of the property sheet COM server (must match ShellExtension.def / install.ps1).
inline constexpr wchar_t kShellClsid[] = L"{61AB6A23-0B55-4846-80CB-2B190CA837B3}";

}  // namespace da
