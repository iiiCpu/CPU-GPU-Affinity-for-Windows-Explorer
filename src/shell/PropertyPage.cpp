#include "PropertyPage.h"

#include "CpuView.h"
#include "GpuPreferences.h"
#include "Localization.h"
#include "Log.h"
#include "PathUtil.h"
#include "Settings.h"
#include "StringUtil.h"
#include "Types.h"
#include "resource.h"

#include <windows.h>
#include <commctrl.h>

#include <algorithm>
#include <string>
#include <vector>

// Classic commctrl.h defined DWL_MSGRESULT; some SDK builds no longer expose it.
#ifndef DWL_MSGRESULT
#define DWL_MSGRESULT 0
#endif

namespace da {

const wchar_t* DeviceAffinityPageTitle() {
    static thread_local std::wstring title;
    title = LocalizeText(L"Привязка устройств");
    return title.c_str();
}

bool IsAgentRunning() {
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, kAgentMutexName);
    if (mutex == nullptr) {
        return false;
    }
    CloseHandle(mutex);
    return true;
}

std::wstring BuildFooterText(bool showCpu, bool showThreads, bool showGpu, bool agentRunning) {
    std::wstring text;
    auto append = [&text](const std::wstring& sentence) {
        if (!text.empty()) {
            text.push_back(L' ');
        }
        text += sentence;
    };

    if (showCpu && showThreads) {
        if (agentRunning) {
            append(L"Агент запущен: привязка CPU применяется к новым процессам автоматически. Лимит потоков действует "
                   L"только при запуске через контекстное меню.");
        } else {
            append(L"Фоновый агент не запущен: привязка CPU и лимит потоков действуют при запуске через "
                   L"контекстное меню.");
        }
    } else if (showCpu) {
        if (agentRunning) {
            append(L"Агент запущен: привязка CPU применяется к новым процессам автоматически.");
        } else {
            append(L"Фоновый агент не запущен: привязка CPU действует при запуске через DeviceAffinityLauncher.exe.");
        }
    } else if (showThreads) {
        append(L"Лимит потоков действует при запуске через контекстное меню.");
    }
    if (showGpu) {
        append(L"Предпочтение GPU применяется Windows после перезапуска приложения (для DirectX).");
    }
    return text;
}

namespace {

// Layout rectangles from shell.rc (dialog units), kept in sync manually.
// The page is 203x238 DLU (356x447 px at 96 DPI) — the same size as the standard Explorer file
// properties page, so the property sheet does not grow when this tab is added.
constexpr int kCpuTop = 5;
constexpr int kCpuHeight = 112;
constexpr int kThreadsTop = 120;
constexpr int kThreadsHeight = 32;
constexpr int kGpuTop = 155;
constexpr int kGpuHeight = 33;
constexpr int kFooterTop = 191;
constexpr int kSectionGap = 3;

struct SectionLayout {
    bool visible = false;
    int originalTop = 0;
    int height = 0;
    std::vector<int> controlIds;
};

#ifndef NDEBUG
volatile LONG g_pageContextCount = 0;
#endif

struct PageContext {
    // Creation and PSPCB_RELEASE can both happen before CreatePropertySheetPageW/PropertySheetW
    // returns. Defer deletion until CompleteDeviceAffinityPageCreation has resolved ownership.
    bool creationPending = true;
    bool releaseRequested = false;

    HINSTANCE instance = nullptr;
    std::wstring exePath;
    Capabilities capabilities;

    AppSettings loadedSettings;
    GpuChoice loadedGpu;

    std::vector<GpuChoice> comboChoices;
    std::vector<SectionLayout> sections;

    HWND dialog = nullptr;
    HWND cpuView = nullptr;
    HWND edit = nullptr;
    HWND combo = nullptr;
    HWND footer = nullptr;

    bool suppressNotifications = true;
    bool layoutApplied = false;
    bool settingsLoadFailed = false;
    bool gpuLoadFailed = false;
    bool gpuEditChanged = false;
};

void DeletePageContext(PageContext* ctx) {
    if (ctx == nullptr) {
        return;
    }
#ifndef NDEBUG
    InterlockedDecrement(&g_pageContextCount);
#endif
    delete ctx;
}

PageContext* GetContext(HWND hwnd) {
    return reinterpret_cast<PageContext*>(GetWindowLongPtrW(hwnd, DWLP_USER));
}

void NotifyChanged(PageContext* ctx) {
    if (!ctx->suppressNotifications) {
        LocalizedSendMessage(GetParent(ctx->dialog), PSM_CHANGED, reinterpret_cast<WPARAM>(ctx->dialog), 0);
    }
}

void UpdateFooter(PageContext* ctx) {
    if (ctx->footer == nullptr) {
        return;
    }
    const FeatureAvailability& f = ctx->capabilities.features;
    const std::wstring text = BuildFooterText(f.cpuAffinity, f.threadLimit, f.gpuPreference, IsAgentRunning());
    LocalizedSetWindowText(ctx->footer, text.c_str());
}

bool InitCpuView(PageContext* ctx) {
    HWND placeholder = GetDlgItem(ctx->dialog, IDC_CPU_VIEW);
    if (placeholder == nullptr) {
        return false;
    }

    // The dialog template hosts a Static placeholder (a custom control cannot be declared in a
    // dialog resource); replace it with the real CPU view, keeping the same position and ID.
    RECT rect{};
    GetWindowRect(placeholder, &rect);
    MapWindowPoints(nullptr, ctx->dialog, reinterpret_cast<LPPOINT>(&rect), 2);

    const HFONT font = reinterpret_cast<HFONT>(LocalizedSendMessage(ctx->dialog, WM_GETFONT, 0, 0));
    // Create the replacement before destroying the placeholder. If creation fails, the original
    // placeholder remains intact instead of leaving a live but incomplete property page.
    HWND view = CreateCpuView(ctx->dialog, ctx->instance, IDC_CPU_VIEW, font, rect, ctx->capabilities.cpu,
                              ctx->loadedSettings.affinity);
    if (view == nullptr) {
        return false;
    }
    DestroyWindow(placeholder);
    // Keep the view above the CPU group box in z-order: the group box paints its background and
    // would otherwise cover the custom control. It is also first in Tab order, ahead of the thread
    // limit and GPU fields.
    SetWindowPos(view, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    ctx->cpuView = view;
    return true;
}

void InitCombo(PageContext* ctx) {
    HWND combo = GetDlgItem(ctx->dialog, IDC_GPU_COMBO);
    ctx->combo = combo;

    ctx->comboChoices.clear();
    ctx->comboChoices.push_back(GpuChoice{GpuChoiceKind::Default, L""});
    ctx->comboChoices.push_back(GpuChoice{GpuChoiceKind::PowerSaving, L""});
    ctx->comboChoices.push_back(GpuChoice{GpuChoiceKind::HighPerformance, L""});

    if (ctx->capabilities.features.specificGpu) {
        std::vector<GpuAdapter> unique;
        for (const GpuAdapter& gpu : ctx->capabilities.gpus) {
            const bool duplicate = std::any_of(unique.begin(), unique.end(), [&](const GpuAdapter& seen) {
                return EqualsNoCase(seen.specificId, gpu.specificId);
            });
            if (!duplicate) {
                unique.push_back(gpu);
            }
        }
        for (const GpuAdapter& gpu : unique) {
            ctx->comboChoices.push_back(GpuChoice{GpuChoiceKind::Specific, gpu.specificId});
        }
    }

    const wchar_t* labels[] = {L"По умолчанию (решение Windows)", L"Энергосбережение", L"Высокая производительность"};
    for (size_t i = 0; i < ctx->comboChoices.size(); ++i) {
        std::wstring label;
        if (i < 3) {
            label = LocalizeText(labels[i]);
        } else {
            // Find the adapter by its identifier; duplicates were dropped above.
            const GpuAdapter* adapter = nullptr;
            for (const GpuAdapter& gpu : ctx->capabilities.gpus) {
                if (EqualsNoCase(gpu.specificId, ctx->comboChoices[i].adapterId)) {
                    adapter = &gpu;
                    break;
                }
            }
            // Only the device name is shown; the section title already explains what the list is for.
            // Keep the hardware-provided description verbatim and localize only the memory unit.
            if (adapter != nullptr) {
                label = adapter->description;
                const std::wstring memory = FormatGpuMemory(adapter->dedicatedVideoMemory);
                if (!memory.empty()) {
                    label += L" (" + LocalizeText(memory) + L")";
                }
            } else {
                label = ctx->comboChoices[i].adapterId;
            }
        }
        // The label is already localized. Use the raw API for CB_ADDSTRING so a hardware name or
        // an adapter identifier containing a Russian UI phrase is never translated a second time.
        const LRESULT index = ::SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        if (index != CB_ERR) {
            LocalizedSendMessage(combo, CB_SETITEMDATA, static_cast<WPARAM>(index), static_cast<LPARAM>(i));
        }
    }

    // Select the stored choice. A specific adapter that is no longer present falls back to "Default".
    int selection = 0;
    for (size_t i = 0; i < ctx->comboChoices.size(); ++i) {
        if (ctx->comboChoices[i] == ctx->loadedGpu) {
            selection = static_cast<int>(i);
            break;
        }
    }
    LocalizedSendMessage(combo, CB_SETCURSEL, static_cast<WPARAM>(selection), 0);
}

HWND LayoutControl(const PageContext* ctx, int id) {
    return id == IDC_CPU_VIEW ? ctx->cpuView : GetDlgItem(ctx->dialog, id);
}

void ApplyLayout(PageContext* ctx) {
    ctx->sections.clear();
    const FeatureAvailability& f = ctx->capabilities.features;

    SectionLayout cpuSection;
    cpuSection.visible = f.cpuAffinity;
    cpuSection.originalTop = kCpuTop;
    cpuSection.height = kCpuHeight;
    cpuSection.controlIds = {IDC_CPU_GROUP, IDC_CPU_VIEW};
    ctx->sections.push_back(cpuSection);

    SectionLayout threadsSection;
    threadsSection.visible = f.threadLimit;
    threadsSection.originalTop = kThreadsTop;
    threadsSection.height = kThreadsHeight;
    threadsSection.controlIds = {IDC_THREADS_GROUP, IDC_THREADS_LABEL, IDC_THREADS_EDIT, IDC_THREADS_HINT};
    ctx->sections.push_back(threadsSection);

    SectionLayout gpuSection;
    gpuSection.visible = f.gpuPreference;
    gpuSection.originalTop = kGpuTop;
    gpuSection.height = kGpuHeight;
    gpuSection.controlIds = {IDC_GPU_GROUP, IDC_GPU_LABEL, IDC_GPU_COMBO};
    ctx->sections.push_back(gpuSection);

    // Section coordinates are in dialog units. Map a vertical DLU shift to pixels through the
    // dialog manager so the layout matches the template metrics on every DPI/font.
    auto verticalShiftPixels = [dialog = ctx->dialog](int deltaDlu) {
        if (deltaDlu == 0) {
            return 0;
        }
        RECT shift{0, 0, 0, deltaDlu};
        MapDialogRect(dialog, &shift);
        return static_cast<int>(shift.bottom);
    };

    int top = kCpuTop;
    for (size_t s = 0; s < ctx->sections.size(); ++s) {
        SectionLayout& section = ctx->sections[s];
        if (!section.visible) {
            for (int id : section.controlIds) {
                HWND control = LayoutControl(ctx, id);
                if (control != nullptr) {
                    ShowWindow(control, SW_HIDE);
                }
            }
            continue;
        }

        const int dy = verticalShiftPixels(top - section.originalTop);
        for (int id : section.controlIds) {
            HWND control = LayoutControl(ctx, id);
            if (control == nullptr) {
                continue;
            }
            if (dy != 0) {
                RECT rect{};
                GetWindowRect(control, &rect);
                POINT origin{rect.left, rect.top};
                ScreenToClient(ctx->dialog, &origin);
                SetWindowPos(control, nullptr, origin.x, origin.y + dy, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            ShowWindow(control, SW_SHOW);
        }
        top += section.height + kSectionGap;
    }

    if (ctx->footer != nullptr) {
        const int dy = verticalShiftPixels(top - kFooterTop);
        RECT rect{};
        GetWindowRect(ctx->footer, &rect);
        POINT origin{rect.left, rect.top};
        ScreenToClient(ctx->dialog, &origin);
        SetWindowPos(ctx->footer, nullptr, origin.x, origin.y + dy, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ctx->layoutApplied = true;
}

void LocalizePropertySheetButtons(HWND page) {
    const HWND root = GetAncestor(page, GA_ROOT);
    if (root == nullptr) {
        return;
    }
    // Standard property-sheet button IDs. IDAPPLY is not exposed by all SDK versions; 0x3021 is
    // the comctl32 value used by the property sheet for its Apply button.
    constexpr int kApplyButtonId = 0x3021;
    struct ButtonText {
        int id;
        const wchar_t* source;
    };
    const ButtonText buttons[] = {
        {IDOK, L"ОК"},
        {IDCANCEL, L"Отмена"},
        {kApplyButtonId, L"При&менить"},
        {IDHELP, L"Справка"},
    };
    for (const ButtonText& button : buttons) {
        const HWND hwnd = GetDlgItem(root, button.id);
        if (hwnd == nullptr) {
            continue;
        }
        const std::wstring text = LocalizeText(button.source);
        ::SetWindowTextW(hwnd, text.c_str());
    }
}

bool InitializePage(PageContext* ctx, HWND hwnd) {
    ctx->dialog = hwnd;
    SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(ctx));
    ctx->suppressNotifications = true;

    // The dialog template is Russian; translate its labels for the active language.
    LocalizeWindowTextTree(hwnd);

    const SettingsStore store;
    std::wstring error;
    if (!store.Load(ctx->exePath, ctx->capabilities.cpu, ctx->loadedSettings, &error)) {
        ctx->settingsLoadFailed = true;
        LogLine(L"page", L"Settings load failed: " + error);
    }
    std::wstring gpuError;
    if (!TryReadGpuPreference(ctx->exePath, ctx->loadedGpu, &gpuError)) {
        ctx->gpuLoadFailed = true;
        LogLine(L"page", L"GPU preference load failed: " + gpuError);
    }

    ctx->footer = GetDlgItem(hwnd, IDC_FOOTER);
    ctx->edit = GetDlgItem(hwnd, IDC_THREADS_EDIT);
    if (ctx->edit != nullptr) {
        LocalizedSendMessage(ctx->edit, EM_SETLIMITTEXT, 4, 0);
        const std::wstring threadsText =
            ctx->loadedSettings.maxThreads > 0 ? std::to_wstring(ctx->loadedSettings.maxThreads) : L"";
        LocalizedSetWindowText(ctx->edit, threadsText.c_str());
    }

    if (!InitCpuView(ctx)) {
        return false;
    }
    InitCombo(ctx);
    ApplyLayout(ctx);
    UpdateFooter(ctx);
    LocalizePropertySheetButtons(hwnd);

    ctx->suppressNotifications = false;
    return true;
}

LRESULT ApplyPage(PageContext* ctx) {
    const FeatureAvailability& f = ctx->capabilities.features;
    const CpuTopology& topology = ctx->capabilities.cpu;
    const HWND hwnd = ctx->dialog;

    if (ctx->settingsLoadFailed) {
        LocalizedMessageBox(hwnd,
                            L"Не удалось прочитать сохраненные параметры. Изменения не были применены, "
                            L"чтобы не перезаписать существующие настройки.",
                            DeviceAffinityPageTitle(), MB_OK | MB_ICONERROR);
        return PSNRET_INVALID_NOCHANGEPAGE;
    }

    AppSettings result = ctx->loadedSettings;

    if (f.cpuAffinity) {
        if (GetCpuViewSelectedThreadCount(ctx->cpuView) == 0) {
            LocalizedMessageBox(hwnd,
                        L"Нельзя применить пустой выбор процессоров. Отметьте хотя бы один логический процессор, "
                        L"чтобы приложение могло работать.",
                        DeviceAffinityPageTitle(), MB_OK | MB_ICONWARNING);
            return PSNRET_INVALID_NOCHANGEPAGE;
        }
        AppSettings affinityOnly;
        affinityOnly.affinity = GetCpuViewSelection(ctx->cpuView);
        result.affinity = NormalizeSettings(affinityOnly, topology).affinity;
    }

    if (f.threadLimit) {
        wchar_t threadsText[32]{};
        if (ctx->edit != nullptr) {
            GetWindowTextW(ctx->edit, threadsText, static_cast<int>(std::size(threadsText)));
        }
        const std::wstring trimmed = Trim(threadsText);
        uint32_t threads = 0;
        if (!trimmed.empty()) {
            // "0" means "no limit" and is stored as the absence of a limit, same as an empty field.
            if (!ParseUInt32(trimmed, threads) || threads > kMaxAllowedThreadLimit) {
                LocalizedMessageBox(hwnd, L"Лимит потоков должен быть целым числом от 1 до 4096. Оставьте поле пустым или "
                                  L"укажите 0, чтобы не ограничивать число потоков.",
                            DeviceAffinityPageTitle(), MB_OK | MB_ICONWARNING);
                SetFocus(ctx->edit);
                return PSNRET_INVALID_NOCHANGEPAGE;
            }
        }
        result.maxThreads = threads;
    }

    const bool settingsChanged = SerializeSettings(result) != SerializeSettings(ctx->loadedSettings);

    GpuChoice chosenGpu = ctx->loadedGpu;
    bool gpuChanged = false;
    if (f.gpuPreference && ctx->combo != nullptr && ctx->gpuEditChanged) {
        const LRESULT selection = LocalizedSendMessage(ctx->combo, CB_GETCURSEL, 0, 0);
        const LRESULT data = selection != CB_ERR ? LocalizedSendMessage(ctx->combo, CB_GETITEMDATA, static_cast<WPARAM>(selection), 0)
                                                 : CB_ERR;
        if (data != CB_ERR && static_cast<size_t>(data) < ctx->comboChoices.size()) {
            chosenGpu = ctx->comboChoices[static_cast<size_t>(data)];
            gpuChanged = !(chosenGpu == ctx->loadedGpu);
        }
    }

    if (f.gpuPreference && ctx->gpuLoadFailed && ctx->gpuEditChanged) {
        LocalizedMessageBox(hwnd,
                            L"Не удалось прочитать сохраненное предпочтение графического процессора. "
                            L"Изменение GPU не было применено, чтобы не перезаписать неизвестное значение.",
                            DeviceAffinityPageTitle(), MB_OK | MB_ICONERROR);
        return PSNRET_INVALID_NOCHANGEPAGE;
    }

    if (!settingsChanged && !gpuChanged) {
        ctx->gpuEditChanged = false;
        UpdateFooter(ctx);
        return PSNRET_NOERROR;
    }

    if (settingsChanged) {
        std::wstring error;
        if (!SettingsStore().Save(ctx->exePath, result, topology, &error)) {
            LocalizedMessageBox(hwnd, (L"Не удалось сохранить настройки приложения.\r\n" + error).c_str(),
                        DeviceAffinityPageTitle(), MB_OK | MB_ICONERROR);
            return PSNRET_INVALID_NOCHANGEPAGE;
        }
    }

    if (gpuChanged) {
        std::wstring error;
        if (!WriteGpuPreference(ctx->exePath, chosenGpu, &error)) {
            std::wstring message = L"Не удалось сохранить предпочтение графического процессора.\r\n" + error;
            if (settingsChanged) {
                // The settings value was written first. Restore the last known good value so a GPU
                // failure does not leave a partially applied property-page change.
                std::wstring rollbackError;
                if (!SettingsStore().Save(ctx->exePath, ctx->loadedSettings, topology, &rollbackError)) {
                    message += L"\r\nТакже не удалось восстановить прежние настройки приложения: " + rollbackError;
                }
            }
            LocalizedMessageBox(hwnd, message.c_str(), DeviceAffinityPageTitle(), MB_OK | MB_ICONERROR);
            return PSNRET_INVALID_NOCHANGEPAGE;
        }
        ctx->loadedGpu = chosenGpu;
    }

    if (settingsChanged) {
        ctx->loadedSettings = NormalizeSettings(result, topology);
    }
    ctx->gpuEditChanged = false;
    UpdateFooter(ctx);
    return PSNRET_NOERROR;
}

INT_PTR CALLBACK PageDlgProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_INITDIALOG: {
            // For property sheet pages WM_INITDIALOG receives a pointer to the (internal copy of
            // the) PROPSHEETPAGE structure; our own context is stored in its lParam member.
            const auto* page = reinterpret_cast<const PROPSHEETPAGEW*>(lParam);
            auto* ctx = page != nullptr ? reinterpret_cast<PageContext*>(page->lParam) : nullptr;
            if (ctx == nullptr) {
                return FALSE;
            }
            return InitializePage(ctx, hwnd) ? TRUE : FALSE;
        }
        case WM_NOTIFY: {
            PageContext* ctx = GetContext(hwnd);
            if (ctx == nullptr) {
                break;
            }
            const auto* header = reinterpret_cast<const NMHDR*>(lParam);
            if (header->code == PSN_APPLY) {
                SetWindowLongPtrW(hwnd, DWL_MSGRESULT, ApplyPage(ctx));
                return TRUE;
            }
            if (header->code == PSN_SETACTIVE) {
                LocalizePropertySheetButtons(hwnd);
                SetWindowLongPtrW(hwnd, DWL_MSGRESULT, 0);
                return TRUE;
            }
            if (header->code == PSN_KILLACTIVE) {
                SetWindowLongPtrW(hwnd, DWL_MSGRESULT, FALSE);
                return TRUE;
            }
            break;
        }
        case WM_COMMAND: {
            PageContext* ctx = GetContext(hwnd);
            if (ctx == nullptr) {
                break;
            }
            const int id = LOWORD(wParam);
            const int code = HIWORD(wParam);
            if (id == IDC_CPU_VIEW && code == kCpuViewSelectionChanged) {
                if (!ctx->suppressNotifications) {
                    NotifyChanged(ctx);
                }
                return TRUE;
            }
            if (id == IDC_THREADS_EDIT && code == EN_CHANGE) {
                if (!ctx->suppressNotifications) {
                    NotifyChanged(ctx);
                }
                return TRUE;
            }
            if (id == IDC_GPU_COMBO && code == CBN_SELCHANGE) {
                ctx->gpuEditChanged = true;
                if (!ctx->suppressNotifications) {
                    NotifyChanged(ctx);
                }
                return TRUE;
            }
            break;
        }
        case WM_DESTROY: {
            // The context itself is freed in PageCallback(PSPCB_RELEASE), which also covers pages
            // that are destroyed without their dialog ever being created. Just drop the pointer.
            SetWindowLongPtrW(hwnd, DWLP_USER, 0);
            break;
        }
        default:
            break;
    }
    return FALSE;
}

UINT CALLBACK PageCallback(HWND /*hwnd*/, UINT message, PROPSHEETPAGEW* page) {
    if (message == PSPCB_RELEASE && page != nullptr) {
        // PSPCB_RELEASE is sent both for pages that were shown and for pages that are destroyed
        // before their dialog is ever created, so this is the single owner of the context.
        auto* ctx = reinterpret_cast<PageContext*>(page->lParam);
        if (ctx == nullptr) {
            return 1;
        }
        ctx->releaseRequested = true;
        if (!ctx->creationPending) {
            page->lParam = 0;
            DeletePageContext(ctx);
        }
        // While creation is pending, leave page->lParam intact for the completion call.
    }
    return 1;
}

}  // namespace

namespace {

void FillDeviceAffinityPageImpl(PROPSHEETPAGEW& page, HINSTANCE instance, std::wstring exePath,
                                Capabilities capabilities) {
    auto* ctx = new PageContext();
#ifndef NDEBUG
    InterlockedIncrement(&g_pageContextCount);
#endif
    ctx->instance = instance;
    ctx->exePath = std::move(exePath);
    ctx->capabilities = std::move(capabilities);

    page = PROPSHEETPAGEW{};
    page.dwSize = sizeof(page);
    // PSP_USETITLE makes the property sheet use pszTitle as the tab label; without it the label
    // is taken from the dialog template, which has no caption and would leave the tab blank.
    page.dwFlags = PSP_DEFAULT | PSP_USECALLBACK | PSP_USETITLE;
    page.hInstance = instance;
    page.pszTemplate = MAKEINTRESOURCEW(IDD_DEVICE_AFFINITY_PAGE);
    page.pszTitle = DeviceAffinityPageTitle();
    page.pfnDlgProc = PageDlgProc;
    page.lParam = reinterpret_cast<LPARAM>(ctx);
    page.pfnCallback = PageCallback;
}

HPROPSHEETPAGE CreateFilledDeviceAffinityPage(PROPSHEETPAGEW& page) {
    const HPROPSHEETPAGE result = CreatePropertySheetPageW(&page);
    CompleteDeviceAffinityPageCreation(page, result != nullptr);
    return result;
}

}  // namespace

void CompleteDeviceAffinityPageCreation(PROPSHEETPAGEW& page, bool pageCreated) {
    auto* ctx = reinterpret_cast<PageContext*>(page.lParam);
    if (ctx == nullptr) {
        return;
    }
    ctx->creationPending = false;
    if (!pageCreated || ctx->releaseRequested) {
        // The page was not created, or it was already released while creation was pending.
        page.lParam = 0;
        DeletePageContext(ctx);
    }
    // Otherwise the live page owns the context until a later PSPCB_RELEASE.
}

void FillDeviceAffinityPage(PROPSHEETPAGEW& page, HINSTANCE instance, std::wstring exePath,
                            Capabilities capabilities) {
    ApplyInstallOptions(capabilities);
    FillDeviceAffinityPageImpl(page, instance, std::move(exePath), std::move(capabilities));
}

#ifndef NDEBUG
void FillDeviceAffinityPageForTest(PROPSHEETPAGEW& page, HINSTANCE instance, std::wstring exePath,
                                   Capabilities capabilities) {
    FillDeviceAffinityPageImpl(page, instance, std::move(exePath), std::move(capabilities));
}

LONG GetDeviceAffinityPageContextCount() {
    return InterlockedCompareExchange(&g_pageContextCount, 0, 0);
}

HPROPSHEETPAGE CreateDeviceAffinityPageForTest(PROPSHEETPAGEW& page, HINSTANCE instance,
                                               std::wstring exePath, Capabilities capabilities) {
    FillDeviceAffinityPageImpl(page, instance, std::move(exePath), std::move(capabilities));
    page.dwSize = 0;  // Force rejection before comctl32 creates a page or sends PSPCB_RELEASE.
    return CreateFilledDeviceAffinityPage(page);
}
#endif

HPROPSHEETPAGE CreateDeviceAffinityPage(HINSTANCE instance, std::wstring exePath, Capabilities capabilities) {
    PROPSHEETPAGEW page{};
    FillDeviceAffinityPage(page, instance, std::move(exePath), std::move(capabilities));
    return CreateFilledDeviceAffinityPage(page);
}

}  // namespace da
