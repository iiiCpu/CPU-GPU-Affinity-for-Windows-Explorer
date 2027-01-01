// AffinityProbe - small helper used by integration tests to observe process affinity and to
// exercise the thread limit hook. Reports key=value lines to a file (or stdout).
//
// The program deliberately imports only kernel32/user32-level APIs (no shell32), so on a clean
// system it starts with exactly one thread. That makes thread-limit tests deterministic.

#include "Console.h"
#include "StringUtil.h"

#include <windows.h>
#include <tlhelp32.h>

#include <string>
#include <vector>
#include <map>
#include <utility>

namespace {

struct Options {
    std::wstring outPath;
    int threads = 0;
    int threadsSecond = 0;  // Created after the first batch has exited (checks thread counter decrement).
    DWORD waitAffinityMs = 0;
};

struct AffinityState {
    DWORD_PTR processMask = 0;
    DWORD_PTR systemMask = 0;
    std::wstring groups;      // "0,1"
    std::wstring groupMasks;  // "0:0000000000000003;1:000000000000000F"
    DWORD affinityError = 0;
    DWORD groupError = 0;
    DWORD cpuSetCount = 0;
    DWORD threadCount = 0;
};

std::vector<std::wstring> SplitCommandLine(const wchar_t* commandLine) {
    std::vector<std::wstring> tokens;
    const wchar_t* p = commandLine;
    while (*p != L'\0') {
        while (*p == L' ' || *p == L'\t') {
            ++p;
        }
        if (*p == L'\0') {
            break;
        }
        std::wstring token;
        if (*p == L'"') {
            ++p;
            while (*p != L'\0' && *p != L'"') {
                if (*p == L'\\' && p[1] == L'"') {
                    token.push_back(L'"');
                    p += 2;
                    continue;
                }
                token.push_back(*p++);
            }
            if (*p == L'"') {
                ++p;
            }
        } else {
            while (*p != L'\0' && *p != L' ' && *p != L'\t') {
                token.push_back(*p++);
            }
        }
        tokens.push_back(std::move(token));
    }
    return tokens;
}

DWORD CountOwnThreads() {
    DWORD count = 0;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    const DWORD ownPid = GetCurrentProcessId();
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID == ownPid) {
                ++count;
            }
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return count;
}

DWORD QueryCpuSetCount() {
    using GetProcessDefaultCpuSetsFn = BOOL(WINAPI*)(HANDLE, PULONG, ULONG, PULONG);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto fn = kernel != nullptr ? reinterpret_cast<GetProcessDefaultCpuSetsFn>(
                                            GetProcAddress(kernel, "GetProcessDefaultCpuSets"))
                                      : nullptr;
    if (fn == nullptr) {
        return 0;
    }
    ULONG required = 0;
    fn(GetCurrentProcess(), nullptr, 0, &required);
    if (required == 0 || required > 4096) {
        return 0;
    }
    std::vector<ULONG> ids(required);
    ULONG written = 0;
    if (!fn(GetCurrentProcess(), ids.data(), required, &written)) {
        return 0;
    }
    return written;
}

std::wstring FormatGroupMasks(const unsigned long long masks[64], std::wstring& groups) {
    std::wstring groupText;
    std::wstring maskText;
    for (size_t group = 0; group < 64; ++group) {
        if (masks[group] == 0) {
            continue;
        }
        if (!groupText.empty()) {
            groupText.push_back(L',');
            maskText.push_back(L';');
        }
        groupText += std::to_wstring(group);
        wchar_t mask[32]{};
        swprintf_s(mask, L"%016llX", masks[group]);
        maskText += std::to_wstring(group) + L":" + mask;
    }
    groups = groupText;
    return maskText;
}

bool ReadCpuSetGroupMasks(std::wstring& groupMasks, std::wstring& groups, DWORD& error) {
    using GetProcessDefaultCpuSetsFn = BOOL(WINAPI*)(HANDLE, PULONG, ULONG, PULONG);
    using GetSystemCpuSetInformationFn = BOOL(WINAPI*)(PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto getProcessIds = kernel != nullptr
                                   ? reinterpret_cast<GetProcessDefaultCpuSetsFn>(
                                         GetProcAddress(kernel, "GetProcessDefaultCpuSets"))
                                   : nullptr;
    const auto getSystemInfo = kernel != nullptr
                                   ? reinterpret_cast<GetSystemCpuSetInformationFn>(
                                         GetProcAddress(kernel, "GetSystemCpuSetInformation"))
                                   : nullptr;
    if (getProcessIds == nullptr || getSystemInfo == nullptr) {
        error = ERROR_NOT_SUPPORTED;
        return false;
    }

    ULONG systemLength = 0;
    getSystemInfo(nullptr, 0, &systemLength, GetCurrentProcess(), 0);
    if (systemLength == 0 || systemLength > 16 * 1024 * 1024) {
        error = GetLastError() != ERROR_SUCCESS ? GetLastError() : ERROR_INVALID_DATA;
        return false;
    }
    std::vector<BYTE> buffer(systemLength);
    ULONG returned = systemLength;
    if (!getSystemInfo(reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()), systemLength, &returned,
                       GetCurrentProcess(), 0)) {
        error = GetLastError();
        return false;
    }

    std::map<ULONG, std::pair<UINT, UINT>> cpuSets;
    size_t offset = 0;
    while (offset + sizeof(SYSTEM_CPU_SET_INFORMATION) <= returned) {
        const auto* info = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (info->Size < sizeof(SYSTEM_CPU_SET_INFORMATION) || info->Size > returned - offset) {
            break;
        }
        if (info->Type == CpuSetInformation) {
            cpuSets[info->CpuSet.Id] = {info->CpuSet.Group, info->CpuSet.LogicalProcessorIndex};
        }
        offset += info->Size;
    }

    ULONG required = 0;
    getProcessIds(GetCurrentProcess(), nullptr, 0, &required);
    if (required == 0 || required > 4096) {
        error = GetLastError() != ERROR_SUCCESS ? GetLastError() : ERROR_INVALID_DATA;
        return false;
    }
    std::vector<ULONG> ids(required);
    ULONG written = 0;
    if (!getProcessIds(GetCurrentProcess(), ids.data(), required, &written)) {
        error = GetLastError();
        return false;
    }
    ids.resize(written);

    unsigned long long masks[64]{};
    for (ULONG id : ids) {
        const auto it = cpuSets.find(id);
        if (it == cpuSets.end() || it->second.first >= 64 || it->second.second >= 64) {
            error = ERROR_NOT_FOUND;
            return false;
        }
        masks[it->second.first] |= 1ull << it->second.second;
    }
    groupMasks = FormatGroupMasks(masks, groups);
    if (groupMasks.empty()) {
        error = ERROR_NOT_FOUND;
        return false;
    }
    error = ERROR_SUCCESS;
    return true;
}

bool ReadLegacyGroupMasks(DWORD_PTR processMask, DWORD affinityError, std::wstring& groupMasks,
                          std::wstring& groups, DWORD& error) {
    // GetProcessGroupAffinity returns group numbers. GroupCount is an input capacity, so initialize
    // it to the array capacity rather than passing zero.
    std::vector<USHORT> groupNumbers(64);
    USHORT count = static_cast<USHORT>(groupNumbers.size());
    if (!GetProcessGroupAffinity(GetCurrentProcess(), &count, groupNumbers.data())) {
        error = GetLastError();
        return false;
    }
    for (USHORT i = 0; i < count && i < groupNumbers.size(); ++i) {
        if (i != 0) {
            groups.push_back(L',');
        }
        groups += std::to_wstring(groupNumbers[i]);
    }
    if (count != 1 || affinityError != ERROR_SUCCESS) {
        error = count == 1 ? affinityError : ERROR_NOT_SUPPORTED;
        return false;
    }
    unsigned long long masks[64]{};
    masks[groupNumbers[0]] = static_cast<unsigned long long>(processMask);
    groupMasks = FormatGroupMasks(masks, groups);
    error = ERROR_SUCCESS;
    return !groupMasks.empty();
}

AffinityState ReadState() {
    AffinityState state;
    if (!GetProcessAffinityMask(GetCurrentProcess(), &state.processMask, &state.systemMask)) {
        state.affinityError = GetLastError();
    }

    if (!ReadCpuSetGroupMasks(state.groupMasks, state.groups, state.groupError) &&
        !ReadLegacyGroupMasks(state.processMask, state.affinityError, state.groupMasks, state.groups,
                              state.groupError)) {
        if (state.groupError == ERROR_SUCCESS) {
            state.groupError = ERROR_INVALID_DATA;
        }
        if (state.groupMasks.empty()) {
            state.groups = L"?";
        }
    }

    state.cpuSetCount = QueryCpuSetCount();
    state.threadCount = CountOwnThreads();
    return state;
}

DWORD WINAPI SleeperThread(LPVOID parameter) {
    Sleep(static_cast<DWORD>(reinterpret_cast<ULONG_PTR>(parameter)));
    return 0;
}

bool ParseOptions(const std::vector<std::wstring>& args, Options& options) {
    for (size_t i = 1; i < args.size(); ++i) {
        const std::wstring& arg = args[i];
        if (arg == L"--out" && i + 1 < args.size()) {
            options.outPath = args[++i];
        } else if (arg == L"--threads" && i + 1 < args.size()) {
            uint32_t value = 0;
            if (!da::ParseUInt32(args[++i], value) || value > 10000) {
                return false;
            }
            options.threads = static_cast<int>(value);
        } else if (arg == L"--threads-second" && i + 1 < args.size()) {
            uint32_t value = 0;
            if (!da::ParseUInt32(args[++i], value) || value > 10000) {
                return false;
            }
            options.threadsSecond = static_cast<int>(value);
        } else if (arg == L"--wait-affinity" && i + 1 < args.size()) {
            uint32_t value = 0;
            if (!da::ParseUInt32(args[++i], value) || value > 600000) {
                return false;
            }
            options.waitAffinityMs = value;
        } else {
            return false;
        }
    }
    return true;
}

void WriteReport(const Options& options, const std::wstring& report) {
    if (options.outPath.empty()) {
        da::WriteStandardOutput(report);
        return;
    }
    HANDLE file = CreateFileW(options.outPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    // UTF-8 with BOM so the report is readable by Windows PowerShell 5.1 and Notepad.
    std::string bytes("\xEF\xBB\xBF");
    bytes += da::WideToUtf8(report);
    DWORD written = 0;
    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    Options options;
    if (!ParseOptions(SplitCommandLine(GetCommandLineW()), options)) {
        return 2;
    }

    if (options.waitAffinityMs > 0) {
        Sleep(options.waitAffinityMs);
    }

    const AffinityState initial = ReadState();
    wchar_t mask[32]{};
    swprintf_s(mask, L"0x%016llX", static_cast<unsigned long long>(initial.processMask));
    wchar_t sysMask[32]{};
    swprintf_s(sysMask, L"0x%016llX", static_cast<unsigned long long>(initial.systemMask));

    std::wstring report;
    report += L"pid=" + std::to_wstring(GetCurrentProcessId()) + L"\r\n";
    report += L"mask=" + std::wstring(mask) + L"\r\n";
    report += L"sysmask=" + std::wstring(sysMask) + L"\r\n";
    report += L"groups=" + initial.groups + L"\r\n";
    report += L"group_masks=" + initial.groupMasks + L"\r\n";
    report += L"affinity_error=" + std::to_wstring(initial.affinityError) + L"\r\n";
    report += L"group_error=" + std::to_wstring(initial.groupError) + L"\r\n";
    report += L"cpusets=" + std::to_wstring(initial.cpuSetCount) + L"\r\n";
    report += L"threads=" + std::to_wstring(initial.threadCount) + L"\r\n";

    DWORD firstError = 0;
    DWORD waitError = 0;
    if (options.threads > 0) {
        std::vector<HANDLE> handles;
        handles.reserve(static_cast<size_t>(options.threads));
        for (int i = 0; i < options.threads; ++i) {
            // Keep each thread alive long enough that all creations happen while earlier ones exist.
            HANDLE thread = CreateThread(nullptr, 0, SleeperThread, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(700)), 0,
                                         nullptr);
            if (thread != nullptr) {
                handles.push_back(thread);
            } else if (firstError == 0) {
                firstError = GetLastError();
            }
        }
        // Let every created thread reach the loader's THREAD_ATTACH path before reporting.
        Sleep(250);
        const DWORD afterCount = CountOwnThreads();
        report += L"created=" + std::to_wstring(handles.size()) + L"\r\n";
        report += L"failed=" + std::to_wstring(static_cast<size_t>(options.threads) - handles.size()) + L"\r\n";
        report += L"first_error=" + std::to_wstring(firstError) + L"\r\n";
        report += L"threads_after=" + std::to_wstring(afterCount) + L"\r\n";

        // WaitForMultipleObjects accepts at most MAXIMUM_WAIT_OBJECTS handles. Waiting individually
        // works for the larger stress cases too and lets us report timeout/failure explicitly.
        for (HANDLE thread : handles) {
            const DWORD result = WaitForSingleObject(thread, 10000);
            if (result != WAIT_OBJECT_0 && waitError == 0) {
                waitError = result == WAIT_FAILED ? GetLastError() : static_cast<DWORD>(result);
            }
            CloseHandle(thread);
        }
        report += L"wait_error=" + std::to_wstring(waitError) + L"\r\n";
    }

    if (options.threadsSecond > 0) {
        // Give the loader time to deliver DLL_THREAD_DETACH for every thread of the first batch.
        Sleep(250);
        size_t created = 0;
        DWORD secondError = 0;
        DWORD secondWaitError = 0;
        for (int i = 0; i < options.threadsSecond; ++i) {
            HANDLE thread = CreateThread(nullptr, 0, SleeperThread, reinterpret_cast<LPVOID>(static_cast<ULONG_PTR>(150)), 0,
                                         nullptr);
            if (thread != nullptr) {
                ++created;
                const DWORD result = WaitForSingleObject(thread, 5000);
                if (result != WAIT_OBJECT_0 && secondWaitError == 0) {
                    secondWaitError = result == WAIT_FAILED ? GetLastError() : static_cast<DWORD>(result);
                }
                CloseHandle(thread);
            } else if (secondError == 0) {
                secondError = GetLastError();
            }
        }
        report += L"second_created=" + std::to_wstring(created) + L"\r\n";
        report += L"second_failed=" + std::to_wstring(static_cast<size_t>(options.threadsSecond) - created) + L"\r\n";
        report += L"second_error=" + std::to_wstring(secondError) + L"\r\n";
        report += L"second_wait_error=" + std::to_wstring(secondWaitError) + L"\r\n";
    }

    WriteReport(options, report);
    return 0;
}
