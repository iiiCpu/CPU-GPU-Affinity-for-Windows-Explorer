#include "Localization.h"

#include <commctrl.h>

#include <iterator>
#include <string>

namespace da {

int WINAPI LocalizedMessageBox(HWND hwnd, LPCWSTR text, LPCWSTR caption, UINT type) {
    const std::wstring localizedText = LocalizeText(text);
    const std::wstring localizedCaption = LocalizeText(caption);
    return ::MessageBoxW(hwnd, localizedText.c_str(), localizedCaption.c_str(), type);
}

BOOL WINAPI LocalizedSetWindowText(HWND hwnd, LPCWSTR text) {
    const std::wstring localized = LocalizeText(text);
    return ::SetWindowTextW(hwnd, localized.c_str());
}

LRESULT WINAPI LocalizedSendMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case CB_ADDSTRING:
        case WM_SETTEXT: {
            if (lParam != 0) {
                const std::wstring localized = LocalizeText(reinterpret_cast<LPCWSTR>(lParam));
                return ::SendMessageW(hwnd, message, wParam, reinterpret_cast<LPARAM>(localized.c_str()));
            }
            break;
        }
        case TTM_ADDTOOLW:
        case TTM_UPDATETIPTEXTW: {
            if (lParam != 0) {
                const auto* toolInfo = reinterpret_cast<const TOOLINFOW*>(lParam);
                if (toolInfo->lpszText != nullptr) {
                    const std::wstring localized = LocalizeText(toolInfo->lpszText);
                    TOOLINFOW copy = *toolInfo;
                    copy.lpszText = const_cast<wchar_t*>(localized.c_str());
                    return ::SendMessageW(hwnd, message, wParam, reinterpret_cast<LPARAM>(&copy));
                }
            }
            break;
        }
        default:
            break;
    }
    return ::SendMessageW(hwnd, message, wParam, lParam);
}

void LocalizeWindowTextTree(HWND hwnd) {
    if (hwnd == nullptr) {
        return;
    }
    wchar_t buffer[2048]{};
    const int length = ::GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
    if (length > 0) {
        const std::wstring localized = LocalizeText(buffer);
        if (localized != buffer) {
            ::SetWindowTextW(hwnd, localized.c_str());
        }
    }
    for (HWND child = ::GetWindow(hwnd, GW_CHILD); child != nullptr; child = ::GetWindow(child, GW_HWNDNEXT)) {
        LocalizeWindowTextTree(child);
    }
}

}  // namespace da
