// DeviceAffinityShell.dll - COM in-proc server entry points. The exports are declared in
// shell.def; DllGetClassObject and DllCanUnloadNow live in ShellExt.cpp.

#include "ShellGlobal.h"
#include "CpuView.h"

#include <windows.h>

BOOL APIENTRY DllMain(HINSTANCE instance, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        da::g_shellInstance = instance;
        DisableThreadLibraryCalls(instance);
    } else if (reason == DLL_PROCESS_DETACH) {
        da::CleanupCpuViewClasses(instance);
    }
    return TRUE;
}
