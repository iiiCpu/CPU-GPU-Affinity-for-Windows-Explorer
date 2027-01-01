#include "CpuTopology.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <map>

namespace da {

size_t CpuTopology::LogicalCpuCount() const {
    size_t count = 0;
    for (const CpuCore& core : cores) {
        count += core.threads.size();
    }
    return count;
}

bool CpuTopology::CoversAll(const AffinitySelection& selection) const {
    const AffinitySelection normalized = NormalizeSelection(selection);
    if (normalized.empty()) {
        return true;  // An empty selection means "no restriction".
    }
    if (normalized.size() != groups.size()) {
        return false;
    }
    for (size_t i = 0; i < groups.size(); ++i) {
        if (normalized[i].group != groups[i].group || (normalized[i].mask & groups[i].mask) != groups[i].mask) {
            return false;
        }
    }
    return true;
}

AffinitySelection CpuTopology::Intersect(const AffinitySelection& selection) const {
    AffinitySelection result;
    for (const GroupMask& item : NormalizeSelection(selection)) {
        for (const GroupMask& active : groups) {
            if (active.group == item.group) {
                const uint64_t mask = item.mask & active.mask;
                if (mask != 0) {
                    result.push_back(GroupMask{active.group, mask});
                }
                break;
            }
        }
    }
    return NormalizeSelection(std::move(result));
}

const LogicalCpu* CpuTopology::FindCpu(uint32_t globalIndex) const {
    for (const CpuCore& core : cores) {
        for (const LogicalCpu& cpu : core.threads) {
            if (cpu.globalIndex == globalIndex) {
                return &cpu;
            }
        }
    }
    return nullptr;
}

CpuTopology DetectCpuTopology() {
    CpuTopology topology;

    ULONG length = 0;
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        length = 0;
    }

    struct RawCore {
        std::vector<LogicalCpu> threads;
        uint16_t firstGroup = 0;
        uint8_t firstIndex = 0;
        uint8_t efficiencyClass = 0;
    };
    std::vector<RawCore> rawCores;

    if (length > 0) {
        std::vector<BYTE> buffer(length);
        if (GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length)) {
            const BYTE* current = buffer.data();
            const BYTE* end = buffer.data() + length;
            // Entries are variable-length (GroupMask is ANYSIZE_ARRAY), and sizeof the public
            // structure is larger than most entries, so only validate the 8-byte header here.
            while (current + 2 * sizeof(DWORD) <= end) {
                const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(current);
                if (info->Size < 2 * sizeof(DWORD) || current + info->Size > end) {
                    break;
                }
                if (info->Relationship == RelationProcessorCore) {
                    RawCore raw;
                    const PROCESSOR_RELATIONSHIP& processor = info->Processor;
                    raw.efficiencyClass = processor.EfficiencyClass;
                    const size_t availableGroups =
                        (info->Size - (offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor) +
                                       offsetof(PROCESSOR_RELATIONSHIP, GroupMask))) /
                        sizeof(GROUP_AFFINITY);
                    const WORD groupCount =
                        static_cast<WORD>((std::min)(static_cast<size_t>(processor.GroupCount), availableGroups));
                    for (WORD g = 0; g < groupCount; ++g) {
                        const GROUP_AFFINITY& affinity = processor.GroupMask[g];
                        for (UINT bit = 0; bit < 64; ++bit) {
                            if ((affinity.Mask & (1ull << bit)) == 0) {
                                continue;
                            }
                            LogicalCpu cpu;
                            cpu.group = affinity.Group;
                            cpu.indexInGroup = static_cast<uint8_t>(bit);
                            cpu.globalIndex = static_cast<uint32_t>(affinity.Group) * 64u + bit;
                            raw.threads.push_back(cpu);
                        }
                    }
                    std::sort(raw.threads.begin(), raw.threads.end(), [](const LogicalCpu& a, const LogicalCpu& b) {
                        if (a.group != b.group) {
                            return a.group < b.group;
                        }
                        return a.indexInGroup < b.indexInGroup;
                    });
                    if (!raw.threads.empty()) {
                        raw.firstGroup = raw.threads.front().group;
                        raw.firstIndex = raw.threads.front().indexInGroup;
                        rawCores.push_back(std::move(raw));
                    }
                }
                current += info->Size;
            }
        }
    }

    if (rawCores.empty()) {
        // Fallback for unusual configurations. Each logical processor is treated as its own core.
        SYSTEM_INFO systemInfo{};
        GetSystemInfo(&systemInfo);
        const DWORD count = (std::max)(1ul, systemInfo.dwNumberOfProcessors);
        RawCore raw;
        for (DWORD i = 0; i < count && i < 64; ++i) {
            LogicalCpu cpu;
            cpu.group = 0;
            cpu.indexInGroup = static_cast<uint8_t>(i);
            cpu.globalIndex = i;
            raw.threads.push_back(cpu);
        }
        raw.firstGroup = 0;
        raw.firstIndex = 0;
        rawCores.push_back(std::move(raw));
    }

    std::sort(rawCores.begin(), rawCores.end(), [](const RawCore& a, const RawCore& b) {
        if (a.firstGroup != b.firstGroup) {
            return a.firstGroup < b.firstGroup;
        }
        return a.firstIndex < b.firstIndex;
    });

    // Physical processors (packages/sockets) come from RelationProcessorPackage. A package can
    // span several processor groups and one group can contain several packages, so logical
    // processor numbers cannot be used as the CPU<N> number.
    struct RawPackage {
        std::vector<GroupMask> masks;
        uint16_t firstGroup = 0xFFFF;
        uint8_t firstIndex = 64;
    };
    std::vector<RawPackage> rawPackages;
    {
        ULONG packageLength = 0;
        if (!GetLogicalProcessorInformationEx(RelationProcessorPackage, nullptr, &packageLength) &&
            GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
            packageLength = 0;
        }
        if (packageLength > 0) {
            std::vector<BYTE> buffer(packageLength);
            if (GetLogicalProcessorInformationEx(
                    RelationProcessorPackage,
                    reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &packageLength)) {
                const BYTE* current = buffer.data();
                const BYTE* end = buffer.data() + packageLength;
                while (current + 2 * sizeof(DWORD) <= end) {
                    const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(current);
                    if (info->Size < 2 * sizeof(DWORD) || current + info->Size > end) {
                        break;
                    }
                    if (info->Relationship == RelationProcessorPackage) {
                        const PROCESSOR_RELATIONSHIP& processor = info->Processor;
                        const size_t availableGroups =
                            (info->Size - (offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor) +
                                           offsetof(PROCESSOR_RELATIONSHIP, GroupMask))) /
                            sizeof(GROUP_AFFINITY);
                        const WORD groupCount =
                            static_cast<WORD>((std::min)(static_cast<size_t>(processor.GroupCount), availableGroups));
                        RawPackage package;
                        for (WORD g = 0; g < groupCount; ++g) {
                            const GROUP_AFFINITY& affinity = processor.GroupMask[g];
                            if (affinity.Mask == 0) {
                                continue;
                            }
                            package.masks.push_back(GroupMask{affinity.Group, affinity.Mask});
                            for (UINT bit = 0; bit < 64; ++bit) {
                                if ((affinity.Mask & (1ull << bit)) == 0) {
                                    continue;
                                }
                                if (affinity.Group < package.firstGroup ||
                                    (affinity.Group == package.firstGroup && bit < package.firstIndex)) {
                                    package.firstGroup = affinity.Group;
                                    package.firstIndex = static_cast<uint8_t>(bit);
                                }
                                break;
                            }
                        }
                        if (!package.masks.empty()) {
                            rawPackages.push_back(std::move(package));
                        }
                    }
                    current += info->Size;
                }
            }
        }
    }
    std::sort(rawPackages.begin(), rawPackages.end(), [](const RawPackage& a, const RawPackage& b) {
        if (a.firstGroup != b.firstGroup) {
            return a.firstGroup < b.firstGroup;
        }
        return a.firstIndex < b.firstIndex;
    });

    std::vector<uint32_t> coreProcessors(rawCores.size(), 0);
    if (!rawPackages.empty()) {
        uint32_t nextFallback = static_cast<uint32_t>(rawPackages.size());
        for (size_t i = 0; i < rawCores.size(); ++i) {
            const LogicalCpu& first = rawCores[i].threads.front();
            bool found = false;
            for (size_t p = 0; p < rawPackages.size(); ++p) {
                for (const GroupMask& mask : rawPackages[p].masks) {
                    if (mask.group == first.group && (mask.mask & (1ull << first.indexInGroup)) != 0) {
                        coreProcessors[i] = static_cast<uint32_t>(p);
                        found = true;
                        break;
                    }
                }
                if (found) {
                    break;
                }
            }
            if (!found) {
                coreProcessors[i] = nextFallback++;
            }
        }
    }

    std::map<uint16_t, uint64_t> groupMasks;
    for (size_t coreIdx = 0; coreIdx < rawCores.size(); ++coreIdx) {
        CpuCore core;
        core.index = static_cast<uint32_t>(coreIdx);
        core.processorIndex = coreProcessors[coreIdx];
        core.efficiencyClass = rawCores[coreIdx].efficiencyClass;
        uint8_t threadIdx = 0;
        for (LogicalCpu cpu : rawCores[coreIdx].threads) {
            cpu.coreIndex = core.index;
            cpu.threadIndex = threadIdx++;
            groupMasks[cpu.group] |= (1ull << cpu.indexInGroup);
            core.threads.push_back(cpu);
        }
        topology.cores.push_back(std::move(core));
    }
    for (const auto& [group, mask] : groupMasks) {
        topology.groups.push_back(GroupMask{group, mask});
    }
    return topology;
}

namespace {

std::vector<CpuCoreGroup> GroupCoreListByEfficiency(const std::vector<const CpuCore*>& cores) {
    std::vector<CpuCoreGroup> result;
    if (cores.empty()) {
        return result;
    }

    uint8_t minimumClass = 255;
    for (const CpuCore* core : cores) {
        minimumClass = (std::min)(minimumClass, core->efficiencyClass);
    }

    CpuCoreGroup performance;
    performance.efficiency = false;
    CpuCoreGroup efficiency;
    efficiency.efficiency = true;
    for (const CpuCore* core : cores) {
        if (core->efficiencyClass == minimumClass) {
            performance.coreIndices.push_back(core->index);
        } else {
            efficiency.coreIndices.push_back(core->index);
        }
    }
    if (!performance.coreIndices.empty()) {
        result.push_back(std::move(performance));
    }
    if (!efficiency.coreIndices.empty()) {
        result.push_back(std::move(efficiency));
    }
    return result;
}

}  // namespace

std::vector<CpuCoreGroup> GroupCoresByEfficiency(const CpuTopology& topology) {
    std::vector<const CpuCore*> cores;
    cores.reserve(topology.cores.size());
    for (const CpuCore& core : topology.cores) {
        cores.push_back(&core);
    }
    return GroupCoreListByEfficiency(cores);
}

std::vector<CpuProcessorGroup> GroupCoresByProcessor(const CpuTopology& topology) {
    std::vector<CpuProcessorGroup> result;
    std::map<uint32_t, std::vector<const CpuCore*>> byProcessor;
    for (const CpuCore& core : topology.cores) {
        byProcessor[core.processorIndex].push_back(&core);
    }
    for (const auto& [processorIndex, cores] : byProcessor) {
        CpuProcessorGroup processor;
        processor.processorIndex = processorIndex;
        processor.groups = GroupCoreListByEfficiency(cores);
        if (!processor.groups.empty()) {
            result.push_back(std::move(processor));
        }
    }
    return result;
}

}  // namespace da
