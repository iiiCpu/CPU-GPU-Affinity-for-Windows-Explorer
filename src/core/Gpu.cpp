#include "Gpu.h"

#include <windows.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <cstdio>

namespace da {

using Microsoft::WRL::ComPtr;

std::vector<GpuAdapter> EnumerateHardwareGpus() {
    std::vector<GpuAdapter> result;

    ComPtr<IDXGIFactory1> factory;
    const HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(hr) || factory == nullptr) {
        return result;
    }

    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (adapter == nullptr) {
            continue;
        }

        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) {
            continue;
        }
        // Skip the Microsoft Basic Render Driver and any other software adapter.
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            continue;
        }
        if (desc.VendorId == 0x1414 && desc.DeviceId == 0x008C) {
            continue;
        }

        GpuAdapter gpu;
        gpu.description = desc.Description;
        gpu.vendorId = static_cast<uint16_t>(desc.VendorId);
        gpu.deviceId = static_cast<uint16_t>(desc.DeviceId);
        gpu.subSysId = desc.SubSysId;
        gpu.dedicatedVideoMemory = desc.DedicatedVideoMemory;
        gpu.specificId = FormatAdapterId(gpu.vendorId, gpu.deviceId, gpu.subSysId);
        if (gpu.description.empty()) {
            gpu.description = L"GPU " + gpu.specificId;
        }
        result.push_back(std::move(gpu));
    }

    return result;
}

std::wstring FormatAdapterId(uint16_t vendorId, uint16_t deviceId, uint32_t subSysId) {
    wchar_t text[32]{};
    swprintf_s(text, L"%04X&%04X&%08X", static_cast<unsigned int>(vendorId), static_cast<unsigned int>(deviceId),
               static_cast<unsigned int>(subSysId));
    return text;
}

std::wstring FormatGpuMemory(uint64_t bytes) {
    if (bytes == 0) {
        return L"";
    }
    constexpr uint64_t kMiB = 1024ull * 1024ull;
    constexpr uint64_t kGiB = 1024ull * kMiB;
    wchar_t text[64]{};
    if (bytes >= kGiB) {
        const double gib = static_cast<double>(bytes) / static_cast<double>(kGiB);
        if (gib >= 10.0) {
            swprintf_s(text, L"%.0f ГБ", gib);
        } else {
            swprintf_s(text, L"%.1f ГБ", gib);
        }
    } else {
        swprintf_s(text, L"%.0f МБ", static_cast<double>(bytes) / static_cast<double>(kMiB));
    }
    return text;
}

std::wstring FormatGpuDisplayName(const GpuAdapter& adapter) {
    const std::wstring memory = FormatGpuMemory(adapter.dedicatedVideoMemory);
    if (memory.empty()) {
        return adapter.description;
    }
    return adapter.description + L" (" + memory + L")";
}

}  // namespace da
