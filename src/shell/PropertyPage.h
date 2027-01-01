#pragma once

#include "Capabilities.h"

#include <windows.h>
#include <commctrl.h>
#include <prsht.h>

#include <string>

namespace da {

// Title of the property sheet tab.
const wchar_t* DeviceAffinityPageTitle();

// Creates a property sheet page for exePath. The page owns its state and frees it when the
// page is released (PSPCB_RELEASE). Callers must check capabilities.features.Any() beforehand:
// the page itself hides unavailable sections, but an entirely empty page should not be added.
// instance is the module that contains IDD_DEVICE_AFFINITY_PAGE (the shell DLL or the preview host).
HPROPSHEETPAGE CreateDeviceAffinityPage(HINSTANCE instance, std::wstring exePath, Capabilities capabilities);

// Fills a PROPSHEETPAGEW describing the same page, for hosts that pass page templates directly
// to PropertySheetW (PSH_PROPSHEETPAGE). The page state is still owned by the page and released
// via the page callback. Installed options are always applied in production builds.
void FillDeviceAffinityPage(PROPSHEETPAGEW& page, HINSTANCE instance, std::wstring exePath,
                            Capabilities capabilities);
// Completes the ownership transfer after PropertySheetW returns. pageCreated is false for an
// error return; for a modal sheet it is true for both 0 and positive success return values.
void CompleteDeviceAffinityPageCreation(PROPSHEETPAGEW& page, bool pageCreated);

#ifndef NDEBUG
// Debug-only entry point for synthetic UI tests. Production code must use the functions above.
void FillDeviceAffinityPageForTest(PROPSHEETPAGEW& page, HINSTANCE instance, std::wstring exePath,
                                   Capabilities capabilities);
// Number of allocated page contexts, used by the creation-failure ownership regression test.
LONG GetDeviceAffinityPageContextCount();
// Fills page and forces CreatePropertySheetPageW to reject it before dialog creation.
HPROPSHEETPAGE CreateDeviceAffinityPageForTest(PROPSHEETPAGEW& page, HINSTANCE instance,
                                               std::wstring exePath, Capabilities capabilities);
#endif

// Text shown under the sections. Explains when each setting takes effect depending on whether
// the background agent is running. Pure function, exposed for tests.
std::wstring BuildFooterText(bool showCpu, bool showThreads, bool showGpu, bool agentRunning);

// True when the per-user background agent holds its single-instance mutex.
bool IsAgentRunning();

}  // namespace da
