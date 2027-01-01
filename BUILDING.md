# Building, installing, and testing DeviceAffinity 1.0.0

This guide covers the complete build and installation workflow. The project version is **1.0.0**, also declared in `CMakeLists.txt` and `VERSION`.

## Prerequisites

- Windows 10/11 x64;
- Git, with the third-party submodules initialized (see below);
- Visual Studio 2019 **16.11 or newer** (MSVC v142, compiler 19.29.30129 or newer) or Visual Studio 2022 (MSVC v143), with the **Desktop development with C++** workload and Windows SDK 10.0.19041 or newer;
- CMake 3.21 or newer (or the CMake bundled with Visual Studio);
- PowerShell 5.1 or newer for the build and installation scripts;
- 7-Zip (`7z.exe` or `7zr.exe`) and the Windows SDK Manifest Tool (`mt.exe`) only when rebuilding the standalone SFX package. The finished SFX executable does not need either tool installed.

The supported CMake generators are `Visual Studio 16 2019` for Visual Studio 2019 16.11+ and `Visual Studio 17 2022` for Visual Studio 2022. CMake 3.21+ uses final `/std:c++20` mode on these toolsets. Visual Studio 2017 and older releases are not supported because their draft C++20 mode is not a reliable C++20 baseline.

Third-party dependencies are Git submodules. After cloning, initialize them with:

```powershell
git submodule update --init --recursive
```

`build.ps1` discovers the newest supported Visual Studio installation through `vswhere` and can use its bundled CMake without hard-coded edition or user-specific paths.

Run the commands below from the project root (`explorer-device-affinity`).

## Release build

Build x64 and x86 and copy only production files into `dist\` without tests:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

`build.ps1` parameters:

- `-Configuration Release` (default), `RelWithDebInfo`, or `Debug`;
- `-NoTests` — Debug only: do not run unit and smoke tests; in Release the parameter is rejected because Release never runs tests;
- `-Clean` — delete `build\x64`, `build\x86`, and `dist` before building.

### Manual Release build

The commands below use Visual Studio 2022. For Visual Studio 2019 16.11+, replace `Visual Studio 17 2022` with `Visual Studio 16 2019` in both configure commands.

Test targets are disabled explicitly:

```powershell
cmake -S . -B build/x64 -G "Visual Studio 17 2022" -A x64 -DDA_BUILD_TESTS=OFF
cmake --build build/x64 --config Release
cmake -S . -B build/x86 -G "Visual Studio 17 2022" -A Win32 -DDA_BUILD_TESTS=OFF
cmake --build build/x86 --config Release
```

Results are written to `build\x64\out\Release\` and `build\x86\out\Release\`. The Release `dist\` directory contains only:

- `DeviceAffinityShell.dll`
- `DeviceAffinityLauncher.exe`
- `DeviceAffinityLauncher32.exe`
- `DeviceAffinityAgent.exe`
- `DeviceAffinityHook64.dll`
- `DeviceAffinityHook32.dll`
- `DeviceAffinityPagePreview.exe`

Probe and test executables are not included in Release. Test-only flags and APIs are compiled out with `NDEBUG`.

## Debug build and tests

Build x64 and x86 in Debug, include the test/probe targets, and run the unit and smoke suites:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Configuration Debug
```

To build and stage the Debug binaries without running the unit and smoke suites:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Configuration Debug -NoTests
```

### Manual Debug test-target build

```powershell
cmake -S . -B build/x64 -G "Visual Studio 17 2022" -A x64 -DDA_BUILD_TESTS=ON
cmake --build build/x64 --config Debug --target device_affinity_tests shell_smoke_tests da_probe
cmake -S . -B build/x86 -G "Visual Studio 17 2022" -A Win32 -DDA_BUILD_TESTS=ON
cmake --build build/x86 --config Debug --target da_probe
```

Run the suites directly:

```powershell
# Core unit tests: settings, affinity, CPU topology, GPU preferences, environment, etc.
.\build\x64\out\Debug\device_affinity_tests.exe

# Shell smoke tests: COM entry points, file filtering, .lnk files, property page,
# CPU tile control (processor grouping, P+E, SMT cycling, tooltips, scrolling)
.\build\x64\out\Debug\shell_smoke_tests.exe

# Integration scenarios with real processes (agent, launcher, x64/x86 hooks, .lnk, failures)
powershell -ExecutionPolicy Bypass -File .\scripts\integration-test.ps1
```

The shell smoke tests hide their property sheets by default so automated builds do not open desktop windows. To inspect the UI manually, run `.\build\x64\out\Debug\shell_smoke_tests.exe --show-ui`.

The integration script uses temporary copies of `AffinityProbe*.exe` under `%TEMP%` and temporary values in `HKCU\Software\DeviceAffinity\Applications`, which are removed when it finishes. It also temporarily enables `HKCU\Software\DeviceAffinity\Install\ThreadLimitEnabled` for launcher tests and restores the original value/key afterward. It checks:

- the agent does not modify processes that existed before it started and applies affinity to new processes;
- single-instance agent behavior;
- thread limits through `DeviceAffinityLauncher.exe` (counter, `STATUS_TOO_MANY_THREADS`/error 565, and slot release after threads exit);
- that a saved thread limit is ignored while `ThreadLimitEnabled` is missing or zero;
- combined CPU affinity and thread limiting;
- launching without settings;
- `.lnk` targets, arguments, and paths containing spaces;
- delegation from the x64 launcher to `DeviceAffinityLauncher32.exe` for x86 targets;
- failure to launch when the hook DLL is missing or cannot be loaded (the process does not remain running).

Use `-KeepTemp` to preserve the temporary directory for debugging.

### Standalone x86 SFX installer

After building a Release `dist\` directory, create one self-contained x86 installer with:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build-standalone.ps1
```

The output is `artifacts\DeviceAffinitySetup.exe`. It contains the SFX host, the Release runtime
files required by `install.ps1`, the installer, and the toggle/launcher scripts. The packaging script
copies the SDK host from the `third_party/7zip` submodule to a temporary directory and embeds the
project's `asInvoker` manifest there with `mt.exe`; the submodule is never modified and no patched
binary is stored in the repository. It does not contain Debug probes, test executables, or the
optional page-preview helper, and it does not change the seven-file Release `dist\` directory.

Double-click the executable to toggle the current user's installation:

- If DeviceAffinity is absent, a confirmation dialog offers **Install**.
- If DeviceAffinity is already installed, a confirmation dialog offers **Uninstall**.
- Choosing **No** or closing the dialog makes no changes.
- Both actions use the existing per-user `install.ps1`; no administrator rights or elevation are
  required. The embedded SFX manifest uses `asInvoker`.
- Uninstallation preserves `HKCU\Software\DeviceAffinity\Applications` and
  `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`.

The SFX host is x86, but `standalone-launch.cmd` selects the native Windows PowerShell through
`Sysnative` on x64 Windows. This avoids the 32-bit `HKCU\Software\Classes` registry redirection and
keeps registration consistent with the rest of DeviceAffinity. On 32-bit Windows it uses the normal
System32 PowerShell path.

The packaging script accepts `-DistDir <path>`, `-OutputPath <path>`, and `-SevenZipPath <path>`.
By default it uses `dist\`, writes `artifacts\DeviceAffinitySetup.exe`, and locates 7-Zip on `PATH`
or in the standard Program Files location. The finished executable is standalone; 7-Zip is needed
only to rebuild it.

## Installation

Build a Release or Debug `dist\` directory first. The default installation is per user and does not require administrator rights:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

**Default behavior:** the property-sheet extension and background agent are installed, but the thread-limit section and `DeviceAffinityLaunch` context-menu verb are disabled. To enable the optional thread-limit feature and register the context-menu command:

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -ThreadLimit
```

`-EnableThreadLimit` is an alias for `-ThreadLimit`.

### `install.ps1` parameters

| Parameter | Description |
|---|---|
| `-ThreadLimit` | Enable the thread-limit section and register the **Run with device affinity** context-menu item. Disabled by default. |
| `-EnableThreadLimit` | Alias for `-ThreadLimit`. |
| `-NoAgent` | Do not install or enable the background agent or its autostart entry. With `-ThreadLimit`, settings are applied only through the launcher/context menu. |
| `-DistDir <path>` | Directory containing built files (defaults to `dist` beside the script). |
| `-InstallDir <path>` | Installation directory (defaults to `%LOCALAPPDATA%\DeviceAffinity\bin`). |
| `-RestartExplorer` | Restart `explorer.exe` to release or unload `DeviceAffinityShell.dll`. |
| `-Uninstall` | Remove the extension. |

### What installation does

1. Copies `DeviceAffinityShell.dll`, `DeviceAffinityLauncher.exe`, `DeviceAffinityLauncher32.exe`, `DeviceAffinityHook64.dll`, `DeviceAffinityHook32.dll`, and, unless `-NoAgent` is specified, `DeviceAffinityAgent.exe` into `InstallDir`. A running agent is stopped first.
2. Writes `HKCU\Software\DeviceAffinity\Install\ThreadLimitEnabled` as a `REG_DWORD` (`1` with `-ThreadLimit`, otherwise `0`).
3. Registers the COM server and shell extensions in `HKCU`:
   - `HKCU\Software\Classes\CLSID\{61AB6A23-0B55-4846-80CB-2B190CA837B3}` — name `DeviceAffinity Shell Extension`;
   - `...\InprocServer32` — defaults to the full path to `DeviceAffinityShell.dll`, with `ThreadingModel = Apartment`;
   - `HKCU\Software\Classes\exefile\shellex\PropertySheetHandlers\DeviceAffinity` — adds the tab to `.exe` Properties (ProgID `exefile`, referenced by `HKCR\.exe`);
   - `HKCU\Software\Classes\lnkfile\shellex\PropertySheetHandlers\DeviceAffinity` — adds the tab to `.lnk` Properties; the extension resolves the shortcut target itself;
   - only when `-ThreadLimit` is enabled, `HKCU\Software\Classes\exefile\shell\DeviceAffinityLaunch` and `HKCU\Software\Classes\lnkfile\shell\DeviceAffinityLaunch` — the **Run with device affinity** context-menu item with command `"<InstallDir>\DeviceAffinityLauncher.exe" "%1"`;
   - `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, value `DeviceAffinityAgent` = `"<InstallDir>\DeviceAffinityAgent.exe"` (unless `-NoAgent`).
4. Starts the agent unless `-NoAgent` is specified.

Reinstalling without `-ThreadLimit` writes `0` and removes a context-menu verb left by an earlier installation. The property-sheet handlers remain registered. Keys under `HKCU\Software\Classes` merge with the corresponding machine-wide `HKLM` keys in the `HKCR` view, so standard handlers and commands such as `open` and `runas` continue to work.

If the Properties window is already open, close and reopen it. Restart Explorer if necessary.

## Uninstallation

```powershell
powershell -ExecutionPolicy Bypass -File .\install.ps1 -Uninstall
```

Uninstallation stops the agent, removes the autostart entry, CLSID registration, property handlers, context-menu verbs, copied files, empty `HKCU\Software\Classes\exefile` keys, and the `ThreadLimitEnabled` installer option.

**Application settings and GPU preferences are not deleted** — they are user data. If `DeviceAffinityShell.dll` has already been loaded by Explorer, use `-RestartExplorer` or restart Explorer to unload it.

## Preview and screenshots

The production preview can be opened with:

```powershell
.\dist\DeviceAffinityPagePreview.exe "$env:WINDIR\System32\notepad.exe"
```

For synthetic CPU topologies, use a **Debug** build and the Debug-only `--cpu-demo hybrid|dual|many` option described in `README.md`. The screenshots in `docs/screenshots/` were captured from that Debug preview with a synthetic hybrid topology and the English UI; they are not generated mockups.
