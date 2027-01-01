#include "Capabilities.h"

#include "Registry.h"
#include "Types.h"

#include <windows.h>
#include <winternl.h>

#include <cstdio>

namespace da {

namespace {

using RtlGetVersionFn = NTSTATUS(NTAPI*)(PRTL_OSVERSIONINFOW);

}  // namespace

bool OsVersion::IsAtLeast(uint32_t reqMajor, uint32_t reqMinor, uint32_t reqBuild) const {
    if (major != reqMajor) {
        return major > reqMajor;
    }
    if (minor != reqMinor) {
        return minor > reqMinor;
    }
    return build >= reqBuild;
}

std::wstring OsVersion::ToString() const {
    return std::to_wstring(major) + L"." + std::to_wstring(minor) + L"." + std::to_wstring(build);
}

FeatureAvailability EvaluateAvailability(const CapabilityInputs& inputs) {
    FeatureAvailability result;
    const bool osBaseSupported = inputs.os.IsAtLeast(6, 1);  // Windows 7+

    // CPU affinity and thread limit both require more than one logical processor.
    result.cpuAffinity = osBaseSupported && inputs.logicalCpuCount > 1;
    result.threadLimit = result.cpuAffinity && inputs.threadHookSupported;

    // Per-app GPU preference via UserGpuPreferences: Windows 10 1803 (17134).
    result.gpuPreference = inputs.os.IsAtLeast(10, 0, 17134) && inputs.gpuCount > 1;

    // SpecificAdapter= support: Windows 11 22H2 (22621).
    result.specificGpu = result.gpuPreference && inputs.os.IsAtLeast(10, 0, 22621) &&
                         inputs.specificGpuOptionAllowed;
    return result;
}

OsVersion GetOsVersion() {
    OsVersion version;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll != nullptr) {
        const auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (rtlGetVersion != nullptr) {
            RTL_OSVERSIONINFOW info{};
            info.dwOSVersionInfoSize = sizeof(info);
            if (rtlGetVersion(&info) == 0) {  // STATUS_SUCCESS
                version.major = info.dwMajorVersion;
                version.minor = info.dwMinorVersion;
                version.build = info.dwBuildNumber;
                return version;
            }
        }
    }

    // Extremely unlikely fallback.
    version.major = 10;
    version.minor = 0;
    version.build = 0;
    return version;
}

bool IsSpecificGpuOptionAllowed() {
    DWORD value = 0;
    if (const auto machine = reg::GetDword(HKEY_LOCAL_MACHINE, kGraphicsSettingsSubKey, L"SpecificGPUOptionApplicable");
        machine.has_value()) {
        value = *machine;
        return value != 0;
    }
    if (const auto user = reg::GetDword(HKEY_CURRENT_USER, kGraphicsSettingsSubKey, L"SpecificGPUOptionApplicable");
        user.has_value()) {
        return *user != 0;
    }
    return true;
}

bool IsThreadHookArchitectureSupported() {
#if defined(_M_IX86) || defined(_M_X64)
    // x86/x64 emulation on ARM64 Windows is not supported by the hook DLLs. The native machine
    // is reported regardless of WOW64/emulation, so the limit is hidden there as well.
    SYSTEM_INFO info{};
    GetNativeSystemInfo(&info);
    return info.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_ARM64 &&
           info.wProcessorArchitecture != PROCESSOR_ARCHITECTURE_ARM;
#else
    return false;
#endif
}

Capabilities DetectCapabilities() {
    Capabilities caps;
    caps.os = GetOsVersion();
    caps.cpu = DetectCpuTopology();
    caps.gpus = EnumerateHardwareGpus();

    CapabilityInputs inputs;
    inputs.os = caps.os;
    inputs.logicalCpuCount = caps.cpu.LogicalCpuCount();
    inputs.gpuCount = caps.gpus.size();
    inputs.threadHookSupported = IsThreadHookArchitectureSupported();
    inputs.specificGpuOptionAllowed = IsSpecificGpuOptionAllowed();
    caps.features = EvaluateAvailability(inputs);
    return caps;
}

void ApplyInstallOptions(Capabilities& capabilities) {
    const auto enabled = reg::GetDword(HKEY_CURRENT_USER, kInstallOptionsSubKey, kThreadLimitOptionValue);
    if (!enabled.has_value() || *enabled == 0) {
        capabilities.features.threadLimit = false;
    }
}

}  // namespace da
