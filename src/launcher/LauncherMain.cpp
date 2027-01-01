#include "Capabilities.h"
#include "Console.h"
#include "EnvBlock.h"
#include "Localization.h"
#include "LaunchOptions.h"
#include "Log.h"
#include "PathUtil.h"
#include "ProcessAffinity.h"
#include "Settings.h"
#include "StringUtil.h"
#include "ErrorText.h"
#include "da_config.h"

#include <windows.h>
#include <objbase.h>
#include <winnt.h>

#include <string>
#include <vector>

namespace {

using namespace da;

constexpr DWORD kInjectionTimeoutMs = 10000;
constexpr DWORD kHookReadyTimeoutMs = 1500;

bool HasNoUiFlag() {
#ifndef NDEBUG
    wchar_t value[8]{};
    return GetEnvironmentVariableW(L"DEVICE_AFFINITY_NO_UI", value, static_cast<DWORD>(std::size(value))) > 0 &&
           value[0] != L'0';
#else
    return false;  // Test-only environment override is not compiled into Release.
#endif
}

void ReportError(const std::wstring& message, bool quiet,
                 const std::vector<std::wstring>& dynamicValues = {}) {
    // Keep the diagnostic log in the original technical language. The user-facing console and
    // message box use the same localized text, with dynamic paths copied verbatim.
    LogLine(L"launcher", L"ERROR: " + message);
    if (quiet) {
        return;
    }
    const std::wstring localized = LocalizeTextPreservingDynamic(message, dynamicValues);
    WriteStandardErrorRaw(localized + L"\r\n");
    if (!HasNoUiFlag()) {
        const std::wstring caption = LocalizeText(L"Привязка устройств");
        ::MessageBoxW(nullptr, localized.c_str(), caption.c_str(), MB_OK | MB_ICONERROR);
    }
}

void PrintUsage() {
    WriteStandardOutput(
        L"DeviceAffinityLauncher — запуск приложения с сохранёнными привязкой CPU и лимитом потоков.\n"
        L"\n"
        L"Использование:\n"
        L"  DeviceAffinityLauncher.exe [--wait] [--quiet] <app.exe | shortcut.lnk> [аргументы приложения...]\n"
        L"\n"
        L"  --wait    дождаться завершения приложения и вернуть его код выхода;\n"
        L"  --quiet   не показывать окна с сообщениями об ошибках.\n"
        L"\n"
        L"Настройки берутся из HKCU\\Software\\DeviceAffinity\\Applications по полному пути к .exe.\n");
}

std::wstring MakeHookReadyEventName() {
#ifndef NDEBUG
    // Integration tests use a deterministic name to verify the ERROR_ALREADY_EXISTS path.
    wchar_t testName[256]{};
    const DWORD testLength = GetEnvironmentVariableW(L"DEVICE_AFFINITY_TEST_HOOK_READY_EVENT", testName,
                                                      static_cast<DWORD>(std::size(testName)));
    if (testLength > 0 && testLength < std::size(testName)) {
        return testName;
    }
#endif

    GUID guid{};
    if (CoCreateGuid(&guid) == S_OK) {
        wchar_t text[39]{};
        if (StringFromGUID2(guid, text, static_cast<int>(std::size(text))) > 0) {
            return std::wstring(kHookReadyEventPrefix) + text;
        }
    }

    // CoCreateGuid should not fail in normal operation. Keep a unique fallback, and the launcher
    // still rejects an already-existing event rather than trusting it.
    static volatile LONG counter = 0;
    return std::wstring(kHookReadyEventPrefix) + std::to_wstring(GetCurrentProcessId()) + L"_" +
           std::to_wstring(GetTickCount64()) + L"_" + std::to_wstring(InterlockedIncrement(&counter));
}

// Injects LoadLibraryW(hookDllPath) into the suspended target. The hook DLL signals readyEvent
// after NtCreateThreadEx has been hooked, so success does not depend on the module handle value.
bool InjectHookDll(HANDLE process, DWORD processId, const std::wstring& hookDllPath, HANDLE readyEvent,
                   std::wstring* error) {
    const SIZE_T pathBytes = (hookDllPath.size() + 1) * sizeof(wchar_t);
    void* remotePath = VirtualAllocEx(process, nullptr, pathBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (remotePath == nullptr) {
        if (error != nullptr) {
            *error = L"Не удалось выделить память в целевом процессе: " + FormatWin32Error(GetLastError());
        }
        return false;
    }

    SIZE_T written = 0;
    if (!WriteProcessMemory(process, remotePath, hookDllPath.c_str(), pathBytes, &written) || written != pathBytes) {
        if (error != nullptr) {
            *error = L"Не удалось записать путь к DLL перехвата в целевой процесс: " + FormatWin32Error(GetLastError());
        }
        VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
        return false;
    }

    const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
    const auto loadLibrary = kernel32 != nullptr
                                 ? reinterpret_cast<LPTHREAD_START_ROUTINE>(GetProcAddress(kernel32, "LoadLibraryW"))
                                 : nullptr;
    if (loadLibrary == nullptr) {
        if (error != nullptr) {
            *error = L"Не удалось найти LoadLibraryW в kernel32.dll.";
        }
        VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
        return false;
    }

    HANDLE thread = CreateRemoteThread(process, nullptr, 0, loadLibrary, remotePath, 0, nullptr);
    if (thread == nullptr) {
        if (error != nullptr) {
            *error = L"Не удалось создать удалённый поток для загрузки DLL перехвата: " + FormatWin32Error(GetLastError());
        }
        VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);
        return false;
    }

    const DWORD waitResult = WaitForSingleObject(thread, kInjectionTimeoutMs);
    if (waitResult != WAIT_OBJECT_0) {
        if (error != nullptr) {
            *error = L"Загрузка DLL перехвата в целевой процесс не завершилась вовремя.";
        }
        CloseHandle(thread);
        // The remote thread may still be using remotePath. Do not free it here; the caller
        // terminates the suspended process, which releases all of its memory.
        return false;
    }

    DWORD exitCode = 0;
    const bool gotExitCode = GetExitCodeThread(thread, &exitCode) != FALSE;
    const DWORD exitCodeError = gotExitCode ? ERROR_SUCCESS : GetLastError();
    CloseHandle(thread);
    VirtualFreeEx(process, remotePath, 0, MEM_RELEASE);

    if (!gotExitCode) {
        if (error != nullptr) {
            *error = L"Не удалось получить результат удаленного потока загрузки DLL: " +
                     FormatWin32Error(exitCodeError);
        }
        return false;
    }

    // The remote thread calls LoadLibraryW, so a zero exit code means the DLL was not loaded.
    // A non-zero exit code alone is not enough: the DLL may have loaded but failed to install the hook.
    if (exitCode == 0) {
        if (error != nullptr) {
            *error = L"Не удалось загрузить DLL перехвата в целевой процесс (LoadLibraryW вернул NULL). Проверьте, "
                     L"что разрядность DLL совпадает с разрядностью приложения.";
        }
        LogLine(L"launcher", L"Injection LoadLibraryW failed for pid " + std::to_wstring(processId) + L": " +
                                 hookDllPath);
        return false;
    }

    const DWORD readyResult = WaitForSingleObject(readyEvent, kHookReadyTimeoutMs);
    if (readyResult != WAIT_OBJECT_0) {
        if (error != nullptr) {
            *error = L"DLL перехвата загружена, но не смогла установить перехват NtCreateThreadEx. Лимит потоков "
                     L"не может быть применён.";
        }
        LogLine(L"launcher", L"Hook ready event was not signaled for pid " + std::to_wstring(processId));
        return false;
    }
    return true;
}

bool LaunchTarget(const ResolvedTarget& target, const AffinitySelection& affinity, uint32_t threadLimit,
                  const std::wstring& hookDllPath, bool wait, DWORD& exitCode, std::wstring* error) {
    exitCode = 1;

    std::wstring readyEventName;
    if (threadLimit > 0) {
        readyEventName = MakeHookReadyEventName();
    }
    std::vector<wchar_t> envBlock = BuildChildEnvironmentBlock(threadLimit, readyEventName);
    std::wstring commandLine = BuildCommandLine(target.exePath, target.arguments);
    const std::wstring workingDirectory =
        target.workingDirectory.empty() ? ParentDirectory(target.exePath) : target.workingDirectory;

    std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
    mutableCommandLine.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = static_cast<WORD>(target.showCommand);
    PROCESS_INFORMATION processInfo{};

    LogLine(L"launcher", L"CreateProcess: " + commandLine + L" | affinity=" + SerializeSelection(affinity) +
                             L" | limit=" + std::to_wstring(threadLimit) + L" | cwd=" + workingDirectory);

    const BOOL created = CreateProcessW(target.exePath.c_str(), mutableCommandLine.data(), nullptr, nullptr, FALSE,
                                        CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, envBlock.data(),
                                        workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup,
                                        &processInfo);
    if (!created) {
        if (error != nullptr) {
            *error = L"Не удалось запустить «" + target.exePath + L"»: " + FormatWin32Error(GetLastError());
        }
        return false;
    }

    auto fail = [&](const std::wstring& message) {
        if (error != nullptr) {
            *error = message;
        }
        TerminateProcess(processInfo.hProcess, 1);
        WaitForSingleObject(processInfo.hProcess, 5000);
        CloseHandle(processInfo.hThread);
        CloseHandle(processInfo.hProcess);
        return false;
    };

    if (!affinity.empty()) {
        std::wstring affinityError;
        if (!ApplyAffinityToSuspendedProcess(processInfo.hProcess, processInfo.hThread, affinity, &affinityError)) {
            return fail(L"Не удалось применить привязку CPU: " + affinityError);
        }
    }

    HANDLE readyEvent = nullptr;
    if (threadLimit > 0) {
        SetLastError(ERROR_SUCCESS);
        readyEvent = CreateEventW(nullptr, TRUE, FALSE, readyEventName.c_str());
        if (readyEvent == nullptr) {
            return fail(L"Не удалось создать событие готовности DLL перехвата: " + FormatWin32Error(GetLastError()));
        }
        const DWORD eventError = GetLastError();
        if (eventError == ERROR_ALREADY_EXISTS) {
            CloseHandle(readyEvent);
            readyEvent = nullptr;
            return fail(L"Событие готовности DLL перехвата уже существует; запуск отменен.");
        }
        std::wstring injectionError;
        if (!InjectHookDll(processInfo.hProcess, processInfo.dwProcessId, hookDllPath, readyEvent, &injectionError)) {
            CloseHandle(readyEvent);
            return fail(injectionError + L"\n\nПриложение не было запущено, чтобы не оставить его без заданного лимита "
                                          L"потоков.");
        }
        CloseHandle(readyEvent);
        readyEvent = nullptr;
    }

    if (ResumeThread(processInfo.hThread) == static_cast<DWORD>(-1)) {
        return fail(L"Не удалось возобновить основной поток приложения: " + FormatWin32Error(GetLastError()));
    }

    CloseHandle(processInfo.hThread);
    LogLine(L"launcher", L"Started pid " + std::to_wstring(processInfo.dwProcessId));

    if (wait) {
        WaitForSingleObject(processInfo.hProcess, INFINITE);
        DWORD code = 0;
        if (GetExitCodeProcess(processInfo.hProcess, &code)) {
            exitCode = code;
        } else {
            exitCode = 1;
        }
    } else {
        exitCode = 0;
    }
    CloseHandle(processInfo.hProcess);
    return true;
}

#if defined(_M_X64) || defined(_M_AMD64)
// Runs the 32-bit launcher copy with the canonical target so it can inject the 32-bit hook DLL.
bool Run32BitLauncher(const ResolvedTarget& target, bool wait, bool quiet, DWORD& exitCode, std::wstring* error) {
    const std::wstring launcher32 = JoinPath(ModuleDirectory(), DA_LAUNCHER32_NAME);
    if (!FileExists(launcher32)) {
        if (error != nullptr) {
            *error = L"Для лимита потоков в 32-разрядном приложении нужен файл «" + launcher32 +
                     L"», но он не найден рядом с лаунчером.";
        }
        return false;
    }

    // Do not forward the original raw tail: a relative target would be resolved again from the
    // helper's module directory. Forward the already canonicalized executable and its arguments.
    std::wstring commandLine = QuoteArgument(launcher32);
    if (wait) {
        commandLine += L" --wait";
    }
    if (quiet) {
        commandLine += L" --quiet";
    }
    // Forward resolved metadata explicitly; re-reading the original shortcut could lose a relative
    // target or its working directory when the helper starts in its own module directory.
    commandLine += L" --working-directory " + QuoteArgument(target.workingDirectory);
    commandLine += L" --show-command " + std::to_wstring(target.showCommand);
    commandLine += L" -- " + QuoteArgument(target.exePath);
    if (!target.arguments.empty()) {
        commandLine += L" " + target.arguments;
    }
    std::vector<wchar_t> mutableCommandLine(commandLine.begin(), commandLine.end());
    mutableCommandLine.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION processInfo{};
    LogLine(L"launcher", L"Delegate to 32-bit launcher: " + commandLine);
    if (!CreateProcessW(launcher32.c_str(), mutableCommandLine.data(), nullptr, nullptr, TRUE,
                        CREATE_UNICODE_ENVIRONMENT, nullptr, ModuleDirectory().c_str(), &startup, &processInfo)) {
        if (error != nullptr) {
            *error = L"Не удалось запустить 32-разрядный лаунчер: " + FormatWin32Error(GetLastError());
        }
        return false;
    }
    CloseHandle(processInfo.hThread);
    WaitForSingleObject(processInfo.hProcess, INFINITE);
    DWORD code = 1;
    if (GetExitCodeProcess(processInfo.hProcess, &code)) {
        exitCode = code;
    }
    CloseHandle(processInfo.hProcess);
    return true;
}
#endif

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    (void)comResult;

    int exitCode = 1;
    const std::wstring commandLine = GetCommandLineW();

    LauncherInvocation invocation;
    bool helpRequested = false;
    std::wstring error;
    if (!ParseLauncherArguments(commandLine, invocation, helpRequested, &error)) {
        ReportError(error + L"\n\n" + L"Использование: DeviceAffinityLauncher.exe [--wait] [--quiet] "
                                      L"<app.exe | shortcut.lnk> [аргументы...]",
                    invocation.quiet);
        if (SUCCEEDED(comResult)) { CoUninitialize(); }
        return 2;
    }
    if (helpRequested) {
        PrintUsage();
        if (SUCCEEDED(comResult)) { CoUninitialize(); }
        return 0;
    }

    ResolvedTarget target;
    if (!ResolveTargetPath(invocation, target, &error)) {
        ReportError(error, invocation.quiet, {invocation.targetPath, target.exePath});
        if (SUCCEEDED(comResult)) { CoUninitialize(); }
        return 1;
    }

    LogLine(L"launcher", L"Launcher " + std::wstring(DA_HOOK_ARCH) + L" target=" + target.exePath +
                             L" args=" + target.arguments);

    Capabilities capabilities = DetectCapabilities();
    ApplyInstallOptions(capabilities);
    SettingsStore store;
    AppSettings settings;
    std::wstring loadError;
    if (!store.Load(target.exePath, capabilities.cpu, settings, &loadError)) {
        ReportError(L"Не удалось прочитать сохраненные параметры: " + loadError, invocation.quiet, {target.exePath});
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 1;
    }

    const AffinitySelection affinity =
        capabilities.features.cpuAffinity ? settings.affinity : AffinitySelection{};
    const uint32_t threadLimit =
        (capabilities.features.threadLimit && settings.maxThreads > 0) ? settings.maxThreads : 0;

    const std::wstring hookDllPath = JoinPath(ModuleDirectory(), DA_HOOK_DLL_NAME);

    if (threadLimit > 0) {
        const std::optional<uint16_t> machine = GetPeMachine(target.exePath);
        if (!machine.has_value()) {
            ReportError(L"Не удалось определить разрядность приложения «" + target.exePath + L"».", invocation.quiet,
                        {target.exePath});
            if (SUCCEEDED(comResult)) { CoUninitialize(); }
            return 1;
        }
#if defined(_M_X64) || defined(_M_AMD64)
        if (*machine == IMAGE_FILE_MACHINE_I386) {
            DWORD delegatedCode = 1;
            std::wstring delegateError;
            if (!Run32BitLauncher(target, invocation.wait, invocation.quiet, delegatedCode, &delegateError)) {
                ReportError(delegateError, invocation.quiet,
                            {JoinPath(ModuleDirectory(), DA_LAUNCHER32_NAME)});
                if (SUCCEEDED(comResult)) { CoUninitialize(); }
                return 1;
            }
            if (SUCCEEDED(comResult)) { CoUninitialize(); }
            return static_cast<int>(delegatedCode);
        }
        if (*machine != IMAGE_FILE_MACHINE_AMD64) {
            ReportError(L"Лимит потоков поддерживается только для 32- и 64-разрядных приложений x86/x64. Приложение "
                        L"«" + target.exePath + L"» имеет другую архитектуру и не может быть запущено с ограничением "
                        L"потоков.",
                        invocation.quiet, {target.exePath});
            if (SUCCEEDED(comResult)) { CoUninitialize(); }
            return 1;
        }
#else
        if (*machine != IMAGE_FILE_MACHINE_I386) {
            ReportError(L"32-разрядный лаунчер не может применить лимит потоков к приложению другой разрядности. "
                        L"Запустите приложение через 64-разрядный DeviceAffinityLauncher.exe.",
                        invocation.quiet);
            if (SUCCEEDED(comResult)) { CoUninitialize(); }
            return 1;
        }
#endif
        if (!FileExists(hookDllPath)) {
            ReportError(L"Не найден файл DLL перехвата «" + hookDllPath + L"». Лимит потоков не может быть применён.",
                        invocation.quiet, {hookDllPath});
            if (SUCCEEDED(comResult)) { CoUninitialize(); }
            return 1;
        }
    }

    DWORD targetExitCode = 0;
    std::wstring launchError;
    if (!LaunchTarget(target, affinity, threadLimit, hookDllPath, invocation.wait, targetExitCode, &launchError)) {
        ReportError(launchError, invocation.quiet, {target.exePath});
        if (SUCCEEDED(comResult)) { CoUninitialize(); }
        return 1;
    }

    exitCode = static_cast<int>(targetExitCode);
    if (SUCCEEDED(comResult)) { CoUninitialize(); }
    return exitCode;
}
