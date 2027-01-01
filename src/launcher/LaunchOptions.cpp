#include "LaunchOptions.h"

#include "PathUtil.h"
#include "StringUtil.h"
#include "ErrorText.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

namespace da {

using Microsoft::WRL::ComPtr;

namespace {

bool IsSeparator(wchar_t c) {
    return c == L' ' || c == L'\t' || c == L'\n' || c == L'\r';
}

// Reads one Windows command-line token starting at pos. Quotes may occur anywhere in a token;
// backslashes follow the usual CommandLineToArgvW rules. Advances pos to the raw token end.
bool NextToken(const std::wstring& text, size_t& pos, std::wstring& token) {
    token.clear();
    while (pos < text.size() && IsSeparator(text[pos])) {
        ++pos;
    }
    if (pos >= text.size()) {
        return false;
    }

    bool inQuotes = false;
    while (pos < text.size()) {
        const wchar_t c = text[pos];
        if (!inQuotes && IsSeparator(c)) {
            break;
        }

        if (c == L'\\') {
            const size_t begin = pos;
            while (pos < text.size() && text[pos] == L'\\') {
                ++pos;
            }
            const size_t count = pos - begin;
            if (pos < text.size() && text[pos] == L'"') {
                // Backslash pairs produce literal backslashes. An odd backslash escapes the
                // quote; an even number leaves the quote to toggle quoted mode.
                token.append(count / 2, L'\\');
                ++pos;
                if ((count & 1) != 0) {
                    token.push_back(L'"');
                } else {
                    inQuotes = !inQuotes;
                }
            } else {
                token.append(count, L'\\');
            }
            continue;
        }

        if (c == L'"') {
            ++pos;
            inQuotes = !inQuotes;
            continue;
        }

        token.push_back(c);
        ++pos;
    }
    return true;
}

int ShowCommandFromLink(int value) {
    switch (value) {
        case SW_SHOWNORMAL:
        case SW_SHOWMAXIMIZED:
        case SW_SHOWMINIMIZED:
        case SW_SHOWMINNOACTIVE:
            return value;
        default:
            return SW_SHOWNORMAL;
    }
}

}  // namespace

std::wstring GetRawArgumentTail(const std::wstring& commandLine) {
    size_t pos = 0;
    std::wstring program;
    if (!NextToken(commandLine, pos, program)) {
        return std::wstring();
    }
    while (pos < commandLine.size() && IsSeparator(commandLine[pos])) {
        ++pos;
    }
    return commandLine.substr(pos);
}

bool ParseLauncherArguments(const std::wstring& commandLine, LauncherInvocation& invocation, bool& helpRequested,
                            std::wstring* error) {
    invocation = LauncherInvocation{};
    helpRequested = false;

    size_t pos = 0;
    std::wstring program;
    NextToken(commandLine, pos, program);  // Skip the launcher path.

    for (;;) {
        const size_t tokenStart = pos;
        std::wstring token;
        if (!NextToken(commandLine, pos, token)) {
            if (error != nullptr) {
                *error = L"Не указано приложение для запуска.";
            }
            return false;
        }

        if (token == L"--help" || token == L"-h" || token == L"/?") {
            helpRequested = true;
            return true;
        }
        if (token == L"--wait") {
            invocation.wait = true;
            continue;
        }
        if (token == L"--quiet") {
            invocation.quiet = true;
            continue;
        }
        if (token == L"--working-directory") {
            std::wstring directory;
            if (!NextToken(commandLine, pos, directory)) {
                if (error != nullptr) {
                    *error = L"Не указан рабочий каталог для делегированного запуска.";
                }
                return false;
            }
            invocation.workingDirectory = directory;
            invocation.hasWorkingDirectory = true;
            continue;
        }
        if (token == L"--show-command") {
            std::wstring value;
            if (!NextToken(commandLine, pos, value)) {
                if (error != nullptr) {
                    *error = L"Не указан режим отображения для делегированного запуска.";
                }
                return false;
            }
            uint32_t show = 0;
            if (!ParseUInt32(value, show) || show > 0x7FFFFFFFu) {
                if (error != nullptr) {
                    *error = L"Некорректный режим отображения для делегированного запуска.";
                }
                return false;
            }
            invocation.showCommand = ShowCommandFromLink(static_cast<int>(show));
            invocation.hasShowCommand = true;
            continue;
        }
        if (token == L"--") {
            std::wstring target;
            if (!NextToken(commandLine, pos, target)) {
                if (error != nullptr) {
                    *error = L"Не указано приложение для запуска.";
                }
                return false;
            }
            invocation.targetPath = target;
            break;
        }
        if (token.rfind(L"--", 0) == 0) {
            if (error != nullptr) {
                *error = L"Неизвестный параметр лаунчера: " + token;
            }
            return false;
        }

        invocation.targetPath = token;
        (void)tokenStart;
        break;
    }

    // Everything after the target token is forwarded verbatim (raw argument string).
    if (pos < commandLine.size()) {
        while (pos < commandLine.size() && IsSeparator(commandLine[pos])) {
            ++pos;
        }
        invocation.extraArguments = commandLine.substr(pos);
    }
    if (invocation.targetPath.empty()) {
        if (error != nullptr) {
            *error = L"Не указано приложение для запуска.";
        }
        return false;
    }
    return true;
}

bool ResolveTargetPath(const LauncherInvocation& invocation, ResolvedTarget& target, std::wstring* error) {
    target = ResolvedTarget{};

    const std::wstring rawPath = invocation.targetPath;
    const std::wstring extension = ParentDirectory(rawPath).empty() ? rawPath : FileNamePart(rawPath);
    const bool isLink = extension.size() > 4 && _wcsicmp(extension.c_str() + extension.size() - 4, L".lnk") == 0;
    const bool isExe = HasExeExtension(rawPath);

    std::wstring exePath;
    std::wstring arguments = invocation.extraArguments;
    std::wstring workingDirectory;
    int showCommand = SW_SHOWNORMAL;

    if (isLink) {
        if (!FileExists(rawPath)) {
            if (error != nullptr) {
                *error = L"Ярлык не найден: " + rawPath;
            }
            return false;
        }

        ComPtr<IShellLinkW> link;
        HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
        if (FAILED(hr) || link == nullptr) {
            if (error != nullptr) {
                *error = L"Не удалось создать объект оболочки для чтения ярлыка: " + FormatHResult(hr);
            }
            return false;
        }
        ComPtr<IPersistFile> persist;
        hr = link.As(&persist);
        if (FAILED(hr) || persist == nullptr) {
            if (error != nullptr) {
                *error = L"Не удалось получить интерфейс IPersistFile: " + FormatHResult(hr);
            }
            return false;
        }
        hr = persist->Load(rawPath.c_str(), STGM_READ);
        if (FAILED(hr)) {
            if (error != nullptr) {
                *error = L"Не удалось прочитать ярлык «" + rawPath + L"»: " + FormatHResult(hr);
            }
            return false;
        }

        wchar_t pathBuffer[32768]{};
        hr = link->GetPath(pathBuffer, static_cast<int>(std::size(pathBuffer)), nullptr, 0);
        if (FAILED(hr) || pathBuffer[0] == L'\0') {
            if (error != nullptr) {
                *error = L"Ярлык «" + rawPath + L"» не содержит пути к приложению.";
            }
            return false;
        }
        exePath = pathBuffer;

        wchar_t argsBuffer[32768]{};
        if (SUCCEEDED(link->GetArguments(argsBuffer, static_cast<int>(std::size(argsBuffer))))) {
            const std::wstring linkArguments = Trim(argsBuffer);
            if (!linkArguments.empty()) {
                arguments = arguments.empty() ? linkArguments : linkArguments + L" " + arguments;
            }
        }

        wchar_t dirBuffer[32768]{};
        if (SUCCEEDED(link->GetWorkingDirectory(dirBuffer, static_cast<int>(std::size(dirBuffer))))) {
            workingDirectory = dirBuffer;
        }
        int show = SW_SHOWNORMAL;
        if (SUCCEEDED(link->GetShowCmd(&show))) {
            showCommand = ShowCommandFromLink(show);
        }

        if (!HasExeExtension(exePath)) {
            if (error != nullptr) {
                *error = L"Ярлык «" + rawPath + L"» указывает не на исполняемый файл (.exe): " + exePath;
            }
            return false;
        }
        if (!FileExists(exePath)) {
            if (error != nullptr) {
                *error = L"Приложение, на которое указывает ярлык, не найдено: " + exePath;
            }
            return false;
        }
    } else if (isExe) {
        exePath = rawPath;
        if (!FileExists(exePath)) {
            if (error != nullptr) {
                *error = L"Приложение не найдено: " + rawPath;
            }
            return false;
        }
    } else {
        if (error != nullptr) {
            *error = L"Поддерживаются только исполняемые файлы (.exe) и ярлыки на них (.lnk): " + rawPath;
        }
        return false;
    }

    if (invocation.hasWorkingDirectory) {
        workingDirectory = invocation.workingDirectory;
    }
    if (invocation.hasShowCommand) {
        showCommand = invocation.showCommand;
    }
    target.exePath = CanonicalizePath(exePath);
    target.arguments = arguments;
    // Preserve the launch directory across x64-to-x86 delegation. The helper starts in its own
    // module directory, so a relative directory must be absolutized before that transition.
    target.workingDirectory = workingDirectory.empty() ? std::wstring() : CanonicalizePath(workingDirectory);
    target.showCommand = showCommand;
    return true;
}

}  // namespace da
