#pragma once

#include "CpuTopology.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace da {

// Notification sent to the parent dialog through WM_COMMAND when the user changes the
// selected logical processors in the view.
inline constexpr WORD kCpuViewSelectionChanged = 0x0F01;

#ifndef NDEBUG
// Debug-only item identifiers used by UI tests and automation.
enum class CpuViewItemKind {
    ProcessorToggle,          // checkbox + CPU<N> label: switches every thread of a physical CPU
    PerformanceGroupToggle,   // P-core group checkbox inside a physical CPU
    EfficiencyGroupToggle,    // E-core group checkbox inside a physical CPU
    CoreInfo,                 // core tile: hover target for the core tooltip, not clickable
    ThreadToggle,             // individual hardware thread checkbox (T<M>)
};
#endif

// Chooses a balanced number of columns for coreCount cards when at most maxColumns fit in a row.
// For example, 10 cores with room for 7 columns become two rows of 5 rather than 7 + 3.
int CpuViewChooseColumns(int coreCount, int maxColumns);

// Creates the custom CPU selection view as a child window. The view copies topology and starts
// with initialSelection (an empty selection means "all logical processors selected", matching
// the application settings convention). Cores are grouped by physical processor: each processor
// gets a checkbox + CPU<N> label directly to the left of its P/E groups, and the tiles contain
// only thread checkboxes (CPU/N, P/N, E/N and T/N identifiers appear in the tooltips).
HWND CreateCpuView(HWND parent, HINSTANCE instance, int controlId, HFONT font, const RECT& rect,
                   const CpuTopology& topology, const AffinitySelection& initialSelection);

// Number of live CPU views, including windows currently being created. The shell extension uses
// this to prevent DLL unload while one of its window procedures is still executing.
LONG GetCpuViewLiveCount();

// Unregisters classes owned by this module when no CPU view is alive. Called during DLL detach.
void CleanupCpuViewClasses(HINSTANCE instance);

AffinitySelection GetCpuViewSelection(HWND view);
int GetCpuViewSelectedThreadCount(HWND view);
int GetCpuViewTotalThreadCount(HWND view);

#ifndef NDEBUG
// Debug-only UI test/automation accessors. They are not part of the Release API.
// - ProcessorToggle and Performance/EfficiencyGroupToggle use coreIndex as the physical processor
//   number (CpuCore::processorIndex, shown as CPU<N>) and ignore threadIndex;
// - CoreInfo uses the core's source index from CpuTopology and ignores threadIndex;
// - ThreadToggle uses the core's source index and the 0-based thread index inside the core.
bool GetCpuViewItemRect(HWND view, CpuViewItemKind kind, uint32_t coreIndex, uint8_t threadIndex,
                        RECT* rect);

// Returns the tooltip text for an item. The view itself only shows it after the mouse rests.
bool GetCpuViewItemTooltip(HWND view, CpuViewItemKind kind, uint32_t coreIndex, uint8_t threadIndex,
                           std::wstring& text);
#endif

}  // namespace da
