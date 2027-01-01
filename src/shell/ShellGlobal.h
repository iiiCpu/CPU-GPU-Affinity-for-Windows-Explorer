#pragma once

#include <windows.h>

namespace da {

extern HINSTANCE g_shellInstance;
extern volatile LONG g_shellObjectCount;
extern volatile LONG g_shellLockCount;

}  // namespace da
