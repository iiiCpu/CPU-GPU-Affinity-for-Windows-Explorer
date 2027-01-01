#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace da {

struct GpuAdapter {
    std::wstring description;
    uint16_t vendorId = 0;
    uint16_t deviceId = 0;
    uint32_t subSysId = 0;
    uint64_t dedicatedVideoMemory = 0;
    std::wstring specificId;  // "VVVV&DDDD&SSSSSSSS"
};

// Enumerates hardware (non-software) DXGI adapters in the order reported by DXGI.
std::vector<GpuAdapter> EnumerateHardwareGpus();

// Formats the identifier used in SpecificAdapter= values.
std::wstring FormatAdapterId(uint16_t vendorId, uint16_t deviceId, uint32_t subSysId);

// Returns e.g. "16 ГБ" or "512 МБ".
std::wstring FormatGpuMemory(uint64_t bytes);

// Compact label for combo boxes: "NVIDIA GeForce RTX 3080 (16 ГБ)".
std::wstring FormatGpuDisplayName(const GpuAdapter& adapter);

}  // namespace da
