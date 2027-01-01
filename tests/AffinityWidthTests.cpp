// Win32-only regression for DWORD_PTR affinity-mask truncation.
#include "ProcessAffinity.h"

#include <windows.h>

#include <cstdio>

int wmain() {
    if constexpr (sizeof(DWORD_PTR) != 4) {
        std::fwprintf(stderr, L"This test must run as a 32-bit executable; DWORD_PTR=%u\n",
                      static_cast<unsigned>(sizeof(DWORD_PTR)));
        return 2;
    }

    struct Case {
        uint64_t mask;
        bool fits;
        const wchar_t* name;
    };
    const Case cases[] = {
        {0x00000000FFFFFFFFull, true, L"low 32 bits"},
        {0x0000000100000000ull, false, L"high bit only"},
        {0x0000000100000001ull, false, L"high and low bits"},
    };
    for (const Case& test : cases) {
        const bool actual = da::ProcessAffinityMaskFits(test.mask);
        if (actual != test.fits) {
            std::fwprintf(stderr, L"FAIL: %s mask=0x%016llX, fits=%d, expected=%d\n", test.name,
                          static_cast<unsigned long long>(test.mask), actual ? 1 : 0, test.fits ? 1 : 0);
            return 1;
        }
    }
    std::wprintf(L"Affinity width checks passed for 32-bit DWORD_PTR.\n");
    return 0;
}
