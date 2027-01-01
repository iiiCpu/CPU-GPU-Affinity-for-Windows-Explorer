#pragma once

#include <string>

namespace da {

struct PreviewOptions {
    std::wstring exePath;
    std::wstring cpuDemo;
    bool help = false;
};

// Parses the preview host command line. Demo options are accepted only when allowCpuDemo is true
// (the demo profiles are Debug-only). The executable path is optional and may appear only once.
inline bool ParsePreviewArguments(int argc, const wchar_t* const argv[], bool allowCpuDemo,
                                  PreviewOptions& options, std::wstring& error) {
    options = PreviewOptions{};
    error.clear();
    if (argv == nullptr || argc < 0) {
        error = L"Не удалось разобрать командную строку предпросмотра.";
        return false;
    }

    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i] != nullptr ? argv[i] : L"";
        if (arg == L"--help" || arg == L"-h" || arg == L"/?") {
            options.help = true;
            return true;
        }
        if (allowCpuDemo && arg == L"--cpu-demo") {
            if (i + 1 >= argc || argv[i + 1] == nullptr || argv[i + 1][0] == L'\0') {
                error = L"Не указан профиль --cpu-demo. Доступны: hybrid, dual, many.";
                return false;
            }
            options.cpuDemo = argv[++i];
            continue;
        }
        if (allowCpuDemo && arg.rfind(L"--cpu-demo=", 0) == 0) {
            options.cpuDemo = arg.substr(std::wstring(L"--cpu-demo=").size());
            if (options.cpuDemo.empty()) {
                error = L"Не указан профиль --cpu-demo. Доступны: hybrid, dual, many.";
                return false;
            }
            continue;
        }
        if (arg.rfind(L"--", 0) == 0 || arg.rfind(L"-", 0) == 0) {
            error = L"Неизвестный параметр предпросмотра: " + arg;
            return false;
        }
        if (!options.exePath.empty()) {
            error = L"Можно указать только один исполняемый файл для предпросмотра.";
            return false;
        }
        options.exePath = arg;
    }
    return true;
}

}  // namespace da
