#pragma once

#include "Affinity.h"

#include <windows.h>
#include <string>

namespace da {

// Applies selection to a process that was created suspended (and optionally its primary thread).
// A selection contained in the process's current processor group uses a hard affinity mask;
// selections spanning groups (or targeting another group) use Windows CPU sets (soft affinity,
// Windows 10 2004+).
bool ApplyAffinityToSuspendedProcess(HANDLE process, HANDLE primaryThread, const AffinitySelection& selection,
                                     std::wstring* error = nullptr);

// Applies selection to an already running process. Used by the background agent. For multi-group
// selections every existing thread is updated on a best-effort basis, and future threads inherit
// the process default CPU sets. Returns false if any existing thread could not be updated.
bool ApplyAffinityToRunningProcess(HANDLE process, DWORD processId, const AffinitySelection& selection,
                                   std::wstring* error = nullptr);

// Creates a process in the job-less sense; no job objects are used by this project.
// Exposes CPU set availability for diagnostics.
bool IsCpuSetApiAvailable();

#ifndef NDEBUG
// Debug-only width check used by the Win32 regression test. It reports whether a group mask can
// be passed to SetProcessAffinityMask without truncation in this build.
bool ProcessAffinityMaskFits(uint64_t mask);
#endif

}  // namespace da
