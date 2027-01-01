// Shell extension smoke tests: COM in-proc server entry points, IShellExtInit/IShellPropSheetExt
// behaviour for .exe/.lnk/.txt/multi-file selections, and an end-to-end pass over the property
// page UI hosted in a modeless property sheet (list contents, combo contents, apply, cleanup).
//
// Run: shell_smoke_tests.exe [--filter <substring>] [--show-ui]
// Windows are hidden by default so automated builds do not flash property sheets on the desktop.

#include "Capabilities.h"
#include "Console.h"
#include "CpuView.h"
#include "GpuPreferences.h"
#include "Localization.h"
#include "PathUtil.h"
#include "PropertyPage.h"
#include "Registry.h"
#include "Settings.h"
#include "StringUtil.h"
#include "Types.h"
#include "resource.h"

#include <windows.h>
#include <commctrl.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlguid.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdarg>
#include <string>
#include <vector>

namespace {

using namespace da;
using Microsoft::WRL::ComPtr;

#ifndef DWL_MSGRESULT
#define DWL_MSGRESULT 0
#endif

int g_checks = 0;
int g_failures = 0;
std::wstring g_currentTest;
std::wstring g_filter;
std::wstring g_tempDir;
bool g_showUi = false;

std::wstring Format(const wchar_t* format, ...) {
    wchar_t buffer[2048]{};
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(buffer, _TRUNCATE, format, args);
    va_end(args);
    return buffer;
}

void ReportFailure(int line, const std::wstring& message) {
    ++g_failures;
    WriteStandardError(Format(L"FAIL [%s] line %d: %s\n", g_currentTest.c_str(), line, message.c_str()));
}

void Check(bool condition, int line, const wchar_t* expression) {
    ++g_checks;
    if (!condition) {
        ReportFailure(line, expression);
    }
}

void CheckEqStr(int line, const wchar_t* expression, const std::wstring& actual, const std::wstring& expected) {
    ++g_checks;
    if (actual != expected) {
        ReportFailure(line, Format(L"%s\n    actual:   [%s]\n    expected: [%s]", expression, actual.c_str(),
                                   expected.c_str()));
    }
}

template <typename A, typename B>
void CheckEqInt(int line, const wchar_t* expression, A actual, B expected) {
    ++g_checks;
    const long long actualValue = static_cast<long long>(actual);
    const long long expectedValue = static_cast<long long>(expected);
    if (actualValue != expectedValue) {
        ReportFailure(line, Format(L"%s\n    actual:   %lld\n    expected: %lld", expression, actualValue, expectedValue));
    }
}

#define CHECK(cond) Check((cond), __LINE__, L#cond)
#define CHECK_EQ_STR(actual, expected) CheckEqStr(__LINE__, L#actual, (actual), (expected))
#define CHECK_EQ_INT(actual, expected) CheckEqInt(__LINE__, L#actual, (actual), (expected))

// Automated UI tests hide the top-level property sheet to avoid desktop window spam. Check the
// control style instead of the effective desktop visibility; SW_SHOW/SW_HIDE still sets or clears
// WS_VISIBLE, so these assertions continue to verify the property page's section visibility logic.
bool HasVisibleStyle(HWND control) {
    return control != nullptr && (GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0;
}

// ---------------------------------------------------------------------------------------------
// Test data object that serves CF_HDROP like Explorer does for a file selection.
// ---------------------------------------------------------------------------------------------
class MockDataObject final : public IDataObject {
public:
    explicit MockDataObject(std::vector<std::wstring> paths) : paths_(std::move(paths)) {}
    ~MockDataObject() = default;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (ppvObject == nullptr) {
            return E_POINTER;
        }
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDataObject)) {
            *ppvObject = static_cast<IDataObject*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }

    ULONG STDMETHODCALLTYPE Release() override {
        const LONG remaining = InterlockedDecrement(&refCount_);
        if (remaining == 0) {
            delete this;
        }
        return static_cast<ULONG>(remaining);
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* format, STGMEDIUM* medium) override {
        if (format == nullptr || medium == nullptr) {
            return E_INVALIDARG;
        }
        if (format->cfFormat != CF_HDROP || (format->tymed & TYMED_HGLOBAL) == 0) {
            return DV_E_FORMATETC;
        }

        size_t bytes = sizeof(DROPFILES);
        for (const std::wstring& path : paths_) {
            bytes += (path.size() + 1) * sizeof(wchar_t);
        }
        bytes += sizeof(wchar_t);  // terminating empty string

        HGLOBAL memory = GlobalAlloc(GHND, bytes);
        if (memory == nullptr) {
            return E_OUTOFMEMORY;
        }
        auto* drop = static_cast<DROPFILES*>(GlobalLock(memory));
        if (drop == nullptr) {
            GlobalFree(memory);
            return E_OUTOFMEMORY;
        }
        drop->pFiles = sizeof(DROPFILES);
        drop->fWide = TRUE;
        wchar_t* cursor = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(drop) + sizeof(DROPFILES));
        for (const std::wstring& path : paths_) {
            memcpy(cursor, path.c_str(), (path.size() + 1) * sizeof(wchar_t));
            cursor += path.size() + 1;
        }
        *cursor = L'\0';
        GlobalUnlock(memory);

        medium->tymed = TYMED_HGLOBAL;
        medium->hGlobal = memory;
        medium->pUnkForRelease = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* format) override {
        if (format != nullptr && format->cfFormat == CF_HDROP && (format->tymed & TYMED_HGLOBAL) != 0) {
            return S_OK;
        }
        return DV_E_FORMATETC;
    }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD, IEnumFORMATETC**) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    LONG refCount_ = 1;
    std::vector<std::wstring> paths_;
};

// ---------------------------------------------------------------------------------------------
// Shell DLL access helpers.
// ---------------------------------------------------------------------------------------------
using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
using DllCanUnloadNowFn = HRESULT(STDAPICALLTYPE*)();

struct ShellDll {
    HMODULE module = nullptr;
    DllGetClassObjectFn getClassObject = nullptr;
    DllCanUnloadNowFn canUnloadNow = nullptr;

    bool Load(const std::wstring& path) {
        module = LoadLibraryW(path.c_str());
        if (module == nullptr) {
            return false;
        }
        getClassObject = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(module, "DllGetClassObject"));
        canUnloadNow = reinterpret_cast<DllCanUnloadNowFn>(GetProcAddress(module, "DllCanUnloadNow"));
        return getClassObject != nullptr && canUnloadNow != nullptr;
    }
};

CLSID ShellClsid() {
    CLSID clsid{};
    CLSIDFromString(kShellClsid, &clsid);
    return clsid;
}

// Runs Initialize + AddPages on a fresh extension instance for the given selection.
// Returns the pages handed to the sheet; caller destroys them.
std::vector<HPROPSHEETPAGE> RunExtension(ShellDll& dll, const std::vector<std::wstring>& selection, HRESULT& initHr) {
    std::vector<HPROPSHEETPAGE> pages;
    ComPtr<IClassFactory> factory;
    const HRESULT hr = dll.getClassObject(ShellClsid(), IID_PPV_ARGS(&factory));
    if (FAILED(hr) || factory == nullptr) {
        initHr = hr;
        return pages;
    }
    ComPtr<IShellExtInit> init;
    if (FAILED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&init))) || init == nullptr) {
        initHr = E_FAIL;
        return pages;
    }

    auto* dataObject = new MockDataObject(selection);
    initHr = init->Initialize(nullptr, dataObject, nullptr);
    dataObject->Release();

    ComPtr<IShellPropSheetExt> sheetExt;
    if (SUCCEEDED(init.As(&sheetExt)) && sheetExt != nullptr) {
        auto callback = [](HPROPSHEETPAGE page, LPARAM lParam) -> BOOL {
            reinterpret_cast<std::vector<HPROPSHEETPAGE>*>(lParam)->push_back(page);
            return TRUE;
        };
        sheetExt->AddPages(callback, reinterpret_cast<LPARAM>(&pages));
    }
    return pages;
}

void DestroyPages(std::vector<HPROPSHEETPAGE>& pages) {
    for (HPROPSHEETPAGE page : pages) {
        DestroyPropertySheetPage(page);
    }
    pages.clear();
}

std::wstring MakeShortcut(const std::wstring& lnkPath, const std::wstring& target, const std::wstring& args) {
    ComPtr<IShellLinkW> link;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) {
        return L"";
    }
    link->SetPath(target.c_str());
    if (!args.empty()) {
        link->SetArguments(args.c_str());
    }
    link->SetWorkingDirectory(ParentDirectory(target).c_str());
    ComPtr<IPersistFile> file;
    if (FAILED(link.As(&file))) {
        return L"";
    }
    const HRESULT hr = file->Save(lnkPath.c_str(), TRUE);
    return SUCCEEDED(hr) ? lnkPath : L"";
}

// ---------------------------------------------------------------------------------------------
// Modeless property sheet host for UI checks.
// ---------------------------------------------------------------------------------------------
class ModelessSheet {
public:
    ModelessSheet() = default;
    ModelessSheet(const ModelessSheet&) = delete;
    ModelessSheet& operator=(const ModelessSheet&) = delete;

    bool Open(const std::wstring& exePath, Capabilities capabilities, bool respectInstallOptions = false) {
        // Synthetic UI tests normally provide explicit capabilities. Pass true to verify that the
        // installed thread-limit option is honored as well. The bypass helper exists only in Debug.
        if (respectInstallOptions) {
            FillDeviceAffinityPage(page_, GetModuleHandleW(nullptr), exePath, std::move(capabilities));
        } else {
            FillDeviceAffinityPageForTest(page_, GetModuleHandleW(nullptr), exePath, std::move(capabilities));
        }
        sheet_ = PROPSHEETHEADERW{};
        sheet_.dwSize = sizeof(sheet_);
        sheet_.dwFlags = PSH_MODELESS | PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_NOCONTEXTHELP;
        sheet_.hInstance = GetModuleHandleW(nullptr);
        sheet_.pszCaption = L"DeviceAffinity smoke test";
        sheet_.nPages = 1;
        sheet_.ppsp = &page_;
        const INT_PTR result = PropertySheetW(&sheet_);
        CompleteDeviceAffinityPageCreation(page_, result != 0 && result != -1);
        if (result == 0 || result == -1) {
            sheetWindow_ = nullptr;
            return false;
        }
        sheetWindow_ = reinterpret_cast<HWND>(result);
        if (!g_showUi) {
            ShowWindow(sheetWindow_, SW_HIDE);
            CHECK(IsWindowVisible(sheetWindow_) == FALSE);
        }
        return true;
    }

    bool Close() {
        if (sheetWindow_ == nullptr) {
            return true;
        }
        // A modeless property sheet is closed by destroying its window. Destroying the sheet
        // window also destroys the page dialog and releases the template page.
        DestroyWindow(sheetWindow_);
        for (int i = 0; i < 200 && IsWindow(sheetWindow_); ++i) {
            MSG message{};
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Sleep(5);
        }
        const bool closed = !IsWindow(sheetWindow_);
        sheetWindow_ = nullptr;
        return closed;
    }

    ~ModelessSheet() { Close(); }

    HWND SheetWindow() const { return sheetWindow_; }

    HWND PageDialog() const {
        if (sheetWindow_ == nullptr) {
            return nullptr;
        }
        return FindWindowExW(sheetWindow_, nullptr, L"#32770", nullptr);
    }

private:
    PROPSHEETPAGEW page_{};
    PROPSHEETHEADERW sheet_{};
    HWND sheetWindow_ = nullptr;
};

void PumpFor(int milliseconds) {
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(milliseconds);
    while (GetTickCount64() < end) {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Sleep(5);
    }
}

std::wstring WindowText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    const int copied = GetWindowTextW(control, text.data(), length + 1);
    text.resize(copied > 0 ? static_cast<size_t>(copied) : 0);
    return text;
}

HWND FindButtonWithText(HWND parent, const std::wstring& text) {
    for (HWND child = FindWindowExW(parent, nullptr, nullptr, nullptr); child != nullptr;
         child = FindWindowExW(parent, child, nullptr, nullptr)) {
        wchar_t className[64]{};
        if (GetClassNameW(child, className, static_cast<int>(std::size(className))) > 0 &&
            _wcsicmp(className, L"Button") == 0 && WindowText(child) == text) {
            return child;
        }
        if (const HWND nested = FindButtonWithText(child, text); nested != nullptr) {
            return nested;
        }
    }
    return nullptr;
}

int MeasureTextHeight(HWND control, const std::wstring& text) {
    RECT client{};
    GetClientRect(control, &client);
    const HDC dc = GetDC(control);
    if (dc == nullptr) {
        return 0;
    }
    const HFONT font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    HGDIOBJ oldFont = nullptr;
    if (font != nullptr) {
        oldFont = SelectObject(dc, font);
    }
    RECT measured{0, 0, client.right, 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &measured,
              DT_WORDBREAK | DT_CALCRECT | DT_NOCLIP);
    if (oldFont != nullptr) {
        SelectObject(dc, oldFont);
    }
    ReleaseDC(control, dc);
    return measured.bottom;
}

LRESULT SendApply(HWND pageDialog) {
    NMHDR header{};
    header.hwndFrom = pageDialog;
    header.idFrom = 0;
    header.code = PSN_APPLY;
    SendMessageW(pageDialog, WM_NOTIFY, 0, reinterpret_cast<LPARAM>(&header));
    return GetWindowLongPtrW(pageDialog, DWL_MSGRESULT);
}

void NotifyGpuEdit(HWND pageDialog, HWND combo) {
    SendMessageW(pageDialog, WM_COMMAND, MAKEWPARAM(IDC_GPU_COMBO, CBN_SELCHANGE),
                 reinterpret_cast<LPARAM>(combo));
}

bool SetDwordForTest(const std::wstring& subKey, const wchar_t* valueName, DWORD value) {
    HKEY key = nullptr;
    const LONG opened = RegCreateKeyExW(HKEY_CURRENT_USER, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                                        KEY_SET_VALUE, nullptr, &key, nullptr);
    if (opened != ERROR_SUCCESS) {
        return false;
    }
    const LONG written = RegSetValueExW(key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value),
                                        sizeof(value));
    RegCloseKey(key);
    return written == ERROR_SUCCESS;
}

// ---------------------------------------------------------------------------------------------
// Synthetic CPU topologies and helpers for the custom CPU view tests.
// ---------------------------------------------------------------------------------------------
// Each processor is one physical package (CpuCore::processorIndex, shown as CPU<N>) with the
// given number of performance cores (with SMT), efficiency cores (single-threaded), and threads.
CpuTopology MakeSyntheticTopology(int performanceCores, int performanceThreads, int efficiencyCores, int processors = 1) {
    CpuTopology topology;
    uint32_t nextBit = 0;
    for (int p = 0; p < processors; ++p) {
        auto appendCores = [&](int count, uint8_t efficiencyClass, int threads) {
            for (int i = 0; i < count; ++i) {
                CpuCore core;
                core.index = static_cast<uint32_t>(topology.cores.size());
                core.processorIndex = static_cast<uint32_t>(p);
                core.efficiencyClass = efficiencyClass;
                for (int t = 0; t < threads; ++t) {
                    LogicalCpu cpu;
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
        appendCores(performanceCores, 0, performanceThreads);
        if (efficiencyCores > 0) {
            appendCores(efficiencyCores, 1, 1);
        }
    }
    const uint64_t mask = nextBit >= 64 ? ~0ull : ((1ull << nextBit) - 1ull);
    if (mask != 0) {
        topology.groups.push_back(GroupMask{0, mask});
    }
    return topology;
}

class TestHostWindow {
public:
    TestHostWindow() = default;
    ~TestHostWindow() {
        if (view_ != nullptr) {
            DestroyWindow(view_);
        }
        if (host_ != nullptr) {
            DestroyWindow(host_);
        }
        if (font_ != nullptr) {
            DeleteObject(font_);
        }
    }

    bool Create(const CpuTopology& topology, AffinitySelection initialSelection, int viewWidth, int viewHeight) {
        static bool classRegistered = false;
        const wchar_t* className = L"DeviceAffinityCpuViewTestHost";
        HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!classRegistered) {
            WNDCLASSW windowClass{};
            windowClass.lpfnWndProc = DefWindowProcW;
            windowClass.hInstance = instance;
            windowClass.lpszClassName = className;
            RegisterClassW(&windowClass);
            classRegistered = true;
        }
        host_ = CreateWindowExW(0, className, L"", WS_POPUP, 0, 0, viewWidth + 20, viewHeight + 20, nullptr, nullptr,
                                instance, nullptr);
        if (host_ == nullptr) {
            return false;
        }
        font_ = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
        const RECT rect{0, 0, viewWidth, viewHeight};
        view_ = CreateCpuView(host_, instance, IDC_CPU_VIEW, font_, rect, topology, std::move(initialSelection));
        if (view_ == nullptr) {
            return false;
        }
        ShowWindow(host_, g_showUi ? SW_SHOWNORMAL : SW_HIDE);
        CHECK(IsWindowVisible(host_) == (g_showUi ? TRUE : FALSE));
        return true;
    }

    HWND View() const { return view_; }
    HWND Host() const { return host_; }

private:
    HWND host_ = nullptr;
    HWND view_ = nullptr;
    HFONT font_ = nullptr;
};

bool ClickViewItem(HWND view, CpuViewItemKind kind, uint32_t coreIndex, uint8_t threadIndex) {
    RECT rect{};
    if (!GetCpuViewItemRect(view, kind, coreIndex, threadIndex, &rect)) {
        return false;
    }
    // Core tiles contain their thread rows, so click the empty top-left padding of the tile to
    // hit the CoreInfo hover target rather than a thread check box.
    const LPARAM point = kind == CpuViewItemKind::CoreInfo
                             ? MAKELPARAM(rect.left + 1, rect.top + 1)
                             : MAKELPARAM((rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2);
    SendMessageW(view, WM_LBUTTONDOWN, MK_LBUTTON, point);
    SendMessageW(view, WM_LBUTTONUP, 0, point);
    return true;
}

uint64_t Group0Mask(const AffinitySelection& selection) {
    uint64_t mask = 0;
    for (const GroupMask& part : selection) {
        if (part.group == 0) {
            mask |= part.mask;
        }
    }
    return mask;
}

uint64_t ViewMask(HWND view) {
    return Group0Mask(GetCpuViewSelection(view));
}

int BitCount(uint64_t value) {
    int count = 0;
    while (value != 0) {
        value &= value - 1;
        ++count;
    }
    return count;
}

// ---------------------------------------------------------------------------------------------
// Tests
// ---------------------------------------------------------------------------------------------
void ShellDll_ComEntryPoints() {
    const std::wstring dllPath = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"DeviceAffinityShell.dll");
    ShellDll dll;
    CHECK(dll.Load(dllPath));

    CHECK_EQ_INT(dll.canUnloadNow(), static_cast<HRESULT>(S_OK));

    ComPtr<IClassFactory> factory;
    CHECK_EQ_INT(dll.getClassObject(ShellClsid(), IID_PPV_ARGS(&factory)), static_cast<HRESULT>(S_OK));
    CHECK(factory != nullptr);
    // Regression: a live class factory must keep the in-proc server loaded.
    CHECK_EQ_INT(dll.canUnloadNow(), static_cast<HRESULT>(S_FALSE));

    ComPtr<IShellExtInit> init;
    CHECK_EQ_INT(factory->CreateInstance(nullptr, IID_PPV_ARGS(&init)), static_cast<HRESULT>(S_OK));
    // A live extension object keeps the DLL loaded.
    CHECK_EQ_INT(dll.canUnloadNow(), static_cast<HRESULT>(S_FALSE));
    ComPtr<IShellPropSheetExt> sheetExt;
    CHECK_EQ_INT(init.As(&sheetExt), static_cast<HRESULT>(S_OK));

    ComPtr<IDataObject> unsupported;
    CHECK_EQ_INT(factory->CreateInstance(nullptr, IID_PPV_ARGS(&unsupported)), static_cast<HRESULT>(E_NOINTERFACE));
    init.Reset();
    sheetExt.Reset();
    // The factory is still alive, so the server must still not be unloaded.
    CHECK_EQ_INT(dll.canUnloadNow(), static_cast<HRESULT>(S_FALSE));
    CHECK_EQ_INT(factory->CreateInstance(reinterpret_cast<IUnknown*>(1), IID_PPV_ARGS(&init)),
                 static_cast<HRESULT>(CLASS_E_NOAGGREGATION));

    // Unknown CLSID must be rejected.
    ComPtr<IClassFactory> other;
    CLSID randomClsid{};
    CHECK(SUCCEEDED(CLSIDFromString(L"{00000000-0000-0000-0000-000000000001}", &randomClsid)));
    CHECK_EQ_INT(dll.getClassObject(randomClsid, IID_PPV_ARGS(&other)), static_cast<HRESULT>(CLASS_E_CLASSNOTAVAILABLE));

    factory.Reset();
    CHECK_EQ_INT(dll.canUnloadNow(), static_cast<HRESULT>(S_OK));
}

void ShellExt_SelectionFiltering() {
    const std::wstring dllPath = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"DeviceAffinityShell.dll");
    ShellDll dll;
    CHECK(dll.Load(dllPath));

    const std::wstring exePath = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(FileExists(exePath));

    Capabilities expectedCapabilities = DetectCapabilities();
    ApplyInstallOptions(expectedCapabilities);
    const size_t expectedPages = expectedCapabilities.features.Any() ? 1 : 0;

    // A single .exe gets the page.
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {exePath}, initHr);
        CHECK_EQ_INT(initHr, static_cast<HRESULT>(S_OK));
        CHECK_EQ_INT(pages.size(), expectedPages);
        DestroyPages(pages);
    }

    // A single .lnk pointing to an .exe gets the page.
    const std::wstring lnkPath = JoinPath(g_tempDir, L"probe-link.lnk");
    CHECK(FileExists(MakeShortcut(lnkPath, exePath, L"--out report.txt")) || FileExists(lnkPath));
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {lnkPath}, initHr);
        CHECK_EQ_INT(initHr, static_cast<HRESULT>(S_OK));
        CHECK_EQ_INT(pages.size(), expectedPages);
        DestroyPages(pages);
    }

    // A .lnk pointing to a non-executable document does not.
    const std::wstring txtPath = JoinPath(g_tempDir, L"document.txt");
    {
        HANDLE file = CreateFileW(txtPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        CHECK(file != INVALID_HANDLE_VALUE);
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
        }
        const std::wstring docLink = JoinPath(g_tempDir, L"doc-link.lnk");
        MakeShortcut(docLink, txtPath, L"");
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {docLink}, initHr);
        CHECK_EQ_INT(initHr, static_cast<HRESULT>(S_OK));
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }

    // Plain .txt, nonexistent .exe, a directory and empty selection are ignored.
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {txtPath}, initHr);
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {JoinPath(g_tempDir, L"missing.exe")}, initHr);
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {g_tempDir}, initHr);
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {}, initHr);
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }

    // Several selected files: the property page is not a multi-selection one.
    {
        HRESULT initHr = E_FAIL;
        std::vector<HPROPSHEETPAGE> pages = RunExtension(dll, {exePath, txtPath}, initHr);
        CHECK_EQ_INT(pages.size(), 0u);
        DestroyPages(pages);
    }

    // Initialize with a NULL data object fails gracefully.
    {
        ComPtr<IClassFactory> factory;
        CHECK(SUCCEEDED(dll.getClassObject(ShellClsid(), IID_PPV_ARGS(&factory))));
        ComPtr<IShellExtInit> init;
        CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&init))));
        CHECK_EQ_INT(init->Initialize(nullptr, nullptr, nullptr), static_cast<HRESULT>(E_INVALIDARG));
    }
}

void PropertyPage_FooterText() {
    // All sections, agent running vs not.
    const std::wstring withAgent = BuildFooterText(true, true, true, true);
    const std::wstring withoutAgent = BuildFooterText(true, true, true, false);
    CHECK(withAgent.find(L"Агент запущен") != std::wstring::npos);
    CHECK(withoutAgent.find(L"Фоновый агент не запущен") != std::wstring::npos);
    CHECK(withoutAgent.find(L"контекстное меню") != std::wstring::npos);
    CHECK(withoutAgent.find(L"DirectX") != std::wstring::npos);

    // CPU-only: no mention of thread limit.
    const std::wstring cpuOnly = BuildFooterText(true, false, false, true);
    CHECK(cpuOnly.find(L"привязка CPU") != std::wstring::npos);
    CHECK(cpuOnly.find(L"Лимит потоков") == std::wstring::npos);
    CHECK(cpuOnly.find(L"GPU") == std::wstring::npos);

    // Without an agent or an enabled context-menu verb, name the launcher directly.
    const std::wstring cpuOnlyWithoutAgent = BuildFooterText(true, false, false, false);
    CHECK(cpuOnlyWithoutAgent.find(L"DeviceAffinityLauncher.exe") != std::wstring::npos);
    CHECK(cpuOnlyWithoutAgent.find(L"контекстное меню") == std::wstring::npos);

    // Thread limit without CPU/agent.
    const std::wstring threadsOnly = BuildFooterText(false, true, false, false);
    CHECK(threadsOnly.find(L"Лимит потоков") != std::wstring::npos);
    CHECK(threadsOnly.find(L"GPU") == std::wstring::npos);

    // GPU-only.
    const std::wstring gpuOnly = BuildFooterText(false, false, true, false);
    CHECK(gpuOnly.find(L"GPU") != std::wstring::npos);
    CHECK(gpuOnly.find(L"Агент") == std::wstring::npos);
    CHECK(gpuOnly.find(L"Лимит потоков") == std::wstring::npos);
}

void PropertyPage_ModelessSheet() {
    // Use a throwaway copy of the probe as the target so registry values touched by the test
    // never belong to a real application. The path stays under our temp directory.
    const std::wstring targetExe = JoinPath(g_tempDir, L"PageTarget.exe");
    const std::wstring sourceExe = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(CopyFileW(sourceExe.c_str(), targetExe.c_str(), FALSE) != FALSE);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());

    const Capabilities caps = DetectCapabilities();
    CHECK(caps.features.Any());

    ModelessSheet sheet;
    CHECK(sheet.Open(targetExe, caps));
    CHECK(sheet.SheetWindow() != nullptr);
    PumpFor(100);

    HWND pageDialog = sheet.PageDialog();
    CHECK(pageDialog != nullptr);
    if (pageDialog == nullptr) {
        return;
    }

    // The tab must carry the page title from pszTitle (PSP_USETITLE), not a blank label taken
    // from the captionless dialog template.
    HWND tab = FindWindowExW(sheet.SheetWindow(), nullptr, WC_TABCONTROLW, nullptr);
    CHECK(tab != nullptr);
    if (tab != nullptr) {
        wchar_t tabText[128]{};
        TCITEMW tabItem{};
        tabItem.mask = TCIF_TEXT;
        tabItem.pszText = tabText;
        tabItem.cchTextMax = static_cast<int>(std::size(tabText));
        SendMessageW(tab, TCM_GETITEMW, 0, reinterpret_cast<LPARAM>(&tabItem));
        CHECK_EQ_STR(tabText, DeviceAffinityPageTitle());
    }

    // ---- CPU section ----
    const int logicalCount = static_cast<int>(caps.cpu.LogicalCpuCount());
    if (caps.features.cpuAffinity) {
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_CPU_GROUP)) != FALSE);
        HWND view = GetDlgItem(pageDialog, IDC_CPU_VIEW);
        CHECK(view != nullptr);
        if (view != nullptr) {
            CHECK(HasVisibleStyle(view) != FALSE);
            wchar_t className[96]{};
            GetClassNameW(view, className, static_cast<int>(std::size(className)));
            CHECK(wcsncmp(className, L"DeviceAffinityCpuView_", 22) == 0);
            CHECK_EQ_INT(GetCpuViewTotalThreadCount(view), logicalCount);

            // The view stays inside its group box.
            RECT viewRect{};
            RECT groupRect{};
            GetWindowRect(view, &viewRect);
            GetWindowRect(GetDlgItem(pageDialog, IDC_CPU_GROUP), &groupRect);
            CHECK(viewRect.left > groupRect.left && viewRect.right < groupRect.right);
            CHECK(viewRect.top > groupRect.top && viewRect.bottom < groupRect.bottom);

            // Default settings: every logical processor is selected.
            CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), logicalCount);
            CHECK_EQ_STR(SerializeSelection(GetCpuViewSelection(view)), SerializeSelection(caps.cpu.groups));

            // Classify cores the same way the view does: minimum EfficiencyClass = performance.
            uint8_t minimumClass = 255;
            for (const CpuCore& core : caps.cpu.cores) {
                minimumClass = (std::min)(minimumClass, core.efficiencyClass);
            }
            uint64_t performanceMask = 0;
            uint64_t efficiencyMask = 0;
            uint64_t oddMask = 0;
            uint64_t evenMask = 0;
            uint64_t processor0Mask = 0;
            bool singleProcessor = true;
            bool allPerformanceMultithreaded = true;
            const CpuCore* firstPerformanceCore = nullptr;
            for (const CpuCore& core : caps.cpu.cores) {
                uint64_t coreMask = 0;
                for (const LogicalCpu& cpu : core.threads) {
                    coreMask |= (1ull << cpu.indexInGroup);
                }
                if (core.processorIndex != 0) {
                    singleProcessor = false;
                } else {
                    processor0Mask |= coreMask;
                }
                const bool performance = core.efficiencyClass == minimumClass;
                if (performance) {
                    performanceMask |= coreMask;
                    if (firstPerformanceCore == nullptr) {
                        firstPerformanceCore = &core;
                    }
                    if (core.threads.size() <= 1) {
                        allPerformanceMultithreaded = false;
                    }
                    for (size_t t = 0; t < core.threads.size(); ++t) {
                        if (t % 2 == 0) {
                            oddMask |= (1ull << core.threads[t].indexInGroup);
                        } else {
                            evenMask |= (1ull << core.threads[t].indexInGroup);
                        }
                    }
                } else {
                    efficiencyMask |= coreMask;
                }
            }
            const uint64_t allMask = performanceMask | efficiencyMask;
            const bool cycle = allPerformanceMultithreaded && firstPerformanceCore != nullptr;
            CHECK_EQ_INT(ViewMask(view), allMask);

            // The processor header (CPU<N> with its own check box) sits above the P/E groups; the
            // group toggle sits to the left of the tiles; each thread check box lies inside its
            // tile.
            if (firstPerformanceCore != nullptr) {
                RECT pTile{};
                RECT pThread{};
                RECT pGroupToggle{};
                RECT pProcessorToggle{};
                CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, firstPerformanceCore->index, 0, &pTile));
                CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, firstPerformanceCore->index, 0, &pThread));
                CHECK(GetCpuViewItemRect(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, &pGroupToggle));
                CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 0, 0, &pProcessorToggle));
                CHECK(pThread.left >= pTile.left && pThread.right <= pTile.right);
                CHECK(pThread.top >= pTile.top && pThread.bottom <= pTile.bottom);
                CHECK(pGroupToggle.right < pTile.left);
                // The processor check box and CPU0 label sit directly to the left of the groups.
                CHECK(pProcessorToggle.right < pGroupToggle.left);
                CHECK(pProcessorToggle.top < pTile.bottom && pProcessorToggle.bottom > pTile.top);

                // Tooltips carry the processor/core/thread identifiers CPU<N>, P<N>/E<N>, T<M>.
                std::wstring tooltip;
                CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 0, 0, tooltip));
                CHECK(tooltip.find(L"Процессор CPU0") != std::wstring::npos);
                CHECK(tooltip.find(L"включить или выключить все потоки процессора") != std::wstring::npos);
                CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, firstPerformanceCore->index, 0, tooltip));
                CHECK(tooltip.find(L"Ядро P1") != std::wstring::npos);
                CHECK(tooltip.find(L"производительное") != std::wstring::npos);
                CHECK(tooltip.find(L", CPU0") != std::wstring::npos);
                CHECK(tooltip.find(L"Процессор:") != std::wstring::npos);
                CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ThreadToggle, firstPerformanceCore->index, 0, tooltip));
                CHECK(tooltip.find(L"CPU0 · P1 · T1") != std::wstring::npos);
                CHECK(tooltip.find(L"Логический процессор: " +
                                   std::to_wstring(firstPerformanceCore->threads.front().globalIndex)) !=
                      std::wstring::npos);
                CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, tooltip));
                CHECK(tooltip.find(L"Производительные ядра (P)") != std::wstring::npos);
                CHECK(tooltip.find(L"· CPU0") != std::wstring::npos);
                if (cycle) {
                    CHECK(tooltip.find(L"нечётные в паре") != std::wstring::npos);
                    CHECK(tooltip.find(L"чётные в паре") != std::wstring::npos);
                } else {
                    CHECK(tooltip.find(L"включить или выключить все потоки") != std::wstring::npos);
                }
            }

            // The processor toggle switches every thread of CPU0: all on -> all off -> all on.
            CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), allMask & ~processor0Mask);
            CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view),
                         BitCount(allMask & ~processor0Mask));
            CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), allMask);
            if (singleProcessor) {
                CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), logicalCount);
            }

            // The performance group toggle: with SMT it cycles all -> odd in pair -> even in pair
            // -> all off; without SMT (or for efficiency cores) it simply toggles all threads.
            if (cycle) {
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), oddMask | efficiencyMask);
                CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), BitCount(oddMask | efficiencyMask));
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), evenMask | efficiencyMask);
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), efficiencyMask);
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), allMask);
            } else {
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), efficiencyMask);
                CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), allMask);
            }
            if (efficiencyMask != 0) {
                CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), performanceMask);
                CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
                CHECK_EQ_INT(ViewMask(view), allMask);
            }

            // Individual thread check boxes are the only per-core selection controls; clicking the
            // core header (its label/tooltip area) must not change the selection.
            if (firstPerformanceCore != nullptr) {
                const uint32_t coreIndex = firstPerformanceCore->index;
                CHECK(ClickViewItem(view, CpuViewItemKind::CoreInfo, coreIndex, 0));
                CHECK_EQ_INT(ViewMask(view), allMask);
                for (size_t t = 0; t < firstPerformanceCore->threads.size(); ++t) {
                    const uint64_t bit = 1ull << firstPerformanceCore->threads[t].indexInGroup;
                    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, coreIndex, static_cast<uint8_t>(t)));
                    CHECK_EQ_INT(ViewMask(view), allMask & ~bit);
                    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, coreIndex, static_cast<uint8_t>(t)));
                    CHECK_EQ_INT(ViewMask(view), allMask);
                }
            }
        }
    } else {
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_CPU_GROUP)) == FALSE);
    }

    // ---- Thread limit section ----
    if (caps.features.threadLimit) {
        HWND edit = GetDlgItem(pageDialog, IDC_THREADS_EDIT);
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_THREADS_GROUP)) != FALSE);
        CHECK_EQ_STR(WindowText(edit), L"");  // no saved limit yet
        // Invalid values are rejected by PSN_APPLY ... (not exercised here because it shows a
        // message box). Valid value round-trips through the registry.
        SetWindowTextW(edit, L"42");
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        AppSettings loaded;
        CHECK(SettingsStore().Load(targetExe, caps.cpu, loaded));
        CHECK_EQ_INT(loaded.maxThreads, 42u);
        CHECK(loaded.affinity.empty());

        // 4096 is the inclusive upper bound; 4097 is not stored by the page (validation would
        // show a message box, so only the accepted boundary is applied here).
        SetWindowTextW(edit, L"4096");
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(SettingsStore().Load(targetExe, caps.cpu, loaded));
        CHECK_EQ_INT(loaded.maxThreads, 4096u);

        // "0" also means "no limit": accepted without an error box, the stored value disappears.
        SetWindowTextW(edit, L"0");
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(SettingsStore().Load(targetExe, caps.cpu, loaded));
        CHECK_EQ_INT(loaded.maxThreads, 0u);
        std::wstring rawSettings;
        CHECK(!reg::GetString(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str(), rawSettings));

        // Clearing the edit removes the limit and (with no affinity) the whole value.
        SetWindowTextW(edit, L"42");
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(SettingsStore().Load(targetExe, caps.cpu, loaded));
        CHECK_EQ_INT(loaded.maxThreads, 42u);
        SetWindowTextW(edit, L"");
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(!reg::GetString(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str(), rawSettings));
    } else {
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_THREADS_GROUP)) == FALSE);
    }

    // ---- GPU section ----
    if (caps.features.gpuPreference) {
        HWND combo = GetDlgItem(pageDialog, IDC_GPU_COMBO);
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_GPU_GROUP)) != FALSE);
        CHECK_EQ_INT(SendMessageW(combo, CB_GETCURSEL, 0, 0), 0);

        size_t uniqueAdapters = 0;
        const GpuAdapter* firstUniqueAdapter = nullptr;
        if (caps.features.specificGpu) {
            std::vector<std::wstring> seen;
            for (const GpuAdapter& gpu : caps.gpus) {
                const bool duplicate = std::any_of(seen.begin(), seen.end(), [&](const std::wstring& id) {
                    return EqualsNoCase(id, gpu.specificId);
                });
                if (!duplicate) {
                    seen.push_back(gpu.specificId);
                    if (firstUniqueAdapter == nullptr) {
                        firstUniqueAdapter = &gpu;
                    }
                }
            }
            uniqueAdapters = seen.size();
        }
        const LRESULT expectedItems = 3 + static_cast<LRESULT>(uniqueAdapters);
        CHECK_EQ_INT(SendMessageW(combo, CB_GETCOUNT, 0, 0), expectedItems);

        auto itemText = [&](int index) {
            wchar_t text[256]{};
            SendMessageW(combo, CB_GETLBTEXT, static_cast<WPARAM>(index), reinterpret_cast<LPARAM>(text));
            return std::wstring(text);
        };
        CHECK_EQ_STR(itemText(0), L"По умолчанию (решение Windows)");
        CHECK_EQ_STR(itemText(1), L"Энергосбережение");
        CHECK_EQ_STR(itemText(2), L"Высокая производительность");
        if (uniqueAdapters > 0) {
            // Only the adapter name (with memory size) is shown, without a "Конкретное GPU:" prefix.
            CHECK(firstUniqueAdapter != nullptr);
            if (firstUniqueAdapter != nullptr) {
                CHECK_EQ_STR(itemText(3), FormatGpuDisplayName(*firstUniqueAdapter));
            }
            CHECK(itemText(3).find(L"Конкретное GPU") == std::wstring::npos);
        }

        // High performance -> GpuPreference=2. Changing the selection programmatically is not
        // enough: applying must wait for the combo box's actual edit notification.
        SendMessageW(combo, CB_SETCURSEL, 2, 0);
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(ReadGpuPreference(targetExe) == GpuChoice{});
        NotifyGpuEdit(pageDialog, combo);
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(ReadGpuPreference(targetExe) == (GpuChoice{GpuChoiceKind::HighPerformance, L""}));
        std::wstring raw;
        CHECK(reg::GetString(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str(), raw));
        CHECK(raw.find(L"GpuPreference=2;") != std::wstring::npos);

        // Specific adapter -> SpecificAdapter=...;GpuPreference=1073741824;.
        if (uniqueAdapters > 0) {
            SendMessageW(combo, CB_SETCURSEL, 3, 0);
            NotifyGpuEdit(pageDialog, combo);
            CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
            const GpuChoice stored = ReadGpuPreference(targetExe);
            CHECK(stored.kind == GpuChoiceKind::Specific);
            CHECK(EqualsNoCase(stored.adapterId, caps.gpus.front().specificId));
        }

        // Back to default -> our tokens are removed and, since no other tokens exist for this
        // throwaway path, the whole value disappears.
        SendMessageW(combo, CB_SETCURSEL, 0, 0);
        NotifyGpuEdit(pageDialog, combo);
        CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
        CHECK(ReadGpuPreference(targetExe) == GpuChoice{});
        CHECK(!reg::GetString(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str(), raw));
    } else {
        CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_GPU_GROUP)) == FALSE);
    }

    // ---- Footer ----
    const std::wstring footer = WindowText(GetDlgItem(pageDialog, IDC_FOOTER));
    const std::wstring expectedFooter =
        BuildFooterText(caps.features.cpuAffinity, caps.features.threadLimit, caps.features.gpuPreference, IsAgentRunning());
    CHECK_EQ_STR(footer, expectedFooter);
    CHECK(!footer.empty());

    // Changing the thread limit marks the page dirty (PSM_CHANGED reaches the sheet); the sheet
    // itself stays alive until closed.
    CHECK(sheet.Close());
    CHECK(!IsWindow(sheet.SheetWindow()));

    // Cleanup test registry values.
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());
}

void PropertyPage_HiddenSectionsShift() {
    // Synthesize a GPU-only capability set: CPU and thread sections must be hidden and the GPU
    // section must move to the top, with the footer directly below it.
    Capabilities caps = DetectCapabilities();
    caps.features.cpuAffinity = false;
    caps.features.threadLimit = false;
    caps.features.gpuPreference = true;
    caps.features.specificGpu = false;

    ModelessSheet sheet;
    CHECK(sheet.Open(GetModuleFilePath(nullptr), caps));
    PumpFor(100);
    HWND pageDialog = sheet.PageDialog();
    CHECK(pageDialog != nullptr);
    if (pageDialog == nullptr) {
        return;
    }

    CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_CPU_GROUP)) == FALSE);
    CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_CPU_VIEW)) == FALSE);
    CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_THREADS_GROUP)) == FALSE);
    CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_GPU_GROUP)) != FALSE);

    RECT cpuRect{};
    RECT gpuRect{};
    RECT footerRect{};
    GetWindowRect(GetDlgItem(pageDialog, IDC_CPU_GROUP), &cpuRect);
    GetWindowRect(GetDlgItem(pageDialog, IDC_GPU_GROUP), &gpuRect);
    GetWindowRect(GetDlgItem(pageDialog, IDC_FOOTER), &footerRect);

    // Hidden CPU group keeps its template coordinates; the GPU group moved up to where CPU was
    // (within a pixel of DLU rounding) and the footer sits just below the GPU group.
    CHECK(gpuRect.top >= cpuRect.top - 2 && gpuRect.top <= cpuRect.top + 2);
    CHECK(footerRect.top > gpuRect.bottom);
    CHECK(footerRect.top - gpuRect.bottom < 40);

    HWND combo = GetDlgItem(pageDialog, IDC_GPU_COMBO);
    CHECK_EQ_INT(SendMessageW(combo, CB_GETCOUNT, 0, 0), 3);

    const std::wstring footer = WindowText(GetDlgItem(pageDialog, IDC_FOOTER));
    CHECK(footer.find(L"GPU") != std::wstring::npos);
    CHECK(footer.find(L"CPU") == std::wstring::npos);
    CHECK(footer.find(L"Лимит потоков") == std::wstring::npos);

    CHECK(sheet.Close());
}

void PropertyPage_InstallThreadLimitOption() {
    const std::wstring targetExe = JoinPath(g_tempDir, L"InstallOptionTarget.exe");
    const std::wstring sourceExe = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(CopyFileW(sourceExe.c_str(), targetExe.c_str(), FALSE) != FALSE);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());

    const bool keyExisted = reg::KeyExists(HKEY_CURRENT_USER, kInstallOptionsSubKey);
    const auto original = reg::GetDword(HKEY_CURRENT_USER, kInstallOptionsSubKey, kThreadLimitOptionValue);
    reg::DeleteValue(HKEY_CURRENT_USER, kInstallOptionsSubKey, kThreadLimitOptionValue);

    Capabilities caps = DetectCapabilities();
    caps.cpu = MakeSyntheticTopology(2, 2, 1);
    caps.features.cpuAffinity = true;
    caps.features.threadLimit = true;
    caps.features.gpuPreference = false;
    caps.features.specificGpu = false;

    // A missing value means disabled by default, even when the hardware supports thread limits.
    {
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps, true));
        PumpFor(100);
        const HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        if (pageDialog != nullptr) {
            CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_THREADS_GROUP)) == FALSE);
            CHECK(WindowText(GetDlgItem(pageDialog, IDC_FOOTER)).find(L"лимит потоков") == std::wstring::npos);
        }
        CHECK(sheet.Close());
    }

    // The installer option enables the section when it is present and nonzero.
    CHECK(SetDwordForTest(kInstallOptionsSubKey, kThreadLimitOptionValue, 1));
    {
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps, true));
        PumpFor(100);
        const HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        if (pageDialog != nullptr) {
            CHECK(HasVisibleStyle(GetDlgItem(pageDialog, IDC_THREADS_GROUP)) != FALSE);
            CHECK_EQ_STR(WindowText(GetDlgItem(pageDialog, IDC_FOOTER)),
                         BuildFooterText(true, true, false, IsAgentRunning()));
        }
        CHECK(sheet.Close());
    }

    // If thread limit was the only available feature, disabling it makes the page unnecessary.
    Capabilities threadOnly = caps;
    threadOnly.features.cpuAffinity = false;
    threadOnly.features.gpuPreference = false;
    CHECK(SetDwordForTest(kInstallOptionsSubKey, kThreadLimitOptionValue, 0));
    ApplyInstallOptions(threadOnly);
    CHECK(!threadOnly.features.Any());

    if (original.has_value()) {
        CHECK(SetDwordForTest(kInstallOptionsSubKey, kThreadLimitOptionValue, *original));
    } else {
        CHECK(reg::DeleteValue(HKEY_CURRENT_USER, kInstallOptionsSubKey, kThreadLimitOptionValue));
    }
    if (!keyExisted) {
        reg::DeleteTree(HKEY_CURRENT_USER, kInstallOptionsSubKey);
    }
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());
    DeleteFileW(targetExe.c_str());
}

void CpuView_ChooseColumns() {
    CHECK_EQ_INT(CpuViewChooseColumns(0, 7), 0);
    CHECK_EQ_INT(CpuViewChooseColumns(10, 0), 0);
    CHECK_EQ_INT(CpuViewChooseColumns(1, 7), 1);
    CHECK_EQ_INT(CpuViewChooseColumns(6, 7), 6);
    CHECK_EQ_INT(CpuViewChooseColumns(7, 7), 7);
    // Symmetry: 10 cores with room for up to 9 columns become two rows of 5.
    CHECK_EQ_INT(CpuViewChooseColumns(10, 7), 5);
    CHECK_EQ_INT(CpuViewChooseColumns(10, 8), 5);
    CHECK_EQ_INT(CpuViewChooseColumns(10, 9), 5);
    CHECK_EQ_INT(CpuViewChooseColumns(10, 10), 10);
    CHECK_EQ_INT(CpuViewChooseColumns(8, 7), 4);
    CHECK_EQ_INT(CpuViewChooseColumns(16, 7), 6);
    CHECK_EQ_INT(CpuViewChooseColumns(28, 6), 6);
}

void CpuView_SymmetricLayout() {
    // 10 multithreaded cores of one physical CPU (CPU0) in a view wide enough for 6-8 columns:
    // the layout must still choose two symmetric rows of five instead of, for example, 7 + 3.
    const CpuTopology topology = MakeSyntheticTopology(10, 2, 0);
    TestHostWindow host;
    CHECK(host.Create(topology, {}, 250, 420));
    HWND view = host.View();
    CHECK(view != nullptr);
    if (view == nullptr) {
        return;
    }

    std::vector<RECT> titles;
    for (uint32_t core = 0; core < 10; ++core) {
        RECT rect{};
        CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, core, 0, &rect));
        titles.push_back(rect);
    }
    int firstRowCount = 0;
    while (firstRowCount < static_cast<int>(titles.size()) && titles[firstRowCount].top == titles[0].top) {
        ++firstRowCount;
    }
    CHECK_EQ_INT(firstRowCount, 5);
    CHECK(titles.size() == 10);
    if (titles.size() == 10) {
        for (int i = 1; i < 5; ++i) {
            CHECK_EQ_INT(titles[i].top, titles[0].top);
            CHECK(titles[i].left > titles[i - 1].left);
        }
        CHECK(titles[5].top > titles[0].top);
        for (int i = 6; i < 10; ++i) {
            CHECK_EQ_INT(titles[i].top, titles[5].top);
            CHECK(titles[i].left > titles[i - 1].left);
        }
        // Both rows of five are aligned with each other (symmetric 5 x 2 grid).
        for (int i = 0; i < 5; ++i) {
            CHECK_EQ_INT(titles[i].left, titles[i + 5].left);
        }
        // The group check box is to the left of the frame and therefore of every tile.
        RECT groupToggle{};
        CHECK(GetCpuViewItemRect(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, &groupToggle));
        CHECK(groupToggle.right < titles[0].left);
        // The processor check box + CPU0 label sit directly to the left of the group check box
        // and are vertically centred on the processor's tile block (not above it).
        RECT processorToggle{};
        CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 0, 0, &processorToggle));
        CHECK(processorToggle.right < groupToggle.left);
        CHECK(processorToggle.top > titles[0].top);
        CHECK(processorToggle.bottom < titles[9].bottom);
        // Thread check boxes lie inside their tile.
        RECT firstThread{};
        CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, 0, 0, &firstThread));
        CHECK(firstThread.left >= titles[0].left && firstThread.right <= titles[0].right);
        CHECK(firstThread.top > titles[0].top && firstThread.bottom <= titles[0].bottom);
    }
}

void CpuView_LeftAlignedProcessor() {
    const CpuTopology topology = MakeSyntheticTopology(2, 2, 0);
    TestHostWindow narrowHost;
    TestHostWindow wideHost;
    CHECK(narrowHost.Create(topology, {}, 250, 420));
    CHECK(wideHost.Create(topology, {}, 500, 420));

    RECT narrowProcessor{};
    RECT wideProcessor{};
    CHECK(GetCpuViewItemRect(narrowHost.View(), CpuViewItemKind::ProcessorToggle, 0, 0, &narrowProcessor));
    CHECK(GetCpuViewItemRect(wideHost.View(), CpuViewItemKind::ProcessorToggle, 0, 0, &wideProcessor));
    // Centering would move this item when the client width changes; left alignment must not.
    CHECK_EQ_INT(narrowProcessor.left, wideProcessor.left);
}

void CpuView_SyntheticPPlusE() {
    // One physical processor CPU0: 4 performance cores with SMT (P1-P4, threads T1/T2) and
    // 6 single-threaded efficiency cores (E1-E6, thread T1). Logical processors 0-13 all belong
    // to CPU0.
    const CpuTopology topology = MakeSyntheticTopology(4, 2, 6);
    CHECK_EQ_INT(topology.LogicalCpuCount(), 14);
    TestHostWindow host;
    CHECK(host.Create(topology, {}, 420, 420));
    HWND view = host.View();
    CHECK(view != nullptr);
    if (view == nullptr) {
        return;
    }
    CHECK_EQ_INT(GetCpuViewTotalThreadCount(view), 14);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 14);
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);

    // The processor header is above both groups; the performance group is above the efficiency
    // group; each group has its check box on the left.
    RECT processorToggle{};
    RECT pTitle{};
    RECT eTitle{};
    RECT pToggle{};
    RECT eToggle{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 0, 0, &processorToggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 0, 0, &pTitle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 4, 0, &eTitle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, &pToggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0, &eToggle));
    // The processor column is to the left of both groups and vertically centred on the whole
    // P + E block (not above the P group).
    CHECK(processorToggle.right < pToggle.left);
    CHECK(processorToggle.right < eToggle.left);
    CHECK(processorToggle.top > pTitle.top);
    CHECK(processorToggle.bottom < eTitle.bottom);
    CHECK(pTitle.bottom < eTitle.top);
    CHECK(pToggle.right < pTitle.left);
    CHECK(eToggle.right < eTitle.left);

    // Tooltips: processor, group cycle hint, P/E core type, and the CPU/P/T identifiers.
    std::wstring text;
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 0, 0, text));
    CHECK(text.find(L"Процессор CPU0") != std::wstring::npos);
    CHECK(text.find(L"Включены все потоки (14 из 14)") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, text));
    CHECK(text.find(L"Производительные ядра (P) · CPU0") != std::wstring::npos);
    CHECK(text.find(L"все включены → только нечётные в паре → только чётные в паре → все выключены") !=
          std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0, text));
    CHECK(text.find(L"Энергоэффективные ядра (E) · CPU0") != std::wstring::npos);
    CHECK(text.find(L"включить или выключить все потоки") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 0, 0, text));
    CHECK(text.find(L"Ядро P1") != std::wstring::npos);
    CHECK(text.find(L"производительное") != std::wstring::npos);
    CHECK(text.find(L", CPU0") != std::wstring::npos);
    CHECK(text.find(L"Процессор:") != std::wstring::npos);
    CHECK(text.find(L"Потоки: T1, T2") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 4, 0, text));
    CHECK(text.find(L"Ядро E1") != std::wstring::npos);
    CHECK(text.find(L"энергоэффективное") != std::wstring::npos);
    CHECK(text.find(L", CPU0") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ThreadToggle, 0, 1, text));
    CHECK(text.find(L"CPU0 · P1 · T2") != std::wstring::npos);
    CHECK(text.find(L"Логический процессор: 1") != std::wstring::npos);
    CHECK(text.find(L"Ядро P1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ThreadToggle, 4, 0, text));
    CHECK(text.find(L"CPU0 · E1 · T1") != std::wstring::npos);
    CHECK(text.find(L"Логический процессор: 8") != std::wstring::npos);

    // Processor check box: all on -> all off -> all on; from a partial state it enables every
    // thread of the processor again (it never leaves the processor empty-handed on a partial).
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 0);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 0, 0, text));
    CHECK(text.find(L"Все потоки выключены (0 из 14)") != std::wstring::npos);
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFEull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);

    // SMT cycle of the performance group:
    // all -> only odd threads in pairs (bits 0,2,4,6 + all E) -> only even (bits 1,3,5,7 + all E)
    // -> all P off (only E) -> all P on again.
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3F55ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 10);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, text));
    CHECK(text.find(L"нечётные потоки в парах") != std::wstring::npos);
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FAAull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 10);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, text));
    CHECK(text.find(L"чётные потоки в парах") != std::wstring::npos);
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3F00ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 6);
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 14);

    // Efficiency group check box simply toggles all E threads.
    CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x00FFull);
    CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);

    // Individual thread check boxes work independently; core headers do not toggle anything.
    CHECK(ClickViewItem(view, CpuViewItemKind::CoreInfo, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 0, 1));
    CHECK_EQ_INT(ViewMask(view), 0x3FFDull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 0, 1));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 4, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3EFFull);
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 4, 0));
    CHECK_EQ_INT(ViewMask(view), 0x3FFFull);

    // Without SMT the performance group toggle is not a cycle: it turns all P threads off and on.
    const CpuTopology flat = MakeSyntheticTopology(4, 1, 2);
    TestHostWindow flatHost;
    CHECK(flatHost.Create(flat, {}, 420, 420));
    HWND flatView = flatHost.View();
    CHECK(flatView != nullptr);
    if (flatView != nullptr) {
        std::wstring flatTip;
        CHECK(GetCpuViewItemTooltip(flatView, CpuViewItemKind::PerformanceGroupToggle, 0, 0, flatTip));
        CHECK(flatTip.find(L"включить или выключить все потоки") != std::wstring::npos);
        CHECK_EQ_INT(ViewMask(flatView), 0x3Full);
        CHECK(ClickViewItem(flatView, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
        CHECK_EQ_INT(ViewMask(flatView), 0x30ull);
        CHECK(ClickViewItem(flatView, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
        CHECK_EQ_INT(ViewMask(flatView), 0x3Full);
        // With a single physical CPU (CPU0) all threads still report CPU0.
        CHECK(GetCpuViewItemTooltip(flatView, CpuViewItemKind::CoreInfo, 0, 0, flatTip));
        CHECK(flatTip.find(L"Ядро P1") != std::wstring::npos);
        CHECK(flatTip.find(L", CPU0") != std::wstring::npos);
    }
}

void CpuView_MultiProcessor() {
    // Two physical processors (CPU0 and CPU1), each with 4 SMT performance cores and 2 efficiency
    // cores: 10 threads per CPU, 20 total. Core numbering restarts inside each physical CPU
    // (P1-P4, E1-E2), thread numbering restarts inside each core (T1, T2), and every item
    // reports the physical CPU it belongs to.
    const CpuTopology topology = MakeSyntheticTopology(4, 2, 2, 2);
    CHECK_EQ_INT(topology.LogicalCpuCount(), 20);
    TestHostWindow host;
    CHECK(host.Create(topology, {}, 420, 620));
    HWND view = host.View();
    CHECK(view != nullptr);
    if (view == nullptr) {
        return;
    }
    CHECK_EQ_INT(GetCpuViewTotalThreadCount(view), 20);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 20);
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull);

    RECT cpu0Toggle{};
    RECT cpu1Toggle{};
    RECT cpu0GroupToggle{};
    RECT cpu1GroupToggle{};
    RECT cpu0Core{};
    RECT cpu0LastCore{};
    RECT cpu1Core{};
    RECT cpu1LastCore{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 0, 0, &cpu0Toggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 1, 0, &cpu1Toggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, &cpu0GroupToggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::PerformanceGroupToggle, 1, 0, &cpu1GroupToggle));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 0, 0, &cpu0Core));
    // Core 0 is CPU0/P1; cores 4-5 are CPU0/E1-E2; cores 6-9 are CPU1/P1-P4; 10-11 CPU1/E1-E2.
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 5, 0, &cpu0LastCore));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 6, 0, &cpu1Core));
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, 11, 0, &cpu1LastCore));
    // Each CPU label + check box is directly to the left of its own groups, vertically centred
    // on that processor's block; CPU1's block starts below CPU0's.
    CHECK(cpu0Toggle.right < cpu0GroupToggle.left);
    CHECK(cpu0Toggle.top > cpu0Core.top);
    CHECK(cpu0Toggle.bottom < cpu0LastCore.bottom);
    CHECK(cpu0LastCore.bottom < cpu1Toggle.top);
    CHECK(cpu1Toggle.right < cpu1GroupToggle.left);
    CHECK(cpu1Toggle.top > cpu1Core.top);
    CHECK(cpu1Toggle.bottom < cpu1LastCore.bottom);
    CHECK(cpu1Core.top > cpu0LastCore.bottom);
    CHECK(!GetCpuViewItemRect(view, CpuViewItemKind::ProcessorToggle, 2, 0, &cpu0Toggle));

    // Identifiers: P1/T1 exist on both CPUs; CPU0 and CPU1 are distinguished by the CPU number
    // and by the logical processor numbers in the tooltips.
    std::wstring text;
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 0, 0, text));
    CHECK(text.find(L"Процессор CPU0") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 1, 0, text));
    CHECK(text.find(L"Процессор CPU1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 0, 0, text));
    CHECK(text.find(L"Ядро P1") != std::wstring::npos);
    CHECK(text.find(L", CPU0") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 6, 0, text));
    CHECK(text.find(L"Ядро P1") != std::wstring::npos);
    CHECK(text.find(L", CPU1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 10, 0, text));
    CHECK(text.find(L"Ядро E1") != std::wstring::npos);
    CHECK(text.find(L", CPU1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ThreadToggle, 6, 1, text));
    CHECK(text.find(L"CPU1 · P1 · T2") != std::wstring::npos);
    CHECK(text.find(L"Логический процессор: 11") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ThreadToggle, 11, 0, text));
    CHECK(text.find(L"CPU1 · E2 · T1") != std::wstring::npos);
    CHECK(text.find(L"Логический процессор: 19") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 11, 0, text));
    CHECK(text.find(L"Ядро E2") != std::wstring::npos);
    CHECK(text.find(L", CPU1") != std::wstring::npos);

    // Both CPUs have their own P and E groups; group toggles address the group of the requested
    // physical processor only.
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 1, 0, text));
    CHECK(text.find(L"Производительные ядра (P) · CPU1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::EfficiencyGroupToggle, 1, 0, text));
    CHECK(text.find(L"Энергоэффективные ядра (E) · CPU1") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0, text));
    CHECK(text.find(L"Производительные ядра (P) · CPU0") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0, text));
    CHECK(text.find(L"Энергоэффективные ядра (E) · CPU0") != std::wstring::npos);

    // CPU1 check box: all on -> CPU1 off (bits 10-19 cleared) -> all on again.
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0x003FFull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 10);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 1, 0, text));
    CHECK(text.find(L"Все потоки выключены (0 из 10)") != std::wstring::npos);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::ProcessorToggle, 0, 0, text));
    CHECK(text.find(L"Включены все потоки (10 из 10)") != std::wstring::npos);
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull);

    // CPU0 check box: all on -> CPU0 off (bits 0-9 cleared, CPU1 stays on) -> all on.
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFC00ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 10);
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull);

    // Turning off one thread of CPU1 makes the CPU1 check box mixed; clicking it then switches
    // every thread of CPU1 back on (never off from a partial state).
    CHECK(ClickViewItem(view, CpuViewItemKind::ThreadToggle, 6, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull & ~(1ull << 10));
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull);

    // The SMT cycle of CPU1's performance group touches only CPU1's P cores: CPU0 stays intact,
    // CPU1 P cores keep odd threads (bits 10,12,14,16), CPU1 E cores (bits 18,19) stay on.
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0x003FFull | 0x0D5400ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 16);
    CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::PerformanceGroupToggle, 1, 0, text));
    CHECK(text.find(L"нечётные потоки в парах") != std::wstring::npos);

    // CPU1's efficiency group toggle turns off E1/E2 of CPU1 only (and back on).
    CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0x003FFull | 0x015400ull);
    CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0x003FFull | 0x0D5400ull);

    // CPU1's processor check box is in a partial state here: clicking it enables every thread of
    // CPU1 and leaves CPU0 untouched.
    CHECK(ClickViewItem(view, CpuViewItemKind::ProcessorToggle, 1, 0));
    CHECK_EQ_INT(ViewMask(view), 0xFFFFFull);
    // CPU0's performance group cycle: odd threads in CPU0's pairs (bits 0,2,4,6), CPU0 E cores
    // (bits 8,9) stay on, and CPU1 (bits 10-19) is not touched.
    CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
    CHECK_EQ_INT(ViewMask(view), 0x00355ull | 0xFFC00ull);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 16);
}

void CpuView_ManyCoresScrolls() {
    // 28 multithreaded cores (56 threads) in a narrow view as tall as the property page slot:
    // content does not fit vertically and the scroll bar appears.
    const CpuTopology topology = MakeSyntheticTopology(28, 2, 0);
    TestHostWindow host;
    CHECK(host.Create(topology, {}, 200, 173));
    HWND view = host.View();
    CHECK(view != nullptr);
    if (view == nullptr) {
        return;
    }
    CHECK_EQ_INT(GetCpuViewTotalThreadCount(view), 56);
    CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 56);

    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_ALL;
    const BOOL hasScrollInfo = GetScrollInfo(view, SB_VERT, &info);
    CHECK(hasScrollInfo != FALSE);
    if (hasScrollInfo) {
        CHECK(info.nMax > 0);
        CHECK(info.nMax + 1 > static_cast<int>(info.nPage));
        CHECK_EQ_INT(info.nPage, 173);
    }
    CHECK((GetWindowLongPtrW(view, GWL_STYLE) & WS_VSCROLL) != 0);

    RECT before{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, 0, 0, &before));
    SendMessageW(view, WM_VSCROLL, MAKEWPARAM(SB_LINEDOWN, 0), 0);
    RECT afterLine{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, 0, 0, &afterLine));
    CHECK(afterLine.top < before.top);
    SendMessageW(view, WM_VSCROLL, MAKEWPARAM(SB_TOP, 0), 0);
    RECT restored{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, 0, 0, &restored));
    CHECK_EQ_INT(restored.top, before.top);

    SendMessageW(view, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), MAKELPARAM(10, 10));
    RECT afterWheel{};
    CHECK(GetCpuViewItemRect(view, CpuViewItemKind::ThreadToggle, 0, 0, &afterWheel));
    CHECK(afterWheel.top < before.top);
    SendMessageW(view, WM_VSCROLL, MAKEWPARAM(SB_TOP, 0), 0);

    // The first row is complete and horizontally arranged; the next row starts below it.
    std::vector<RECT> titles;
    for (uint32_t core = 0; core < 4; ++core) {
        RECT rect{};
        CHECK(GetCpuViewItemRect(view, CpuViewItemKind::CoreInfo, core, 0, &rect));
        titles.push_back(rect);
    }
    CHECK_EQ_INT(titles[1].top, titles[0].top);
    CHECK(titles[1].left > titles[0].left);
}

void CpuView_LifetimeTracking() {
    const CpuTopology topology = MakeSyntheticTopology(1, 1, 0);
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    const LONG initial = GetCpuViewLiveCount();
    {
        TestHostWindow host;
        CHECK(host.Create(topology, {}, 200, 173));
        if (host.View() != nullptr) {
            CHECK_EQ_INT(GetCpuViewLiveCount(), initial + 1);
            RECT rect{};
            CleanupCpuViewClasses(instance);
            // Cleanup must not unregister a class while its window procedure is still live.
            CHECK(GetCpuViewItemRect(host.View(), CpuViewItemKind::CoreInfo, 0, 0, &rect));
        }
    }
    CHECK_EQ_INT(GetCpuViewLiveCount(), initial);

    CleanupCpuViewClasses(instance);
    {
        // Recreate after unregistering to cover stale-class replacement after a DLL reload.
        TestHostWindow host;
        CHECK(host.Create(topology, {}, 200, 173));
        if (host.View() != nullptr) {
            CHECK_EQ_INT(GetCpuViewLiveCount(), initial + 1);
        }
    }
    CHECK_EQ_INT(GetCpuViewLiveCount(), initial);
}

void PropertyPage_SyntheticHybrid() {
    const CpuTopology hybrid = MakeSyntheticTopology(4, 2, 6);
    const std::wstring targetExe = JoinPath(g_tempDir, L"HybridTarget.exe");
    const std::wstring sourceExe = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(CopyFileW(sourceExe.c_str(), targetExe.c_str(), FALSE) != FALSE);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());

    Capabilities caps = DetectCapabilities();
    caps.cpu = hybrid;
    caps.features.cpuAffinity = true;
    caps.features.threadLimit = false;
    caps.features.gpuPreference = false;
    caps.features.specificGpu = false;

    {
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps));
        PumpFor(100);
        HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        HWND view = pageDialog != nullptr ? GetDlgItem(pageDialog, IDC_CPU_VIEW) : nullptr;
        CHECK(view != nullptr);
        if (view != nullptr && pageDialog != nullptr) {
            CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 14);
            CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
            // All -> only odd threads in SMT pairs, E cores stay on.
            CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), 0x3F55ull);
            CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
            AppSettings loaded;
            CHECK(SettingsStore().Load(targetExe, hybrid, loaded));
            CHECK_EQ_STR(SerializeSelection(loaded.affinity), SerializeSelection(AffinitySelection{{0, 0x3F55ull}}));
            CHECK_EQ_INT(loaded.maxThreads, 0u);
        }
        CHECK(sheet.Close());
    }

    {
        // Reopen: the saved selection is restored, and the group toggle continues the cycle.
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps));
        PumpFor(100);
        HWND pageDialog = sheet.PageDialog();
        HWND view = pageDialog != nullptr ? GetDlgItem(pageDialog, IDC_CPU_VIEW) : nullptr;
        CHECK(view != nullptr);
        if (view != nullptr && pageDialog != nullptr) {
            CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 10);
            CHECK_EQ_INT(ViewMask(view), 0x3F55ull);

            // Odd in pairs -> even in pairs.
            CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), 0x3FAAull);
            CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
            // Even in pairs -> all P off, E cores stay on.
            CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), 0x3F00ull);
            CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
            AppSettings loaded;
            CHECK(SettingsStore().Load(targetExe, hybrid, loaded));
            CHECK_EQ_STR(SerializeSelection(loaded.affinity), SerializeSelection(AffinitySelection{{0, 0x3F00ull}}));

            // All off through the E group toggle; E group then turns all E threads back on.
            CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
            CHECK_EQ_INT(GetCpuViewSelectedThreadCount(view), 0);
            CHECK_EQ_INT(ViewMask(view), 0ull);
            CHECK(ClickViewItem(view, CpuViewItemKind::EfficiencyGroupToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), 0x3F00ull);

            // Turning the P group on restores every thread: settings return to default and the
            // registry value is removed.
            CHECK(ClickViewItem(view, CpuViewItemKind::PerformanceGroupToggle, 0, 0));
            CHECK_EQ_INT(ViewMask(view), 0x3FFFull);
            CHECK_EQ_INT(SendApply(pageDialog), static_cast<LRESULT>(PSNRET_NOERROR));
            std::wstring rawSettings;
            CHECK(!reg::GetString(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str(), rawSettings));
            CHECK(SettingsStore().Load(targetExe, hybrid, loaded));
            CHECK(loaded.affinity.empty());
        }
        CHECK(sheet.Close());
    }

    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    DeleteFileW(targetExe.c_str());
}

void PropertyPage_Localization() {
    const std::wstring targetExe = JoinPath(g_tempDir, L"LocalizedTarget.exe");
    const std::wstring sourceExe = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(CopyFileW(sourceExe.c_str(), targetExe.c_str(), FALSE) != FALSE);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());

    Capabilities caps = DetectCapabilities();
    caps.cpu = MakeSyntheticTopology(2, 2, 1);
    caps.features.cpuAffinity = true;
    caps.features.threadLimit = false;
    caps.features.gpuPreference = false;
    caps.features.specificGpu = false;

    SetLocalizationLanguage(LocalizedLanguage::English);
    {
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps));
        PumpFor(100);
        HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        if (pageDialog != nullptr) {
            CHECK_EQ_STR(WindowText(GetDlgItem(pageDialog, IDC_CPU_GROUP)), L"Processor affinity (CPU)");
            CHECK_EQ_STR(WindowText(GetDlgItem(pageDialog, IDC_THREADS_GROUP)), L"Process thread limit");
            CHECK_EQ_STR(WindowText(GetDlgItem(pageDialog, IDC_THREADS_LABEL)), L"Threads (1–4096):");

            HWND view = GetDlgItem(pageDialog, IDC_CPU_VIEW);
            std::wstring tooltip;
            CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 0, 0, tooltip));
            CHECK(tooltip.find(L"Core ") != std::wstring::npos);
            CHECK(tooltip.find(L"Enabled threads: ") != std::wstring::npos);
            CHECK(tooltip.find(L"Ядро ") == std::wstring::npos);

            HWND tab = FindWindowExW(sheet.SheetWindow(), nullptr, WC_TABCONTROLW, nullptr);
            CHECK(tab != nullptr);
            if (tab != nullptr) {
                wchar_t tabText[128]{};
                TCITEMW tabItem{};
                tabItem.mask = TCIF_TEXT;
                tabItem.pszText = tabText;
                tabItem.cchTextMax = static_cast<int>(std::size(tabText));
                SendMessageW(tab, TCM_GETITEMW, 0, reinterpret_cast<LPARAM>(&tabItem));
                CHECK_EQ_STR(tabText, L"Device affinity");
            }
            CHECK(FindButtonWithText(sheet.SheetWindow(), L"OK") != nullptr);
            CHECK(FindButtonWithText(sheet.SheetWindow(), L"Cancel") != nullptr);
        }
        CHECK(sheet.Close());
    }

    SetLocalizationLanguage(LocalizedLanguage::German);
    {
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps));
        PumpFor(100);
        HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        if (pageDialog != nullptr) {
            CHECK_EQ_STR(WindowText(GetDlgItem(pageDialog, IDC_CPU_GROUP)), L"Prozessorzuordnung (CPU)");
            HWND view = GetDlgItem(pageDialog, IDC_CPU_VIEW);
            std::wstring tooltip;
            CHECK(GetCpuViewItemTooltip(view, CpuViewItemKind::CoreInfo, 0, 0, tooltip));
            CHECK(tooltip.find(L"Kern ") != std::wstring::npos);
            CHECK(tooltip.find(L"Aktivierte Threads: ") != std::wstring::npos);
            CHECK(FindButtonWithText(sheet.SheetWindow(), L"Abbrechen") != nullptr);
        }
        CHECK(sheet.Close());
    }
    SetLocalizationLanguage(LocalizedLanguage::Russian);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    DeleteFileW(targetExe.c_str());
}

void PropertyPage_AllLanguageFooterLayout() {
    const std::wstring targetExe = JoinPath(g_tempDir, L"AllLanguageTarget.exe");
    const std::wstring sourceExe = JoinPath(ParentDirectory(GetModuleFilePath(nullptr)), L"AffinityProbe.exe");
    CHECK(CopyFileW(sourceExe.c_str(), targetExe.c_str(), FALSE) != FALSE);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    reg::DeleteValue(HKEY_CURRENT_USER, kOfficialGpuSubKey, targetExe.c_str());

    Capabilities caps = DetectCapabilities();
    caps.cpu = MakeSyntheticTopology(2, 2, 1);
    caps.features.cpuAffinity = true;
    caps.features.threadLimit = true;
    caps.features.gpuPreference = true;
    caps.features.specificGpu = false;

    for (int value = 0; value < static_cast<int>(LocalizedLanguage::Count); ++value) {
        SetLocalizationLanguage(static_cast<LocalizedLanguage>(value));
        ModelessSheet sheet;
        CHECK(sheet.Open(targetExe, caps));
        PumpFor(100);
        const HWND pageDialog = sheet.PageDialog();
        CHECK(pageDialog != nullptr);
        if (pageDialog != nullptr) {
            const HWND footer = GetDlgItem(pageDialog, IDC_FOOTER);
            CHECK(footer != nullptr);
            if (footer != nullptr) {
                RECT client{};
                GetClientRect(footer, &client);
                const std::wstring text = WindowText(footer);
                const int needed = MeasureTextHeight(footer, text);
                if (needed > client.bottom + 2) {
                    WriteStandardOutput(Format(L"Footer overflow language=%d needed=%d available=%d text=[%s]\n",
                                               value, needed, client.bottom, text.c_str()));
                }
                CHECK(needed <= client.bottom + 2);
            }
        }
        CHECK(sheet.Close());
    }
    SetLocalizationLanguage(LocalizedLanguage::Russian);
    reg::DeleteValue(HKEY_CURRENT_USER, kSettingsSubKey, targetExe.c_str());
    DeleteFileW(targetExe.c_str());
}

void PropertyPage_CreateFailureReleasesContext() {
    PROPSHEETPAGEW page{};
    const LONG initial = GetDeviceAffinityPageContextCount();
    const HPROPSHEETPAGE created = CreateDeviceAffinityPageForTest(page, GetModuleHandleW(nullptr),
                                                                    GetModuleFilePath(nullptr), DetectCapabilities());
    if (created != nullptr) {
        DestroyPropertySheetPage(created);
    }
    CHECK(created == nullptr);
    CHECK_EQ_INT(GetDeviceAffinityPageContextCount(), initial);
}

void PropertyPage_PropertySheetFailureReleasesContext() {
    const LONG initial = GetDeviceAffinityPageContextCount();
    PROPSHEETPAGEW page{};
    FillDeviceAffinityPageForTest(page, GetModuleHandleW(nullptr), GetModuleFilePath(nullptr), DetectCapabilities());
    PROPSHEETHEADERW sheet{};
    sheet.dwSize = sizeof(sheet);
    sheet.nPages = 0;  // Reject the header before PropertySheetW creates a window.
    sheet.ppsp = nullptr;
    const INT_PTR result = PropertySheetW(&sheet);
    CompleteDeviceAffinityPageCreation(page, result >= 0);
    CHECK(result == -1 || result == 0);
    CHECK_EQ_INT(GetDeviceAffinityPageContextCount(), initial);
}

struct TestCase {
    const wchar_t* name;
    void (*run)();
};

const TestCase kTests[] = {
    {L"ShellDll_ComEntryPoints", &ShellDll_ComEntryPoints},
    {L"ShellExt_SelectionFiltering", &ShellExt_SelectionFiltering},
    {L"PropertyPage_FooterText", &PropertyPage_FooterText},
    {L"PropertyPage_ModelessSheet", &PropertyPage_ModelessSheet},
    {L"PropertyPage_HiddenSectionsShift", &PropertyPage_HiddenSectionsShift},
    {L"PropertyPage_InstallThreadLimitOption", &PropertyPage_InstallThreadLimitOption},
    {L"CpuView_ChooseColumns", &CpuView_ChooseColumns},
    {L"CpuView_SymmetricLayout", &CpuView_SymmetricLayout},
    {L"CpuView_LeftAlignedProcessor", &CpuView_LeftAlignedProcessor},
    {L"CpuView_SyntheticPPlusE", &CpuView_SyntheticPPlusE},
    {L"CpuView_MultiProcessor", &CpuView_MultiProcessor},
    {L"CpuView_ManyCoresScrolls", &CpuView_ManyCoresScrolls},
    {L"CpuView_LifetimeTracking", &CpuView_LifetimeTracking},
    {L"PropertyPage_SyntheticHybrid", &PropertyPage_SyntheticHybrid},
    {L"PropertyPage_Localization", &PropertyPage_Localization},
    {L"PropertyPage_AllLanguageFooterLayout", &PropertyPage_AllLanguageFooterLayout},
    {L"PropertyPage_CreateFailureReleasesContext", &PropertyPage_CreateFailureReleasesContext},
    {L"PropertyPage_PropertySheetFailureReleasesContext", &PropertyPage_PropertySheetFailureReleasesContext},
};

}  // namespace

int wmain(int argc, wchar_t** argv) {
    // The existing UI assertions use the Russian source layout. Keep them deterministic; the
    // localization unit tests separately cover the other catalogs.
    SetLocalizationLanguage(LocalizedLanguage::Russian);
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--filter" && i + 1 < argc) {
            g_filter = argv[++i];
        } else if (arg == L"--show-ui") {
            g_showUi = true;
        }
    }

    // Temp directory for shortcuts, dummy files and the throwaway target executable.
    wchar_t tempBase[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempBase);
    g_tempDir = JoinPath(tempBase, L"DeviceAffinityShellTests_" + std::to_wstring(GetCurrentProcessId()));
    CreateDirectoryW(g_tempDir.c_str(), nullptr);

    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&controls);
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    CHECK(SUCCEEDED(comResult));

    int ran = 0;
    for (const TestCase& test : kTests) {
        const std::wstring name = test.name;
        if (!g_filter.empty() && name.find(g_filter) == std::wstring::npos) {
            continue;
        }
        g_currentTest = name;
        test.run();
        ++ran;
    }

    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }

    // Best-effort temp cleanup (the exe cannot be removed while still mapped; it is not).
    DeleteFileW(JoinPath(g_tempDir, L"probe-link.lnk").c_str());
    DeleteFileW(JoinPath(g_tempDir, L"doc-link.lnk").c_str());
    DeleteFileW(JoinPath(g_tempDir, L"document.txt").c_str());
    DeleteFileW(JoinPath(g_tempDir, L"PageTarget.exe").c_str());
    DeleteFileW(JoinPath(g_tempDir, L"HybridTarget.exe").c_str());
    RemoveDirectoryW(g_tempDir.c_str());

    const std::wstring summary = Format(L"%d tests, %d checks, %d failures\n", ran, g_checks, g_failures);
    if (g_failures == 0) {
        WriteStandardOutput(L"ALL PASSED: " + summary);
        return 0;
    }
    WriteStandardError(L"FAILED: " + summary);
    return 1;
}
