#pragma once

#include "CpuTopology.h"
#include "Gpu.h"

#include <cstdint>
#include <string>
#include <vector>

namespace da {

struct OsVersion {
    uint32_t major = 0;
    uint32_t minor = 0;
    uint32_t build = 0;

    bool IsAtLeast(uint32_t reqMajor, uint32_t reqMinor, uint32_t reqBuild = 0) const;
    std::wstring ToString() const;
};

struct FeatureAvailability {
    bool cpuAffinity = false;   // several logical processors on a supported OS
    bool threadLimit = false;   // several logical processors + working hook on a supported OS
    bool gpuPreference = false; // several physical GPUs + Windows 10 1803+
    bool specificGpu = false;   // Windows 11 22H2+ and not disabled by GraphicsSettings

    bool Any() const { return cpuAffinity || threadLimit || gpuPreference; }
};

struct CapabilityInputs {
    OsVersion os;
    size_t logicalCpuCount = 0;
    size_t gpuCount = 0;
    bool threadHookSupported = true;
    bool specificGpuOptionAllowed = true;
};

// Pure capability gate. Kept free of system calls so tests can cover all combinations.
FeatureAvailability EvaluateAvailability(const CapabilityInputs& inputs);

struct Capabilities {
    OsVersion os;
    CpuTopology cpu;
    std::vector<GpuAdapter> gpus;
    FeatureAvailability features;
};

OsVersion GetOsVersion();

// Reads SpecificGPUOptionApplicable from HKLM/HKCU\Software\Microsoft\DirectX\GraphicsSettings.
// Missing value means the OS default (allowed when build >= 22621).
bool IsSpecificGpuOptionAllowed();

// True when this build of the hook DLL can inject the current process architecture (x86/x64).
bool IsThreadHookArchitectureSupported();

Capabilities DetectCapabilities();

// Applies the per-user installer choices to hardware-derived capabilities. A missing or zero
// ThreadLimitEnabled value disables the thread-limit feature, including direct launcher use.
void ApplyInstallOptions(Capabilities& capabilities);

}  // namespace da
