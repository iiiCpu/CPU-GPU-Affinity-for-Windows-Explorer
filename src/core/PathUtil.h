#pragma once

#include <windows.h>
#include <cstdint>
#include <optional>
#include <string>

namespace da {

std::wstring CanonicalizePath(const std::wstring& path);
bool HasExeExtension(const std::wstring& path);
bool FileExists(const std::wstring& path);
std::wstring ParentDirectory(const std::wstring& path);
std::wstring FileNamePart(const std::wstring& path);
std::wstring JoinPath(const std::wstring& directory, const std::wstring& name);

// Full path of the executable or DLL represented by module (nullptr = current .exe).
std::wstring GetModuleFilePath(HMODULE module);
std::wstring ModuleDirectory();

// Returns IMAGE_FILE_MACHINE_* from the PE header of an .exe, or nullopt if it is not a PE file.
std::optional<uint16_t> GetPeMachine(const std::wstring& path);

// Case-insensitive comparison suitable for Windows paths.
bool PathsEqual(const std::wstring& a, const std::wstring& b);

}  // namespace da
