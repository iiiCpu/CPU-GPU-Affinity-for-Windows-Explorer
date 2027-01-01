# CPU and GPU Affinity extension for Windows Explorer

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**Version 1.0.0**

DeviceAffinity is a per-user Windows shell extension (property sheet extension) that adds a **Device affinity** tab to the Properties window for executable files and shortcuts. For each application, you can:

- select the logical CPUs on which the application may run (CPU affinity);
- set a maximum number of process threads (thread limit);
- choose a preferred graphics processor (GPU) for rendering.

The extension also provides an optional **Run with device affinity** context-menu command for `.exe` files and shortcuts. A background agent can automatically apply saved CPU affinity to new processes.

Everything works **per user**, without administrator rights: files are installed in the user profile and registration is written under `HKEY_CURRENT_USER\Software\Classes`.

## Screenshots

![DeviceAffinity property page](docs/screenshots/device-affinity-page-en.png)

## Features and availability

The tab and its individual sections are shown only when the OS and hardware support the feature:

| Feature | Requirements |
|---|---|
| CPU affinity (`cpuAffinity`) | Windows 7 (6.1) or newer **and** more than one logical processor |
| Thread limit (`threadLimit`) | CPU-affinity support, an x86/x64 process architecture (not ARM/ARM64), **and** the installer option `-ThreadLimit` (alias `-EnableThreadLimit`) enabled |
| GPU preference (`gpuPreference`) | Windows 10 1803 (10.0.17134) or newer **and** at least two hardware GPUs |
| Specific GPU (`specificGpu`) | `gpuPreference`, Windows 11 22H2 (10.0.22621) or newer, and the `SpecificGPUOptionApplicable` option allowed |

- If no feature is available, the tab is not added to Properties at all.
- Unavailable sections are hidden and the remaining sections move upward; the footer describes only available settings.
- Hardware GPUs are enumerated through DXGI (`CreateDXGIFactory1`/`EnumAdapters1`). Software adapters such as Microsoft Basic Render Driver are excluded. Specific-GPU choices are deduplicated by `VendorId&DeviceId&SubSysId`.
- `SpecificGPUOptionApplicable` is read as a `REG_DWORD` from `HKLM\Software\Microsoft\DirectX\GraphicsSettings`, then from `HKCU\Software\Microsoft\DirectX\GraphicsSettings`. If neither value exists, the option is considered allowed, subject to the 22621 build threshold.
- The thread-limit section is **disabled by default**. The `DeviceAffinityLaunch` context-menu verb is registered for `exefile` and `lnkfile` only when the installer option is enabled. The launcher also honors this saved option, so a previously saved thread limit is ignored while it is disabled.

## Components

| Component | Purpose |
|---|---|
| `DeviceAffinityShell.dll` | COM shell-extension server (`IShellExtInit` + `IShellPropSheetExt`) providing the Device affinity tab |
| `DeviceAffinityLauncher.exe` | x64 launcher for `.exe`/`.lnk` targets, applying CPU affinity and, when enabled, the thread limit (including hook-based limiting) |
| `DeviceAffinityLauncher32.exe` | 32-bit launcher; the x64 launcher delegates x86 targets with a thread limit to this executable |
| `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll` | x64/x86 hook DLLs using an inline hook of `ntdll!NtCreateThreadEx` (MinHook) |
| `DeviceAffinityAgent.exe` | x64 background agent that applies saved CPU affinity to new processes |
| `DeviceAffinityPagePreview.exe` | Standalone property-page preview without Explorer; `--cpu-demo` is available only in Debug |
| `AffinityProbe.exe`, `AffinityProbe32.exe` | Integration-test helper utilities (Debug only) |
| `device_affinity_tests.exe`, `shell_smoke_tests.exe` | Core unit tests and shell smoke tests (Debug only) |

## Quick start

Build, installation, uninstallation, and test instructions are in **[BUILDING.md](BUILDING.md)**.
For a single self-contained x86 installer that offers per-user installation or uninstallation with
confirmation dialogs, build `artifacts\DeviceAffinitySetup.exe` using
`scripts\build-standalone.ps1` as described there. No administrator rights are required.

After installation, open the Properties window of an `.exe` file or a shortcut to one and select **Device affinity**. The page has the standard file-properties page size (356×447 px at 96 DPI; 203×238 DLU), so adding the tab does not enlarge the Properties window.

## Usage

### Device affinity tab

1. **CPU affinity**
   - Each physical processor package is shown as a separate block with a group checkbox and a `CPU0`, `CPU1`, … label. On a single-package machine, all logical processors belong to `CPU0`.
   - Logical processors are shown as checkbox tiles without text labels. `CPU<N>`, `P<N>`/`E<N>`, and `T<M>` identifiers, together with the real Windows logical-processor numbers, are available in tooltips.
   - Cores are grouped by efficiency class: performance (P) cores use a subdued red border and efficiency (E) cores use a subdued green border. Without hybrid cores, only the P group is shown.
   - SMT threads in a core are shown as a vertical pair. The group checkbox cycles through all threads, odd threads, even threads, and none for P cores with SMT; for other groups it simply selects or clears the group.
   - Individual thread checkboxes and the processor/group checkboxes support keyboard navigation (arrow keys and Space).
   - The layout adapts to the available width, preferring symmetric rows. A vertical scrollbar and mouse wheel are available when the content does not fit vertically.
   - Selecting all processors means no affinity restriction. Clearing every processor is rejected when applying the page; select at least one processor.
2. **Process thread limit** (only when enabled at installation)
   - Enter a value from 1 to 4096. An empty field or `0` means no limit.
   - Invalid values and values above 4096 are rejected with an error message.
   - The limit applies only when the process is launched through `DeviceAffinityLauncher.exe`, including the optional context-menu command.
3. **Preferred graphics processor**
   - Choices include **Default (Windows decides)**, **Power saving**, **High performance**, and, on supported systems, specific adapter names.
   - If a saved specific adapter is no longer present, **Default** is selected.

The footer explains when settings apply. With the agent running, new processes receive CPU affinity automatically and the thread limit applies only through the launcher/context menu. Without the agent, settings must be applied by launching through the launcher. GPU preferences are applied by Windows after the application is restarted for DirectX applications.

Settings are saved through **OK**/**Apply** using the standard `PSN_APPLY` mechanism.

### Context menu and launcher

When installed with `-ThreadLimit`, the **Run with device affinity** command launches:

```text
DeviceAffinityLauncher.exe "<target>"
```

The launcher:

- resolves `.lnk` targets, arguments, working directory, and show command through `IShellLinkW`/`IPersistFile`;
- reads the saved settings for the target's full executable path;
- passes additional command-line arguments after the target path to the application;
- applies CPU affinity immediately to a suspended process;
- applies the thread limit only when the saved installer option is enabled.

## Languages

The UI uses translation catalogs; source strings in the code remain Russian. Supported languages are **English, Russian, Ukrainian, German, French, Spanish, Italian, Portuguese, Polish, Dutch, Simplified Chinese, Japanese, and Korean** (`en`, `ru`, `uk`, `de`, `fr`, `es`, `it`, `pt`, `pl`, `nl`, `zh`, `ja`, `ko`). English is the fallback.

Language selection order:

1. `DEVICE_AFFINITY_LANG` (`en`, `ru-RU`, `de-DE`, etc.; short codes and Windows/BCP-47 culture names are accepted);
2. the Windows UI language (`GetUserDefaultUILanguage`);
3. English if the language is unsupported or a translation is missing.

The tab title, page controls, standard property-sheet buttons, CPU tooltips, footer explanations, validation messages, preview help, and context-menu title have native translations. Dynamic paths, filenames, GPU names, and processor names are preserved. Technical launcher, registry, and DLL-injection messages use the complete English catalog as a fallback. Diagnostic logs retain the original technical messages so the hook DLL does not depend on `user32` inside the target process.

The installer uses the same Win32 LANGID and `DEVICE_AFFINITY_LANG` override, so it registers the context-menu title in the selected language. Rerun the installer after changing the Windows language or override to update the registered title. `build.ps1` prints its auxiliary messages in English.

## Registry formats

### Application settings: `HKCU\Software\DeviceAffinity\Applications`

- Value name: the full path to the `.exe` file, as returned by path canonicalization.
- Type: `REG_SZ`.
- Format: a sequence of `key=value;` tokens with a trailing semicolon:

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| Token | Meaning |
|---|---|
| `v` | Format version; only `1` is supported. Any other value invalidates the entry. |
| `affinity` | CPU affinity as `group:mask` for each processor group. The group is decimal and the mask contains up to 16 hexadecimal digits (64 bits). Multiple groups are separated by `;` (`,` is also accepted when parsing), for example `0:00000000000000FF;1:0000000000000003`. |
| `threads` | Thread limit, an integer from 1 to 4096. `0` or an absent token means no limit. |

Rules:

- A missing value or missing both `affinity` and `threads` tokens means default settings.
- Saving default settings (all processors selected and no limit) removes the value.
- Bits for nonexistent logical processors are discarded; selecting every processor in every group is treated as no affinity restriction.
- `threads=0` is treated as no limit.
- A malformed value or an unknown `v` version is treated as default settings; the page and launcher continue to work.
- Unknown tokens are ignored.

### Installer options: `HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`: `REG_DWORD`; `1` enables the thread-limit section and context-menu verb, while a missing value or `0` disables them.
- Installation without `-ThreadLimit` writes `0` and removes a context-menu verb left by an earlier installation.
- Uninstallation removes only this installer option; application settings and GPU preferences are preserved.

### GPU preference: `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

This is the official per-user Windows Graphics settings key. The value name is the full path to the `.exe` file and the type is `REG_SZ`. The extension changes only the `GpuPreference` and `SpecificAdapter` tokens and preserves other tokens (`AutoHDREnable=...`, `SwapEffectUpgradeEnable=...`, `AppStatus=...`, etc.) in their original order.

| UI choice | Written value |
|---|---|
| Default (Windows decides) | Removes `GpuPreference` and `SpecificAdapter`; removes the whole value if no other tokens remain |
| Power saving | `GpuPreference=1;` |
| High performance | `GpuPreference=2;` |
| Specific GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

A specific adapter ID is formed from `DXGI_ADAPTER_DESC1` as `VendorId:04X&DeviceId:04X&SubSysId:08X` (for example, `1002&164E&00000000`), in uppercase. `GpuPreference=1073741824` (`0x40000000`) marks a specific-adapter choice used by Windows 11 22H2 and newer. When reading, `GpuPreference=0;` (default) is also supported.

## How settings are applied

### CPU affinity

**Background agent** (`DeviceAffinityAgent.exe`):

- starts at user logon through `HKCU\...\Run` (or manually);
- allows only one instance using the `Local\DeviceAffinityAgent` mutex; exits immediately if CPU affinity is unavailable;
- records existing PIDs at startup and **never modifies already running processes**;
- polls processes every 80 ms (Toolhelp) and, for new PIDs, opens them with `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION`, reads the full image path, and applies saved affinity if present;
- uses `SetProcessAffinityMask` when the selection is in one processor group and matches the process group; otherwise it uses CPU sets (`SetProcessDefaultCpuSets` for the process and `SetThreadSelectedCpuSets` for existing threads, with new threads inheriting the process set). CPU sets require Windows 10 2004 or newer;
- silently skips processes it cannot access (system, protected, or elevated processes); errors are written to the log when logging is enabled.

**Launcher** (`DeviceAffinityLauncher.exe`):

- applies CPU affinity immediately to a suspended process before its code runs (and to the main thread when CPU sets are used), so the restriction applies from the first instant and does not require the agent;
- supports 32-bit applications without delegation for affinity.

### Thread limit

A thread limit is applied only when the process is launched through the launcher and the saved installer option is enabled.

1. The launcher reads the target settings. If `threadLimit` is available and a limit is set, it:
   - checks the target PE architecture;
   - delegates x86 targets on x64 to `DeviceAffinityLauncher32.exe` with the same arguments (the 32-bit launcher and `DeviceAffinityHook32.dll` must be beside it);
   - for x64 targets (or a 32-bit launcher targeting x86), checks for the corresponding `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll` beside itself.
2. The target is created suspended (`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`) with its own sorted environment block plus `DEVICE_AFFINITY_THREAD_LIMIT=<N>`.
3. CPU affinity is applied to the suspended process if configured.
4. The launcher creates a unique per-launch `Local\DeviceAffinityHookReady_<GUID>` event, passes its name to the target as `DEVICE_AFFINITY_HOOK_READY_EVENT`, and rejects an event that already exists. It then injects a call to `LoadLibraryW("<hook DLL path>")` using `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread`. Success requires both a nonzero thread return code and the ready event.
5. The hook DLL reads `DEVICE_AFFINITY_THREAD_LIMIT` in `DllMain(PROCESS_ATTACH)`, checks the limit, installs a MinHook hook of `ntdll!NtCreateThreadEx`, and signals readiness only after the hook is successfully enabled.
6. If injection, DLL loading, or hook installation fails, the launcher terminates the suspended process and reports an error — **the application does not run without the requested limit**. If the hook fails inside the DLL, readiness is not signaled and the launcher times out after 1.5 seconds.
7. After successful hook installation, the main thread is resumed.

The `NtCreateThreadEx` hook:

- maintains an atomic counter (`InterlockedCompareExchange`), initially 1 for the main thread;
- reserves a slot before calling the original function; if `counter >= limit`, it returns `STATUS_TOO_MANY_THREADS` (`0xC0000129`; `CreateThread` reports error 565);
- releases the reservation if the original call fails;
- wraps each new thread's start routine and releases the counter reservation in `__finally`, covering both normal returns and SEH unwinding;
- calls `DisableThreadLibraryCalls`, because thread-exit notifications are no longer needed.

The same maximum of `4096` is used by the UI, settings parser, launcher, and hook DLL.

### GPU preference

The extension only writes or removes `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`. Windows decides when to apply the preference: on the next application launch and only for applications using DirectX/DXGI (Windows Graphics settings). It may not affect OpenGL/Vulkan or other APIs and is not applied immediately to an already running process.

## Limitations and known behavior

- **Thread limit** applies only to processes launched through `DeviceAffinityLauncher.exe` (the optional context menu or direct command line). The background agent does not apply thread limits.
- Only `NtCreateThreadEx` inside the target process is hooked. Not counted are:
  - threads created before the hook DLL loads (for example, threads created by helper DLLs loaded earlier);
  - threads created remotely by another process (for example, external `CreateRemoteThread`) or through other mechanisms (some system and pool threads created by the kernel);
  - threads created while bypassing `ntdll!NtCreateThreadEx` (for example, direct system calls).
- While the process is suspended before hook installation, the application cannot create new threads because its main thread is not running.
- **Protected and anti-cheat applications**, processes started as administrator when the launcher is not elevated, and applications that block `CreateRemoteThread` or third-party DLLs cannot receive a thread limit. The launcher reports an error and does not start the application. The agent cannot apply affinity to processes it cannot access.
- **ARM64/ARM:** thread limits are unsupported and hidden (hook DLLs are built only for x86/x64). CPU affinity and GPU settings may still be displayed according to the general rules, but no hook is injected.
- **Agent delay:** new processes are polled every 80 ms. Short-lived processes may exit or run before the mask is applied; the agent does not limit new threads in an already existing process (the setting is process affinity). PID reuse between snapshots is theoretically possible (the agent may mistake a new process for a known PID and skip it; the practical window is small).
- **Multiple processor groups:** CPU affinity across groups uses CPU sets (soft affinity, Windows 10 2004+); systems with one group (up to 64 logical processors) use a hard mask.
- **GPU:** the setting is intended for DirectX/DXGI applications and takes effect after restarting the application; it may not work for other APIs or running processes. `SpecificAdapter` requires Windows 11 22H2+; on older systems only Default, Power saving, and High performance remain available.
- **Shell extension:** the tab is shown only for one selected `.exe` or `.lnk` targeting an `.exe`. For a shortcut, the target is resolved when Properties opens; if the target is unavailable, the tab is not added.
- For shortcuts, the window show mode (`ShowCommand`) is read but is not used by the launcher.
- Settings apply to the full `.exe` path. Renaming or moving a file requires setting the options again; old registry values remain associated with the old path.
- Installation and registration are per user; other accounts must install the extension separately.

## Logging and debugging

- `DEVICE_AFFINITY_LOG=<file path>` enables diagnostic lines (UTF-8) in the specified file. The line tag identifies the component: `agent`, `launcher`, `hook`, or `page`. Set the variable in the environment of the launched process (agent, launcher, preview, or Explorer).
- `DEVICE_AFFINITY_NO_UI=1` — in Debug, the launcher does not show a `MessageBox` on errors (used by tests); this test variable is not compiled into Release.
- Launcher switches:
  - `--wait` — wait for the application and return its exit code;
  - `--quiet` — suppress error windows and stderr output (the error code is still returned);
  - `--help` — show help.
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` opens the page in a separate process. `--cpu-demo` is Debug-only and substitutes a synthetic CPU topology (one P+E processor, two CPU0/CPU1 processors, or many cores) for checking grouping, `CPU<N>` labels, and scrolling.

## Build, installation, and tests

See **[BUILDING.md](BUILDING.md)** for prerequisites, Release and Debug builds, installation/uninstallation parameters, registry registration, and the complete test commands.

## Project structure

```text
CMakeLists.txt              x64/x86 build configuration and version 1.0.0
VERSION                     current version (1.0.0)
build.ps1                   build; tests and probe are Debug-only
install.ps1                 per-user installation/removal
scripts/integration-test.ps1 integration tests
scripts/build-standalone.ps1 build the standalone x86 SFX installer
scripts/standalone-*         embedded toggle and native-PowerShell launcher
dist/                       ready binaries (created by build.ps1)
artifacts/                  standalone SFX output (DeviceAffinitySetup.exe)
docs/screenshots/           property-page screenshots
src/
  common/                   errors, console, log, registry, strings, environment, types
  core/                     CPU topology, GPU/DXGI, GPU preferences, settings,
                            process affinity, capability gate
  hook/                     HookMain.cpp — NtCreateThreadEx hook DLL
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — launcher and shortcut parsing
  agent/                    AgentMain.cpp — background agent
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — standalone page-preview host
  probe/                    ProbeMain.cpp — test probe (Debug only)
tests/
  TestMain.cpp              core unit tests
  ShellSmokeTests.cpp       COM server and property-page smoke tests
third_party/minhook/        vendored MinHook (BSD-2-Clause)
third_party/7zip/           x86 7-Zip SFX host and public-domain notice
```

## Third-party components

- [MinHook](https://github.com/TsudaKageyu/minhook) — function-hooking library, BSD-2-Clause license (see `third_party/minhook/LICENSE.txt`). Used only in the hook DLLs.
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — x86 `7zSD.sfx` self-extracting host for the optional standalone installer, placed in the public domain by Igor Pavlov. The DeviceAffinity `asInvoker` manifest and scripts are separate; see `third_party/7zip/`.

## License and attribution

DeviceAffinity is distributed under the **MIT License**; see [LICENSE](LICENSE).

The project code was generated with **DeepSeek V4.1 Flash 1214** and **NemoChonk Nano 95B**. See [NOTICE.md](NOTICE.md) for attribution and third-party notices.
