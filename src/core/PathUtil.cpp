#include "PathUtil.h"

#include <winnt.h>

#include <cwctype>
#include <vector>

namespace da {

namespace {

std::wstring TrimTrailingSeparators(std::wstring path) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    return path;
}

}  // namespace

std::wstring CanonicalizePath(const std::wstring& path) {
    if (path.empty()) {
        return std::wstring();
    }

    std::wstring full;
    DWORD required = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (required == 0) {
        full = path;
    } else {
        std::vector<wchar_t> buffer(required + 1, L'\0');
        const DWORD length = GetFullPathNameW(path.c_str(), static_cast<DWORD>(buffer.size()), buffer.data(), nullptr);
        full.assign(buffer.data(), length);
    }

    // Strip the Win32 namespace prefix so the path matches UserGpuPreferences value names.
    if (full.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        full = L"\\\\" + full.substr(8);
    } else if (full.rfind(L"\\\\?\\", 0) == 0) {
        full = full.substr(4);
    }

    // Resolve 8.3 names when possible, but keep the original path if the file does not exist.
    if (FileExists(full)) {
        const DWORD longRequired = GetLongPathNameW(full.c_str(), nullptr, 0);
        if (longRequired > 0) {
            std::vector<wchar_t> buffer(longRequired + 1, L'\0');
            const DWORD length = GetLongPathNameW(full.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));
            if (length > 0 && length < buffer.size()) {
                full.assign(buffer.data(), length);
            }
        }
    }

    return TrimTrailingSeparators(std::move(full));
}

bool HasExeExtension(const std::wstring& path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) {
        return false;
    }
    const size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && dot < slash) {
        return false;
    }
    return _wcsicmp(path.c_str() + dot, L".exe") == 0;
}

bool FileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring ParentDirectory(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) {
        return std::wstring();
    }
    if (pos == 2 && path.size() > 2 && path[1] == L':') {
        return path.substr(0, 3);  // "C:\"
    }
    return path.substr(0, pos);
}

std::wstring FileNamePart(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

std::wstring JoinPath(const std::wstring& directory, const std::wstring& name) {
    if (directory.empty()) {
        return name;
    }
    if (directory.back() == L'\\' || directory.back() == L'/') {
        return directory + name;
    }
    return directory + L"\\" + name;
}

std::wstring GetModuleFilePath(HMODULE module) {
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;) {
        const DWORD length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return std::wstring();
        }
        if (length < buffer.size() - 1) {
            buffer[length] = L'\0';
            return buffer.data();
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::wstring ModuleDirectory() {
    return ParentDirectory(GetModuleFilePath(nullptr));
}

std::optional<uint16_t> GetPeMachine(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }

    IMAGE_DOS_HEADER dos{};
    DWORD read = 0;
    bool ok = ReadFile(file, &dos, sizeof(dos), &read, nullptr) && read == sizeof(dos) && dos.e_magic == IMAGE_DOS_SIGNATURE;
    uint16_t machine = 0;
    if (ok && dos.e_lfanew > 0) {
        LARGE_INTEGER offset{};
        offset.QuadPart = dos.e_lfanew;
        if (SetFilePointerEx(file, offset, nullptr, FILE_BEGIN)) {
            DWORD signature = 0;
            IMAGE_FILE_HEADER header{};
            ok = ReadFile(file, &signature, sizeof(signature), &read, nullptr) && read == sizeof(signature) &&
                 signature == IMAGE_NT_SIGNATURE &&
                 ReadFile(file, &header, sizeof(header), &read, nullptr) && read == sizeof(header);
            if (ok) {
                machine = header.Machine;
            }
        }
    }
    CloseHandle(file);
    if (!ok) {
        return std::nullopt;
    }
    return machine;
}

bool PathsEqual(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

}  // namespace da
