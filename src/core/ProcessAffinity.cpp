#include "ProcessAffinity.h"

#include "ErrorText.h"

#include <tlhelp32.h>

#include <algorithm>
#include <limits>
#include <vector>

namespace da {

namespace {

using GetSystemCpuSetInformationFn = BOOL(WINAPI*)(PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);
using SetProcessDefaultCpuSetsFn = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);
using SetThreadSelectedCpuSetsFn = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);

struct CpuSetApis {
    GetSystemCpuSetInformationFn getSystemCpuSetInformation = nullptr;
    SetProcessDefaultCpuSetsFn setProcessDefaultCpuSets = nullptr;
    SetThreadSelectedCpuSetsFn setThreadSelectedCpuSets = nullptr;

    bool Available() const {
        return getSystemCpuSetInformation != nullptr && setProcessDefaultCpuSets != nullptr &&
               setThreadSelectedCpuSets != nullptr;
    }
};

CpuSetApis LoadCpuSetApis() {
    static CpuSetApis apis = [] {
        CpuSetApis result;
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        if (kernel != nullptr) {
            result.getSystemCpuSetInformation =
                reinterpret_cast<GetSystemCpuSetInformationFn>(GetProcAddress(kernel, "GetSystemCpuSetInformation"));
            result.setProcessDefaultCpuSets =
                reinterpret_cast<SetProcessDefaultCpuSetsFn>(GetProcAddress(kernel, "SetProcessDefaultCpuSets"));
            result.setThreadSelectedCpuSets =
                reinterpret_cast<SetThreadSelectedCpuSetsFn>(GetProcAddress(kernel, "SetThreadSelectedCpuSets"));
        }
        return result;
    }();
    return apis;
}

void SetError(std::wstring* error, const wchar_t* what, DWORD code) {
    if (error != nullptr) {
        *error = std::wstring(what) + L": " + FormatWin32Error(code);
    }
}

struct CpuSetEntry {
    uint16_t group = 0;
    uint8_t index = 0;
    ULONG id = 0;
};

std::vector<CpuSetEntry> EnumerateCpuSets(const CpuSetApis& apis, std::wstring* error) {
    std::vector<CpuSetEntry> result;
    if (!apis.Available()) {
        return result;
    }

    ULONG length = 0;
    apis.getSystemCpuSetInformation(nullptr, 0, &length, GetCurrentProcess(), 0);
    if (length == 0) {
        SetError(error, L"Не удалось получить таблицу CPU sets", GetLastError());
        return result;
    }

    std::vector<BYTE> buffer(length);
    ULONG returned = length;
    if (!apis.getSystemCpuSetInformation(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()), length,
                                         &returned, GetCurrentProcess(), 0)) {
        SetError(error, L"Не удалось получить таблицу CPU sets", GetLastError());
        return result;
    }

    size_t offset = 0;
    while (offset + sizeof(SYSTEM_CPU_SET_INFORMATION) <= returned) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Size == 0) {
            break;
        }
        if (info->Type == CpuSetInformation) {
            result.push_back(CpuSetEntry{info->CpuSet.Group, info->CpuSet.LogicalProcessorIndex, info->CpuSet.Id});
        }
        if (offset + info->Size > returned) {
            break;
        }
        offset += info->Size;
    }
    return result;
}

bool MapSelectionToCpuSetIds(const AffinitySelection& selection, const CpuSetApis& apis, std::vector<ULONG>& ids,
                             std::wstring* error) {
    if (!apis.Available()) {
        if (error != nullptr) {
            *error = L"Выбор процессоров из нескольких групп требует Windows 10 2004 или новее (CPU sets).";
        }
        return false;
    }

    const std::vector<CpuSetEntry> entries = EnumerateCpuSets(apis, error);
    if (entries.empty()) {
        if (error != nullptr && error->empty()) {
            *error = L"Не удалось сопоставить процессоры с CPU sets.";
        }
        return false;
    }

    ids.clear();
    for (const GroupMask& item : NormalizeSelection(selection)) {
        for (uint32_t bit = 0; bit < 64; ++bit) {
            if ((item.mask & (1ull << bit)) == 0) {
                continue;
            }
            const auto it = std::find_if(entries.begin(), entries.end(), [&](const CpuSetEntry& entry) {
                return entry.group == item.group && entry.index == static_cast<uint8_t>(bit);
            });
            if (it == entries.end()) {
                if (error != nullptr) {
                    *error = L"Не удалось найти CPU set для процессора " +
                             std::to_wstring(static_cast<uint32_t>(item.group) * 64u + bit) + L".";
                }
                return false;
            }
            ids.push_back(it->id);
        }
    }
    return !ids.empty();
}

bool SelectionFitsSingleGroup(const AffinitySelection& selection, bool& useMask, uint16_t& group, uint64_t& mask) {
    const AffinitySelection normalized = NormalizeSelection(selection);
    if (normalized.size() == 1) {
        useMask = true;
        group = normalized[0].group;
        mask = normalized[0].mask;
        return true;
    }
    useMask = false;
    return false;
}

bool MaskFitsDWORDPtr(uint64_t mask) {
    return mask <= static_cast<uint64_t>(std::numeric_limits<DWORD_PTR>::max());
}

bool GetProcessSingleGroup(HANDLE process, uint16_t& group) {
    // GroupCount is both the input capacity and the output element count. GroupArray contains
    // processor group numbers (not GROUP_AFFINITY records).
    std::vector<USHORT> groups(64);
    USHORT count = static_cast<USHORT>(groups.size());
    if (!GetProcessGroupAffinity(process, &count, groups.data())) {
        const DWORD error = GetLastError();
        if (error != ERROR_INSUFFICIENT_BUFFER || count == 0) {
            return false;
        }
        groups.resize(count);
        USHORT capacity = count;
        if (!GetProcessGroupAffinity(process, &capacity, groups.data())) {
            return false;
        }
        count = capacity;
    }
    if (count != 1) {
        return false;
    }
    group = groups[0];
    return true;
}

}  // namespace

#ifndef NDEBUG
bool ProcessAffinityMaskFits(uint64_t mask) {
    return MaskFitsDWORDPtr(mask);
}
#endif

bool IsCpuSetApiAvailable() {
    return LoadCpuSetApis().Available();
}

bool ApplyAffinityToSuspendedProcess(HANDLE process, HANDLE primaryThread, const AffinitySelection& selection,
                                     std::wstring* error) {
    const AffinitySelection normalized = NormalizeSelection(selection);
    if (normalized.empty()) {
        return true;
    }

    bool useMask = false;
    uint16_t selectedGroup = 0;
    uint64_t mask = 0;
    SelectionFitsSingleGroup(normalized, useMask, selectedGroup, mask);
    uint16_t processGroup = 0;
    if (useMask && MaskFitsDWORDPtr(mask) && GetProcessSingleGroup(process, processGroup) &&
        processGroup == selectedGroup) {
        if (SetProcessAffinityMask(process, static_cast<DWORD_PTR>(mask))) {
            return true;
        }
        SetError(error, L"Не удалось задать маску привязки процесса", GetLastError());
        return false;
    }

    // Selection covers other groups: use CPU sets so the process can span processor groups.
    const CpuSetApis apis = LoadCpuSetApis();
    std::vector<ULONG> ids;
    if (!MapSelectionToCpuSetIds(normalized, apis, ids, error)) {
        return false;
    }
    if (!apis.setProcessDefaultCpuSets(process, ids.data(), static_cast<ULONG>(ids.size()))) {
        SetError(error, L"Не удалось задать CPU sets процесса", GetLastError());
        return false;
    }
    if (primaryThread != nullptr &&
        !apis.setThreadSelectedCpuSets(primaryThread, ids.data(), static_cast<ULONG>(ids.size()))) {
        SetError(error, L"Не удалось задать CPU sets основного потока", GetLastError());
        return false;
    }
    return true;
}

bool ApplyAffinityToRunningProcess(HANDLE process, DWORD processId, const AffinitySelection& selection,
                                   std::wstring* error) {
    const AffinitySelection normalized = NormalizeSelection(selection);
    if (normalized.empty()) {
        return true;
    }

    bool useMask = false;
    uint16_t selectedGroup = 0;
    uint64_t mask = 0;
    SelectionFitsSingleGroup(normalized, useMask, selectedGroup, mask);
    uint16_t processGroup = 0;
    if (useMask && MaskFitsDWORDPtr(mask) && GetProcessSingleGroup(process, processGroup) &&
        processGroup == selectedGroup) {
        if (SetProcessAffinityMask(process, static_cast<DWORD_PTR>(mask))) {
            return true;
        }
        SetError(error, L"Не удалось задать маску привязки процесса", GetLastError());
        return false;
    }

    const CpuSetApis apis = LoadCpuSetApis();
    std::vector<ULONG> ids;
    if (!MapSelectionToCpuSetIds(normalized, apis, ids, error)) {
        return false;
    }
    if (!apis.setProcessDefaultCpuSets(process, ids.data(), static_cast<ULONG>(ids.size()))) {
        SetError(error, L"Не удалось задать CPU sets процесса", GetLastError());
        return false;
    }

    // Update existing threads. New threads will inherit the process default CPU sets, but an
    // existing thread that could not be updated must be reported to the caller.
    bool allUpdated = true;
    std::wstring firstError;
    auto recordError = [&](const wchar_t* what, DWORD code) {
        if (allUpdated) {
            SetError(&firstError, what, code);
        }
        allUpdated = false;
    };

    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        SetError(error, L"Не удалось создать снимок потоков процесса", GetLastError());
        return false;
    }

    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID != processId) {
                continue;
            }
            const DWORD access = THREAD_SET_INFORMATION | THREAD_QUERY_INFORMATION | THREAD_SET_LIMITED_INFORMATION;
            HANDLE thread = OpenThread(access, FALSE, entry.th32ThreadID);
            if (thread == nullptr) {
                recordError(L"Не удалось открыть поток процесса", GetLastError());
                continue;
            }
            if (!apis.setThreadSelectedCpuSets(thread, ids.data(), static_cast<ULONG>(ids.size()))) {
                recordError(L"Не удалось задать CPU sets потоку процесса", GetLastError());
            }
            CloseHandle(thread);
        } while (Thread32Next(snapshot, &entry));
        const DWORD enumerationError = GetLastError();
        if (enumerationError != ERROR_NO_MORE_FILES) {
            recordError(L"Не удалось перечислить потоки процесса", enumerationError);
        }
    } else {
        const DWORD enumerationError = GetLastError();
        if (enumerationError != ERROR_NO_MORE_FILES) {
            recordError(L"Не удалось начать перечисление потоков процесса", enumerationError);
        }
    }
    CloseHandle(snapshot);

    if (!allUpdated && error != nullptr) {
        *error = firstError;
    }
    return allUpdated;
}

}  // namespace da
