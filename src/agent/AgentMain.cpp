// DeviceAffinityAgent - per-user background helper that applies saved CPU affinity to newly
// created processes. It never touches processes that already existed when the agent started.

#include "Capabilities.h"
#include "Log.h"
#include "PathUtil.h"
#include "ProcessAffinity.h"
#include "Settings.h"
#include "StringUtil.h"
#include "Types.h"

#include <windows.h>
#include <tlhelp32.h>

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace da;

constexpr DWORD kPollIntervalMs = 80;
constexpr wchar_t kWindowClassName[] = L"DeviceAffinityAgentHiddenWindow";

std::optional<std::set<DWORD>> SnapshotProcessIds() {
    std::set<DWORD> pids;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (!Process32FirstW(snapshot, &entry)) {
        const DWORD error = GetLastError();
        CloseHandle(snapshot);
        if (error == ERROR_NO_MORE_FILES) {
            return pids;  // A valid but empty snapshot.
        }
        return std::nullopt;
    }
    do {
        pids.insert(entry.th32ProcessID);
    } while (Process32NextW(snapshot, &entry));
    const DWORD error = GetLastError();
    CloseHandle(snapshot);
    if (error != ERROR_NO_MORE_FILES) {
        return std::nullopt;
    }
    return pids;
}

std::wstring QueryProcessPath(HANDLE process) {
    std::vector<wchar_t> buffer(32768, L'\0');
    DWORD size = static_cast<DWORD>(buffer.size());
    if (!QueryFullProcessImageNameW(process, 0, buffer.data(), &size)) {
        return std::wstring();
    }
    buffer.resize(size);
    return CanonicalizePath(buffer.data());
}

void ProcessNewProcess(DWORD pid, DWORD ownPid, const CpuTopology& topology, const SettingsStore& store) {
    if (pid == ownPid || pid == 0 || pid == 4) {
        return;
    }

    // Open with exactly the rights needed for affinity and image path query. Many system
    // processes deny access; those are skipped silently.
    HANDLE process = OpenProcess(PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION,
                                 FALSE, pid);
    if (process == nullptr) {
        return;
    }

    const std::wstring path = QueryProcessPath(process);
    if (!path.empty()) {
        AppSettings settings;
        std::wstring error;
        if (store.Load(path, topology, settings, &error) && !settings.affinity.empty()) {
            if (ApplyAffinityToRunningProcess(process, pid, settings.affinity, &error)) {
                LogLine(L"agent", L"Applied affinity to pid " + std::to_wstring(pid) + L": " + path + L" -> " +
                                       SerializeSelection(settings.affinity));
            } else {
                LogLine(L"agent", L"Failed to apply affinity to pid " + std::to_wstring(pid) + L": " + path + L": " +
                                       error);
            }
        }
    }
    CloseHandle(process);
}

LRESULT CALLBACK AgentWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_ENDSESSION:
        case WM_CLOSE:
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kAgentMutexName);
    if (mutex == nullptr) {
        return 1;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;  // Another agent instance is already running.
    }

    int exitCode = 0;
    const Capabilities capabilities = DetectCapabilities();
    if (!capabilities.features.cpuAffinity) {
        LogLine(L"agent", L"CPU affinity is not applicable on this system; agent exits");
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 0;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = AgentWindowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kWindowClassName;
    RegisterClassExW(&windowClass);

    // A hidden top-level window receives WM_ENDSESSION/WM_QUERYENDSESSION during logoff.
    HWND window = CreateWindowExW(0, kWindowClassName, L"DeviceAffinityAgent", WS_OVERLAPPED, 0, 0, 0, 0, nullptr,
                                  nullptr, instance, nullptr);
    if (window == nullptr) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
        return 1;
    }

    const DWORD ownPid = GetCurrentProcessId();
    const SettingsStore store;

    // Processes that already exist when the agent starts are deliberately ignored. If the first
    // snapshot fails, the first valid snapshot becomes a baseline without applying anything.
    std::set<DWORD> knownPids;
    bool haveBaseline = false;
    bool snapshotFailureLogged = false;
    auto initialSnapshot = SnapshotProcessIds();
    if (initialSnapshot) {
        knownPids = std::move(*initialSnapshot);
        haveBaseline = true;
        LogLine(L"agent", L"Started, pid=" + std::to_wstring(ownPid) + L", existing processes=" +
                               std::to_wstring(knownPids.size()));
    } else {
        snapshotFailureLogged = true;
        LogLine(L"agent", L"Started, pid=" + std::to_wstring(ownPid) + L", initial process snapshot failed");
    }

    bool running = true;
    while (running) {
        const DWORD waitResult = MsgWaitForMultipleObjects(0, nullptr, FALSE, kPollIntervalMs, QS_ALLINPUT);
        if (waitResult == WAIT_OBJECT_0) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    running = false;
                    break;
                }
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (!running) {
                break;
            }
        }

        auto currentSnapshot = SnapshotProcessIds();
        if (!currentSnapshot) {
            if (!snapshotFailureLogged) {
                LogLine(L"agent", L"Process snapshot failed; retaining the last valid baseline");
                snapshotFailureLogged = true;
            }
            continue;
        }
        snapshotFailureLogged = false;
        if (!haveBaseline) {
            knownPids = std::move(*currentSnapshot);
            haveBaseline = true;
            LogLine(L"agent", L"Established process baseline after a snapshot failure; existing processes=" +
                                   std::to_wstring(knownPids.size()));
            continue;
        }
        for (DWORD pid : *currentSnapshot) {
            if (knownPids.find(pid) == knownPids.end()) {
                ProcessNewProcess(pid, ownPid, capabilities.cpu, store);
            }
        }
        knownPids = std::move(*currentSnapshot);
    }

    LogLine(L"agent", L"Stopped");
    DestroyWindow(window);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return exitCode;
}
