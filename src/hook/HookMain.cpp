// DeviceAffinityHook - enforces the per-process thread limit inside a process started by
// DeviceAffinityLauncher. The DLL is loaded into the suspended target before its entry point
// runs and inline-hooks ntdll!NtCreateThreadEx through MinHook (BSD-2-Clause, see
// third_party/minhook/LICENSE.txt).

#include <windows.h>
#include <winternl.h>

#include <MinHook.h>

#include <new>

#include "Log.h"
#include "Types.h"

namespace {

constexpr NTSTATUS kStatusTooManyThreads = static_cast<NTSTATUS>(0xC0000129L);
constexpr NTSTATUS kStatusNoMemory = static_cast<NTSTATUS>(0xC0000017L);

using NtCreateThreadExFn = NTSTATUS(NTAPI*)(PHANDLE threadHandle, ACCESS_MASK desiredAccess,
                                            POBJECT_ATTRIBUTES objectAttributes, HANDLE processHandle,
                                            PVOID startRoutine, PVOID argument, ULONG createFlags, SIZE_T zeroBits,
                                            SIZE_T stackSize, SIZE_T maximumStackSize, PVOID attributeList);

NtCreateThreadExFn g_original = nullptr;
volatile LONG g_threadCount = 0;  // Includes the main thread and every live hooked thread.
LONG g_limit = 0;

LONG AtomicRead(volatile LONG* value) {
    return InterlockedCompareExchange(value, 0, 0);
}

bool IsCurrentProcess(HANDLE processHandle) {
    if (processHandle == nullptr) {
        return false;
    }
    if (processHandle == GetCurrentProcess()) {
        return true;
    }
    const DWORD processId = GetProcessId(processHandle);
    return processId != 0 && processId == GetCurrentProcessId();
}

struct HookedThreadContext {
    PVOID startRoutine;
    PVOID argument;
};

// The wrapper owns one counter reservation. Releasing it in __finally covers normal returns and
// SEH unwinding without relying on DLL_THREAD_DETACH, thread IDs, or loader notifications.
DWORD WINAPI HookedThreadStart(LPVOID parameter) {
    auto* context = static_cast<HookedThreadContext*>(parameter);
    const PVOID startRoutine = context->startRoutine;
    const PVOID argument = context->argument;
    delete context;

    __try {
        return reinterpret_cast<LPTHREAD_START_ROUTINE>(startRoutine)(argument);
    } __finally {
        InterlockedDecrement(&g_threadCount);
    }
}

void Log(const wchar_t* message) {
    da::LogLine(L"hook", message);
}

NTSTATUS NTAPI HookedNtCreateThreadEx(PHANDLE threadHandle, ACCESS_MASK desiredAccess,
                                      POBJECT_ATTRIBUTES objectAttributes, HANDLE processHandle, PVOID startRoutine,
                                      PVOID argument, ULONG createFlags, SIZE_T zeroBits, SIZE_T stackSize,
                                      SIZE_T maximumStackSize, PVOID attributeList) {
    // A thread created in another process has no wrapper in this process and must not affect its
    // local counter.
    if (!IsCurrentProcess(processHandle)) {
        return g_original(threadHandle, desiredAccess, objectAttributes, processHandle, startRoutine, argument,
                          createFlags, zeroBits, stackSize, maximumStackSize, attributeList);
    }

    auto* context = new (std::nothrow) HookedThreadContext{startRoutine, argument};
    if (context == nullptr) {
        return kStatusNoMemory;
    }

    // Reserve a slot atomically so concurrent thread creations cannot overshoot the limit. The
    // wrapper releases this reservation when the new thread finishes.
    for (;;) {
        const LONG current = AtomicRead(&g_threadCount);
        if (current >= g_limit) {
            delete context;
            return kStatusTooManyThreads;
        }
        if (InterlockedCompareExchange(&g_threadCount, current + 1, current) == current) {
            break;
        }
    }

    const NTSTATUS status = g_original(threadHandle, desiredAccess, objectAttributes, processHandle,
                                       reinterpret_cast<PVOID>(&HookedThreadStart), context, createFlags, zeroBits,
                                       stackSize, maximumStackSize, attributeList);
    if (status < 0) {
        delete context;
        InterlockedDecrement(&g_threadCount);
    }
    return status;
}

void SignalReady() {
    wchar_t name[256]{};
    const DWORD length = GetEnvironmentVariableW(da::kHookReadyEventEnvVar, name, static_cast<DWORD>(std::size(name)));
    if (length >= std::size(name)) {
        Log(L"Ready event name is too long");
        return;
    }
    if (length == 0) {
        // Compatibility with an older launcher that only supplied the PID-based name.
        swprintf_s(name, L"%s%lu", da::kHookReadyEventPrefix, static_cast<unsigned long>(GetCurrentProcessId()));
    }
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
    if (event != nullptr) {
        SetEvent(event);
        CloseHandle(event);
    } else {
        Log(L"Ready event not found (launcher did not create it?)");
    }
}

bool ParseLimit(const wchar_t* text, LONG& limit) {
    if (text == nullptr || text[0] == L'\0') {
        return false;
    }
    unsigned long long value = 0;
    for (const wchar_t* p = text; *p != L'\0'; ++p) {
        if (*p < L'0' || *p > L'9') {
            return false;
        }
        const unsigned long long digit = static_cast<unsigned long long>(*p - L'0');
        if (value > (da::kMaxAllowedThreadLimit - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    if (value == 0) {
        return false;
    }
    limit = static_cast<LONG>(value);
    return true;
}

void InstallHook() {
    wchar_t limitText[32]{};
    const DWORD length = GetEnvironmentVariableW(da::kThreadLimitEnvVar, limitText, static_cast<DWORD>(std::size(limitText)));
    if (length == 0 || length >= std::size(limitText)) {
        return;  // No limit was requested for this process.
    }

    LONG limit = 0;
    if (!ParseLimit(limitText, limit)) {
        Log(L"Invalid DEVICE_AFFINITY_THREAD_LIMIT value; hook not installed");
        return;
    }

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll == nullptr) {
        Log(L"ntdll.dll is not loaded; hook not installed");
        return;
    }
    FARPROC target = GetProcAddress(ntdll, "NtCreateThreadEx");
    if (target == nullptr) {
        Log(L"ntdll!NtCreateThreadEx was not found; hook not installed");
        return;
    }

    g_limit = limit;
    g_threadCount = 1;  // The main thread already exists (a synthetic, untracked reservation).

    MH_STATUS status = MH_Initialize();
    if (status != MH_OK) {
        Log(L"MH_Initialize failed");
        return;
    }
    status = MH_CreateHook(reinterpret_cast<LPVOID>(target), reinterpret_cast<LPVOID>(&HookedNtCreateThreadEx),
                           reinterpret_cast<LPVOID*>(&g_original));
    if (status != MH_OK) {
        Log(L"MH_CreateHook failed");
        MH_Uninitialize();
        return;
    }
    status = MH_EnableHook(reinterpret_cast<LPVOID>(target));
    if (status != MH_OK) {
        Log(L"MH_EnableHook failed");
        MH_RemoveHook(reinterpret_cast<LPVOID>(target));
        MH_Uninitialize();
        return;
    }

    wchar_t message[96]{};
    swprintf_s(message, L"NtCreateThreadEx hooked, thread limit = %ld", limit);
    Log(message);
    SignalReady();
}

}  // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        // Counter release is handled by HookedThreadStart, so thread notifications are unnecessary.
        DisableThreadLibraryCalls(instance);
        InstallHook();
    }
    return TRUE;
}
