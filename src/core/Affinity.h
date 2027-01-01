#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace da {

// A set of logical processors inside one processor group.
struct GroupMask {
    uint16_t group = 0;
    uint64_t mask = 0;

    bool operator==(const GroupMask&) const = default;
};

using AffinitySelection = std::vector<GroupMask>;

// Removes empty masks, sorts by group and merges duplicates with bitwise OR.
AffinitySelection NormalizeSelection(AffinitySelection selection);

// Serializes as "0:000000000000FFFF;1:0000000000000003".
std::wstring SerializeSelection(const AffinitySelection& selection);

// Parses the format produced by SerializeSelection. ";" and "," are accepted as separators.
// Returns std::nullopt for malformed input. An empty string is a valid empty selection.
std::optional<AffinitySelection> ParseSelection(const std::wstring& text);

}  // namespace da
