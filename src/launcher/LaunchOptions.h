#pragma once

#include <string>

namespace da {

struct LauncherInvocation {
    bool wait = false;
    bool quiet = false;
    std::wstring targetPath;      // Path to an .exe or .lnk as typed by the user.
    std::wstring extraArguments;  // Raw arguments after the target, forwarded to it.

    // Internal delegation metadata. These options are placed before the target by the x64
    // launcher so the 32-bit helper preserves the resolved shortcut's launch environment.
    bool hasWorkingDirectory = false;
    std::wstring workingDirectory;
    bool hasShowCommand = false;
    int showCommand = 1;
};

struct ResolvedTarget {
    std::wstring exePath;           // Canonical full path to the executable.
    std::wstring arguments;         // Raw argument string for the target.
    std::wstring workingDirectory;  // Empty means "use the executable directory".
    int showCommand = 1;            // SW_SHOWNORMAL
};

// Parses: DeviceAffinityLauncher.exe [--wait] [--quiet] <target.exe|target.lnk> [target args...]
// Returns false and fills error for malformed usage. "--help" sets helpRequested.
bool ParseLauncherArguments(const std::wstring& commandLine, LauncherInvocation& invocation, bool& helpRequested,
                            std::wstring* error);

// Resolves a path to an executable. .lnk shortcuts are resolved through IShellLinkW/IPersistFile.
// COM must be initialized by the caller.
bool ResolveTargetPath(const LauncherInvocation& invocation, ResolvedTarget& target, std::wstring* error);

// Returns the raw command-line tail (after the program name), used when delegating to the
// 32-bit helper.
std::wstring GetRawArgumentTail(const std::wstring& commandLine);

}  // namespace da
