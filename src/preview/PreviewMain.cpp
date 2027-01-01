// Development preview host for the "Привязка устройств" property page. It creates the same page
// as the shell extension inside a standalone single-page property sheet, so the UI can be
// inspected without opening Explorer.
//
// Usage: DeviceAffinityPagePreview.exe [path-to-exe]

#include "Capabilities.h"
#include "Localization.h"
#include "PathUtil.h"
#include "PropertyPage.h"
#include "PreviewOptions.h"

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <prsht.h>

// Request Common Controls v6 visual styles for the preview process only. The shell DLL does not
// embed this dependency: Explorer decides which common controls version its process uses.
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

#ifndef NDEBUG
// Debug-only synthetic topology for visual checks on machines without the corresponding hardware.
// Each processor is a separate physical package (CPU<N>, CpuCore::processorIndex).
// Hybrid: one CPU with 4 multithreaded performance cores and 6 single-threaded efficiency cores.
// Dual: two CPUs, each with 4 multithreaded performance cores and 2 efficiency cores.
// Many: one CPU with 28 multithreaded cores.
da::CpuTopology MakeDemoTopology(int processors, int performanceCores, int efficiencyCores, int threadsPerCore) {
    da::CpuTopology topology;
    uint32_t nextBit = 0;
    uint8_t efficiencyClass = 0;
    for (int p = 0; p < processors; ++p) {
        auto appendCores = [&](int count, uint8_t cls, int threads) {
            for (int i = 0; i < count; ++i) {
                da::CpuCore core;
                core.index = static_cast<uint32_t>(topology.cores.size());
                core.processorIndex = static_cast<uint32_t>(p);
                core.efficiencyClass = cls;
                for (int t = 0; t < threads; ++t) {
                    da::LogicalCpu cpu;
                    cpu.group = 0;
                    cpu.indexInGroup = static_cast<uint8_t>(nextBit);
                    cpu.globalIndex = nextBit;
                    cpu.coreIndex = core.index;
                    cpu.threadIndex = static_cast<uint8_t>(t);
                    ++nextBit;
                    core.threads.push_back(cpu);
                }
                topology.cores.push_back(std::move(core));
            }
        };
        appendCores(performanceCores, efficiencyClass, threadsPerCore);
        if (efficiencyCores > 0) {
            appendCores(efficiencyCores, static_cast<uint8_t>(efficiencyClass + 1), 1);
        }
    }
    const uint64_t mask = nextBit >= 64 ? ~0ull : ((1ull << nextBit) - 1ull);
    if (mask != 0) {
        topology.groups.push_back(da::GroupMask{0, mask});
    }
    return topology;
}
#endif  // NDEBUG

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&controls);

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
        da::LocalizedMessageBox(nullptr, L"Не удалось разобрать командную строку предпросмотра.",
                    L"Привязка устройств", MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 2;
    }

    da::PreviewOptions options;
    std::wstring argumentError;
#ifndef NDEBUG
    const bool allowCpuDemo = true;
#else
    const bool allowCpuDemo = false;
#endif
    const bool parsed = da::ParsePreviewArguments(argc, argv, allowCpuDemo, options, argumentError);
    LocalFree(argv);
    if (!parsed) {
        da::LocalizedMessageBox(nullptr, argumentError.c_str(), L"Привязка устройств", MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 2;
    }
    if (options.help) {
        da::LocalizedMessageBox(nullptr,
                    L"Предпросмотр вкладки «Привязка устройств».\n\n"
                    L"Использование: DeviceAffinityPagePreview.exe [путь к .exe]\n"
#ifndef NDEBUG
                    L"          [--cpu-demo hybrid|dual|many]\n\n"
#endif
                    L"Без аргументов страница открывается для самого файла предпросмотра.\n"
#ifndef NDEBUG
                    L"--cpu-demo hybrid — CPU0: 4 P с SMT + 6 E;\n"
                    L"--cpu-demo dual — два процессора CPU0 и CPU1, по 4 P с SMT + 2 E;\n"
                    L"--cpu-demo many — CPU0: 28 ядер с SMT для проверки прокрутки."
#endif
                    ,
                    L"Привязка устройств", MB_OK | MB_ICONINFORMATION);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 0;
    }

    std::wstring exePath = options.exePath;
#ifndef NDEBUG
    const std::wstring cpuDemo = options.cpuDemo;
    if (!cpuDemo.empty() && cpuDemo != L"hybrid" && cpuDemo != L"dual" && cpuDemo != L"many") {
        da::LocalizedMessageBox(nullptr, L"Неизвестный профиль --cpu-demo. Доступны: hybrid, dual, many.",
                    L"Привязка устройств", MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 2;
    }
#endif
    if (exePath.empty()) {
        exePath = da::GetModuleFilePath(nullptr);
    }
    if (!da::HasExeExtension(exePath) || !da::FileExists(exePath)) {
        const std::wstring message = da::LocalizeTextPreservingDynamic(L"Исполняемый файл не найден: " + exePath,
                                                                       {exePath});
        const std::wstring caption = da::LocalizeText(L"Привязка устройств");
        ::MessageBoxW(nullptr, message.c_str(), caption.c_str(), MB_OK | MB_ICONERROR);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 2;
    }
    exePath = da::CanonicalizePath(exePath);

    da::Capabilities capabilities = da::DetectCapabilities();
#ifndef NDEBUG
    if (cpuDemo == L"hybrid") {
        capabilities.cpu = MakeDemoTopology(1, 4, 6, 2);
        capabilities.features.cpuAffinity = true;
    } else if (cpuDemo == L"dual") {
        capabilities.cpu = MakeDemoTopology(2, 4, 2, 2);
        capabilities.features.cpuAffinity = true;
    } else if (cpuDemo == L"many") {
        capabilities.cpu = MakeDemoTopology(1, 28, 0, 2);
        capabilities.features.cpuAffinity = true;
    }
#endif
    if (!capabilities.features.Any()) {
        da::LocalizedMessageBox(nullptr,
                    L"На этой системе нет доступных настроек привязки устройств: требуется несколько логических "
                    L"процессоров или несколько графических процессоров (GPU) и подходящая версия Windows.",
                    L"Привязка устройств", MB_OK | MB_ICONINFORMATION);
        if (SUCCEEDED(comResult)) {
            CoUninitialize();
        }
        return 0;
    }

    // PSH_PROPSHEETPAGE takes page templates (not created HPROPSHEETPAGE handles), so use the
    // same FillDeviceAffinityPage helper the shell extension uses internally.
    PROPSHEETPAGEW page{};
    da::FillDeviceAffinityPage(page, instance, exePath, std::move(capabilities));

    // Translate the static caption separately so a filename containing a Russian UI phrase is
    // preserved verbatim, including filenames with spaces.
    const std::wstring caption = da::LocalizeText(L"Привязка устройств — ") + da::FileNamePart(exePath);
    PROPSHEETHEADERW sheet{};
    sheet.dwSize = sizeof(sheet);
    sheet.dwFlags = PSH_PROPSHEETPAGE | PSH_NOCONTEXTHELP;
    sheet.hInstance = instance;
    sheet.pszCaption = caption.c_str();
    sheet.nPages = 1;
    sheet.ppsp = &page;

    const INT_PTR result = PropertySheetW(&sheet);
    da::CompleteDeviceAffinityPageCreation(page, result >= 0);
    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
    return result < 0 ? 1 : 0;
}
