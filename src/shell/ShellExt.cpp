// Shell property sheet handler (IShellExtInit + IShellPropSheetExt) for .exe files and .lnk
// shortcuts that point to executables.

#include "Capabilities.h"
#include "CpuView.h"
#include "PathUtil.h"
#include "PropertyPage.h"
#include "ShellGlobal.h"
#include "StringUtil.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <new>
#include <string>

namespace da {
HINSTANCE g_shellInstance = nullptr;
volatile LONG g_shellObjectCount = 0;
volatile LONG g_shellLockCount = 0;
}  // namespace da

namespace {

using namespace da;
using Microsoft::WRL::ComPtr;

// {61AB6A23-0B55-4846-80CB-2B190CA837B3}
const GUID kClsidDeviceAffinityShell = {0x61ab6a23,
                                        0x0b55,
                                        0x4846,
                                        {0x80, 0xcb, 0x2b, 0x19, 0x0c, 0xa8, 0x37, 0xb3}};

void SafeReleaseStgMedium(STGMEDIUM* medium) {
    if (medium != nullptr && medium->tymed != TYMED_NULL) {
        ReleaseStgMedium(medium);
    }
}

// Accepts a path to an .exe or to an .lnk that targets an .exe. Returns the canonical target path.
bool ResolveShellItemExecutable(const std::wstring& rawPath, std::wstring& exePath) {
    exePath.clear();
    if (rawPath.empty()) {
        return false;
    }

    if (HasExeExtension(rawPath)) {
        if (!FileExists(rawPath)) {
            return false;
        }
        exePath = CanonicalizePath(rawPath);
        return true;
    }

    const size_t dot = rawPath.find_last_of(L'.');
    if (dot == std::wstring::npos || _wcsicmp(rawPath.c_str() + dot, L".lnk") != 0) {
        return false;
    }
    if (!FileExists(rawPath)) {
        return false;
    }

    ComPtr<IShellLinkW> link;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
    if (FAILED(hr) || link == nullptr) {
        return false;
    }
    ComPtr<IPersistFile> persist;
    if (FAILED(link.As(&persist)) || persist == nullptr) {
        return false;
    }
    if (FAILED(persist->Load(rawPath.c_str(), STGM_READ))) {
        return false;
    }

    wchar_t target[32768]{};
    if (FAILED(link->GetPath(target, static_cast<int>(std::size(target)), nullptr, 0)) || target[0] == L'\0') {
        return false;
    }
    if (!HasExeExtension(target) || !FileExists(target)) {
        return false;
    }
    exePath = CanonicalizePath(target);
    return true;
}

class ShellExt final : public IShellExtInit, public IShellPropSheetExt {
public:
    ShellExt() { InterlockedIncrement(&g_shellObjectCount); }

    ~ShellExt() { InterlockedDecrement(&g_shellObjectCount); }

    // IUnknown (IShellExtInit is the first base, so its pointer equals the object pointer).
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (ppvObject == nullptr) {
            return E_POINTER;
        }
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IShellExtInit)) {
            *ppvObject = static_cast<IShellExtInit*>(this);
        } else if (IsEqualIID(riid, IID_IShellPropSheetExt)) {
            *ppvObject = static_cast<IShellPropSheetExt*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount_)); }

    ULONG STDMETHODCALLTYPE Release() override {
        const LONG remaining = InterlockedDecrement(&refCount_);
        if (remaining == 0) {
            delete this;
        }
        return static_cast<ULONG>(remaining);
    }

    // IShellExtInit
    HRESULT STDMETHODCALLTYPE Initialize(PCIDLIST_ABSOLUTE /*pidlFolder*/, IDataObject* dataObject,
                                         HKEY /*hKeyProgID*/) override {
        exePath_.clear();
        if (dataObject == nullptr) {
            return E_INVALIDARG;
        }

        FORMATETC format{};
        format.cfFormat = CF_HDROP;
        format.ptd = nullptr;
        format.dwAspect = DVASPECT_CONTENT;
        format.lindex = -1;
        format.tymed = TYMED_HGLOBAL;

        STGMEDIUM medium{};
        const HRESULT hr = dataObject->GetData(&format, &medium);
        if (FAILED(hr)) {
            return S_OK;  // No file names in the data object: nothing to extend.
        }

        std::wstring itemPath;
        if (medium.tymed == TYMED_HGLOBAL && medium.hGlobal != nullptr) {
            const HDROP drop = static_cast<HDROP>(GlobalLock(medium.hGlobal));
            if (drop != nullptr) {
                const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
                if (count == 1) {
                    const UINT length = DragQueryFileW(drop, 0, nullptr, 0);
                    if (length > 0 && length < 32768) {
                        std::wstring buffer(length + 1, L'\0');
                        const UINT copied = DragQueryFileW(drop, 0, buffer.data(), length + 1);
                        if (copied > 0 && copied <= length) {
                            buffer.resize(copied);
                            itemPath = std::move(buffer);
                        }
                    }
                }
                GlobalUnlock(medium.hGlobal);
            }
        }
        SafeReleaseStgMedium(&medium);

        // The page is only added for a single .exe file or a shortcut to an .exe.
        if (!itemPath.empty()) {
            std::wstring resolved;
            if (ResolveShellItemExecutable(itemPath, resolved)) {
                exePath_ = std::move(resolved);
            }
        }
        return S_OK;
    }

    // IShellPropSheetExt
    HRESULT STDMETHODCALLTYPE AddPages(LPFNADDPROPSHEETPAGE addPageProc, LPARAM lParam) override {
        if (exePath_.empty() || addPageProc == nullptr) {
            return S_OK;
        }

        Capabilities capabilities = DetectCapabilities();
        ApplyInstallOptions(capabilities);
        if (!capabilities.features.Any()) {
            return S_OK;  // No setting is available after hardware and install-option checks.
        }

        HPROPSHEETPAGE page = CreateDeviceAffinityPage(g_shellInstance, exePath_, std::move(capabilities));
        if (page == nullptr) {
            return E_OUTOFMEMORY;
        }
        if (!addPageProc(page, lParam)) {
            DestroyPropertySheetPage(page);
            return S_OK;
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ReplacePage(UINT /*uPageID*/, LPFNADDPROPSHEETPAGE /*replacePageProc*/,
                                          LPARAM /*lParam*/) override {
        return E_NOTIMPL;
    }

private:
    LONG refCount_ = 1;
    std::wstring exePath_;
};

class ClassFactory final : public IClassFactory {
public:
    ClassFactory() { InterlockedIncrement(&g_shellObjectCount); }
    ~ClassFactory() { InterlockedDecrement(&g_shellObjectCount); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (ppvObject == nullptr) {
            return E_POINTER;
        }
        *ppvObject = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObject = static_cast<IClassFactory*>(this);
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

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppvObject) override {
        if (ppvObject == nullptr) {
            return E_POINTER;
        }
        *ppvObject = nullptr;
        if (outer != nullptr) {
            return CLASS_E_NOAGGREGATION;
        }
        auto* object = new (std::nothrow) ShellExt();
        if (object == nullptr) {
            return E_OUTOFMEMORY;
        }
        const HRESULT hr = object->QueryInterface(riid, ppvObject);
        object->Release();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) {
            InterlockedIncrement(&g_shellLockCount);
        } else {
            InterlockedDecrement(&g_shellLockCount);
        }
        return S_OK;
    }

private:
    LONG refCount_ = 1;
};

}  // namespace

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppvObject) {
    if (ppvObject == nullptr) {
        return E_POINTER;
    }
    *ppvObject = nullptr;
    if (!IsEqualCLSID(rclsid, kClsidDeviceAffinityShell)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }

    auto* factory = new (std::nothrow) ClassFactory();
    if (factory == nullptr) {
        return E_OUTOFMEMORY;
    }
    const HRESULT hr = factory->QueryInterface(riid, ppvObject);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow(void) {
    return (g_shellObjectCount == 0 && g_shellLockCount == 0 && da::GetCpuViewLiveCount() == 0) ? S_OK : S_FALSE;
}
