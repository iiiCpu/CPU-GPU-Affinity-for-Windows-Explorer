#include "Affinity.h"

#include <algorithm>
#include <cwctype>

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

}  // namespace

AffinitySelection NormalizeSelection(AffinitySelection selection) {
    std::sort(selection.begin(), selection.end(),
              [](const GroupMask& a, const GroupMask& b) { return a.group < b.group; });

    AffinitySelection result;
    for (const GroupMask& item : selection) {
        if (item.mask == 0) {
            continue;
        }
        if (!result.empty() && result.back().group == item.group) {
            result.back().mask |= item.mask;
        } else {
            result.push_back(item);
        }
    }
    return result;
}

std::wstring SerializeSelection(const AffinitySelection& selection) {
    const AffinitySelection normalized = NormalizeSelection(selection);
    std::wstring result;
    for (size_t i = 0; i < normalized.size(); ++i) {
        if (i != 0) {
            result.push_back(L';');
        }
        wchar_t mask[17]{};
        swprintf_s(mask, L"%016llX", static_cast<unsigned long long>(normalized[i].mask));
        result += std::to_wstring(normalized[i].group);
        result.push_back(L':');
        result += mask;
    }
    return result;
}

std::optional<AffinitySelection> ParseSelection(const std::wstring& text) {
    AffinitySelection result;
    if (Trim(text).empty()) {
        return result;
    }

    size_t pos = 0;
    while (pos <= text.size()) {
        size_t end = text.find_first_of(L";,", pos);
        if (end == std::wstring::npos) {
            end = text.size();
        }
        const std::wstring token = Trim(std::wstring_view(text).substr(pos, end - pos));
        if (!token.empty()) {
            const size_t colon = token.find(L':');
            if (colon == std::wstring::npos || colon == 0 || colon + 1 >= token.size()) {
                return std::nullopt;
            }

            const std::wstring groupText = Trim(std::wstring_view(token).substr(0, colon));
            const std::wstring maskText = Trim(std::wstring_view(token).substr(colon + 1));
            if (groupText.empty() || maskText.empty() || maskText.size() > 16) {
                return std::nullopt;
            }
            for (wchar_t c : groupText) {
                if (c < L'0' || c > L'9') {
                    return std::nullopt;
                }
            }
            for (wchar_t c : maskText) {
                if (!((c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'))) {
                    return std::nullopt;
                }
            }

            const unsigned long long groupValue = wcstoull(groupText.c_str(), nullptr, 10);
            const unsigned long long maskValue = wcstoull(maskText.c_str(), nullptr, 16);
            if (groupValue > 0xFFFFull) {
                return std::nullopt;
            }
            result.push_back(GroupMask{static_cast<uint16_t>(groupValue), static_cast<uint64_t>(maskValue)});
        }
        if (end == text.size()) {
            break;
        }
        pos = end + 1;
    }

    return NormalizeSelection(std::move(result));
}

}  // namespace da
