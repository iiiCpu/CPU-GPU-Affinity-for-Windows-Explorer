#pragma once

#include "Affinity.h"

#include <cstdint>
#include <vector>

namespace da {

struct LogicalCpu {
    uint16_t group = 0;
    uint8_t indexInGroup = 0;  // 0..63, bit position inside the group mask
    uint32_t globalIndex = 0;  // group * 64 + indexInGroup
    uint32_t coreIndex = 0;    // 0-based index into CpuTopology::cores
    uint8_t threadIndex = 0;   // 0-based index of this hardware thread inside its core
};

struct CpuCore {
    uint32_t index = 0;
    // 0-based physical processor (package/socket) number, shown to the user as CPU<N>. This is
    // not the Windows logical processor number: a single package contains every core/thread
    // with processorIndex 0 even when it has many logical processors.
    uint32_t processorIndex = 0;
    // Windows 10+ EfficiencyClass: lower values are faster (performance) cores, higher values
    // are more power-efficient cores. All cores share the same value on non-hybrid CPUs.
    uint8_t efficiencyClass = 0;
    std::vector<LogicalCpu> threads;
};

// A group of cores with the same role in the property page UI. Performance cores (minimum
// EfficiencyClass) come first, followed by efficiency cores (all higher classes).
struct CpuCoreGroup {
    bool efficiency = false;
    std::vector<uint32_t> coreIndices;
};

// Cores belonging to one physical processor, split into performance/efficiency groups.
struct CpuProcessorGroup {
    uint32_t processorIndex = 0;  // 0-based package number, shown as CPU<N>
    std::vector<CpuCoreGroup> groups;
};

struct CpuTopology {
    // Physical cores sorted by their first logical processor.
    std::vector<CpuCore> cores;
    // Active logical processors per processor group, sorted by group.
    std::vector<GroupMask> groups;

    size_t LogicalCpuCount() const;
    size_t PhysicalCoreCount() const { return cores.size(); }

    // True when selection covers every logical processor of every active group.
    bool CoversAll(const AffinitySelection& selection) const;

    // Drops bits that do not correspond to an existing logical processor.
    AffinitySelection Intersect(const AffinitySelection& selection) const;

    // Finds a logical CPU by its global index, or nullptr.
    const LogicalCpu* FindCpu(uint32_t globalIndex) const;
};

// Enumerates active cores and hardware threads using GetLogicalProcessorInformationEx.
CpuTopology DetectCpuTopology();

// Splits cores into performance and efficiency groups according to EfficiencyClass.
// The performance group is always returned when the topology has at least one core.
std::vector<CpuCoreGroup> GroupCoresByEfficiency(const CpuTopology& topology);

// Groups cores by physical processor (CpuCore::processorIndex, ascending) and, inside each
// processor, by efficiency class. The performance group is always present for a non-empty
// processor; the efficiency group only when the processor has cores above the minimum class.
std::vector<CpuProcessorGroup> GroupCoresByProcessor(const CpuTopology& topology);

}  // namespace da
