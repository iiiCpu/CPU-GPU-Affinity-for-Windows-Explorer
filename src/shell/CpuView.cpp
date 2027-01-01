#include "CpuView.h"

#include "Localization.h"

#include "StringUtil.h"

#include <commctrl.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdlib>
#include <cwchar>
#include <map>
#include <new>
#include <set>
#include <string>
#include <vector>

namespace da {

int CpuViewChooseColumns(int coreCount, int maxColumns) {
    if (coreCount <= 0 || maxColumns <= 0) {
        return 0;
    }
    const int rows = (coreCount + maxColumns - 1) / maxColumns;
    return (coreCount + rows - 1) / rows;
}

namespace {

constexpr UINT_PTR kTooltipTimerId = 1;
constexpr UINT kTooltipDelayMs = 450;

constexpr COLORREF kAccentColor = RGB(0, 103, 192);
constexpr COLORREF kHoverColor = RGB(229, 241, 251);
constexpr COLORREF kSeparatorColor = RGB(196, 196, 196);
constexpr COLORREF kPerformanceFrameColor = RGB(170, 115, 115);  // muted brick red
constexpr COLORREF kEfficiencyFrameColor = RGB(105, 145, 110);   // muted sage green

// The class name is instance-specific. Remember classes registered by this module so a reload can
// replace stale registrations, while live views keep both the class and the DLL loaded.
SRWLOCK g_cpuViewClassLock = SRWLOCK_INIT;
std::set<HINSTANCE> g_readyCpuViewClasses;
volatile LONG g_liveCpuViewCount = 0;

LONG ReadLiveCpuViewCount() {
    return InterlockedCompareExchange(&g_liveCpuViewCount, 0, 0);
}

void ReleaseLiveCpuView() {
    AcquireSRWLockExclusive(&g_cpuViewClassLock);
    InterlockedDecrement(&g_liveCpuViewCount);
    ReleaseSRWLockExclusive(&g_cpuViewClassLock);
}

void ReserveLiveCpuView() {
    AcquireSRWLockExclusive(&g_cpuViewClassLock);
    InterlockedIncrement(&g_liveCpuViewCount);
    ReleaseSRWLockExclusive(&g_cpuViewClassLock);
}

int ScaleMetric(int value, int dpi) {
    return MulDiv(value, dpi, 96);
}

int WindowDpi(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr) {
        const auto getDpiForWindow = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(user32, "GetDpiForWindow"));
        if (getDpiForWindow != nullptr) {
            const UINT dpi = getDpiForWindow(hwnd);
            if (dpi != 0) {
                return static_cast<int>(dpi);
            }
        }
    }
    HDC dc = GetDC(hwnd);
    if (dc == nullptr) {
        return 96;
    }
    const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    ReleaseDC(hwnd, dc);
    return dpi > 0 ? dpi : 96;
}

std::wstring ReadProcessorName() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) !=
        ERROR_SUCCESS) {
        return std::wstring();
    }
    wchar_t buffer[512]{};
    DWORD type = 0;
    DWORD bytes = sizeof(buffer);
    const LONG result = RegQueryValueExW(key, L"ProcessorNameString", nullptr, &type,
                                         reinterpret_cast<LPBYTE>(buffer), &bytes);
    RegCloseKey(key);
    if (result != ERROR_SUCCESS || type != REG_SZ) {
        return std::wstring();
    }
    buffer[(std::size(buffer)) - 1] = L'\0';
    return Trim(buffer);
}

enum class CheckVisual {
    Unchecked,
    Checked,
    Mixed,
    Odd,
    Even,
};

struct Metrics {
    int dpi = 96;
    int padX = 0;
    int padY = 0;
    int gapText = 0;
    int framePad = 0;
    int gapX = 0;
    int gapY = 0;
    int groupGap = 0;
    int processorGap = 0;
    int contentPadY = 0;
    int processorColGap = 0;
    int sepGap = 0;
    int boxSize = 0;
    int rowH = 0;
    int cardW = 0;
    int processorLabelW = 0;
    int toggleGap = 0;
};

struct ViewCore {
    uint32_t sourceIndex = 0;
    uint8_t efficiencyClass = 0;
    int groupIndex = 0;
    int processorNumber = 0;  // CPU<N> of the physical processor that owns this core
    std::wstring title;       // core identifier P<N>/E<N>, used only in tooltips
    std::vector<LogicalCpu> threads;
    std::vector<bool> checked;
    RECT card{};
    std::vector<RECT> threadRects;
    int infoItem = -1;
    std::vector<int> threadItems;
};

struct ViewGroup {
    int processor = -1;  // index into CpuViewState::processors
    bool efficiency = false;
    bool supportsCycle = false;
    std::vector<int> cores;  // indices into CpuViewState::cores
    RECT frame{};
    RECT toggleBox{};
    int toggleItem = -1;
    int columns = 0;
    int rows = 0;
    int cardH = 0;
};

struct ViewProcessor {
    uint32_t processorIndex = 0;  // 0-based physical package number
    int number = 0;               // display number in CPU<N>
    std::wstring title;           // CPU<N>
    std::vector<int> groups;      // indices into CpuViewState::groups
    RECT labelRect{};
    RECT toggleBox{};
    int toggleItem = -1;
};

enum class ItemKind {
    ProcessorToggle,
    GroupToggle,
    CoreInfo,
    ThreadToggle,
};

struct ViewItem {
    ItemKind kind = ItemKind::GroupToggle;
    int processor = -1;  // index into CpuViewState::processors
    int group = -1;      // index into CpuViewState::groups
    int core = -1;       // index into CpuViewState::cores
    int thread = -1;     // index into ViewCore::threads
    RECT rect{};         // content coordinates
};

struct CpuViewState {
    HWND hwnd = nullptr;
    HWND tooltip = nullptr;
    HINSTANCE instance = nullptr;
    HFONT font = nullptr;
    HFONT symbolFont = nullptr;
    CpuTopology topology;
    std::wstring processorName;

    std::vector<ViewProcessor> processors;
    std::vector<ViewCore> cores;
    std::vector<ViewGroup> groups;
    std::vector<ViewItem> items;
    Metrics metrics;

    int scrollY = 0;
    int wheelRemainder = 0;
    int contentHeight = 0;
    bool scrollBarVisible = false;
    bool layingOut = false;

    int hoverItem = -1;
    int focusItem = -1;
    bool hasFocus = false;
    bool trackingMouse = false;

    std::wstring tooltipText;
    bool tooltipActive = false;

    // Valid only while CreateWindowExW is creating the window.
    bool* creationNCCreateSeen = nullptr;
    bool* creationStateDestroyed = nullptr;
    bool liveCounted = false;
};

CpuViewState* GetState(HWND hwnd) {
    if (hwnd == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<CpuViewState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
}

int CountSelected(const ViewCore& core) {
    int count = 0;
    for (bool checked : core.checked) {
        if (checked) {
            ++count;
        }
    }
    return count;
}

int GroupTotal(const CpuViewState* state, const ViewGroup& group) {
    int total = 0;
    for (int coreIndex : group.cores) {
        total += static_cast<int>(state->cores[static_cast<size_t>(coreIndex)].threads.size());
    }
    return total;
}

int GroupSelected(const CpuViewState* state, const ViewGroup& group) {
    int selected = 0;
    for (int coreIndex : group.cores) {
        selected += CountSelected(state->cores[static_cast<size_t>(coreIndex)]);
    }
    return selected;
}

bool GroupMatchesParity(const CpuViewState* state, const ViewGroup& group, int parity) {
    for (int coreIndex : group.cores) {
        const ViewCore& core = state->cores[static_cast<size_t>(coreIndex)];
        for (size_t t = 0; t < core.threads.size(); ++t) {
            const bool wanted = (static_cast<int>(t % 2) == parity);
            if (core.checked[t] != wanted) {
                return false;
            }
        }
    }
    return true;
}

CheckVisual GroupVisual(const CpuViewState* state, const ViewGroup& group) {
    const int total = GroupTotal(state, group);
    const int selected = GroupSelected(state, group);
    if (selected == 0) {
        return CheckVisual::Unchecked;
    }
    if (total > 0 && selected == total) {
        return CheckVisual::Checked;
    }
    if (group.supportsCycle) {
        if (GroupMatchesParity(state, group, 0)) {
            return CheckVisual::Odd;
        }
        if (GroupMatchesParity(state, group, 1)) {
            return CheckVisual::Even;
        }
    }
    return CheckVisual::Mixed;
}

int ProcessorTotal(const CpuViewState* state, const ViewProcessor& processor) {
    int total = 0;
    for (int groupIndex : processor.groups) {
        total += GroupTotal(state, state->groups[static_cast<size_t>(groupIndex)]);
    }
    return total;
}

int ProcessorSelected(const CpuViewState* state, const ViewProcessor& processor) {
    int selected = 0;
    for (int groupIndex : processor.groups) {
        selected += GroupSelected(state, state->groups[static_cast<size_t>(groupIndex)]);
    }
    return selected;
}

CheckVisual ProcessorVisual(const CpuViewState* state, const ViewProcessor& processor) {
    const int total = ProcessorTotal(state, processor);
    const int selected = ProcessorSelected(state, processor);
    if (selected == 0) {
        return CheckVisual::Unchecked;
    }
    if (total > 0 && selected == total) {
        return CheckVisual::Checked;
    }
    return CheckVisual::Mixed;
}

std::wstring ThreadName(size_t threadIndex) {
    return L"T" + std::to_wstring(threadIndex + 1);
}

const wchar_t* GroupDisplayName(bool efficiency) {
    return efficiency ? L"Энергоэффективные ядра (E)" : L"Производительные ядра (P)";
}

const wchar_t* GroupShortName(bool efficiency) {
    return efficiency ? L"энергоэффективное" : L"производительное";
}

bool IsHovered(const CpuViewState* state, int itemIndex) {
    return itemIndex >= 0 && itemIndex == state->hoverItem;
}

bool IsFocused(const CpuViewState* state, int itemIndex) {
    return state->hasFocus && itemIndex >= 0 && itemIndex == state->focusItem;
}

void DrawCheckBox(HDC dc, const RECT& box, CheckVisual visual, bool hot, HFONT symbolFont, int dpi) {
    const COLORREF fillColor = hot ? kHoverColor : GetSysColor(COLOR_WINDOW);
    HBRUSH fill = CreateSolidBrush(fillColor);
    HPEN border = CreatePen(PS_SOLID, 1, RGB(96, 96, 96));
    HGDIOBJ oldBrush = SelectObject(dc, fill);
    HGDIOBJ oldPen = SelectObject(dc, border);
    RoundRect(dc, box.left, box.top, box.right, box.bottom, ScaleMetric(3, dpi), ScaleMetric(3, dpi));
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(border);
    DeleteObject(fill);

    const int width = box.right - box.left;
    const int height = box.bottom - box.top;
    if (width <= 0 || height <= 0) {
        return;
    }

    if (visual == CheckVisual::Checked) {
        HPEN checkPen = CreatePen(PS_SOLID, (std::max)(1, ScaleMetric(2, dpi)), kAccentColor);
        HGDIOBJ old = SelectObject(dc, checkPen);
        const int x0 = box.left + width * 2 / 10;
        const int x1 = box.left + width * 4 / 10;
        const int x2 = box.left + width * 8 / 10;
        const int y0 = box.top + height * 5 / 10;
        const int y1 = box.top + height * 7 / 10;
        const int y2 = box.top + height * 3 / 10;
        MoveToEx(dc, x0, y0, nullptr);
        LineTo(dc, x1, y1);
        LineTo(dc, x2, y2);
        SelectObject(dc, old);
        DeleteObject(checkPen);
    } else if (visual == CheckVisual::Mixed) {
        RECT inner{box.left + width * 3 / 10, box.top + height * 3 / 10, box.right - width * 3 / 10,
                   box.bottom - height * 3 / 10};
        HBRUSH accent = CreateSolidBrush(kAccentColor);
        FillRect(dc, &inner, accent);
        DeleteObject(accent);
    } else if (visual == CheckVisual::Odd || visual == CheckVisual::Even) {
        HFONT font = symbolFont != nullptr ? symbolFont : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        HGDIOBJ oldFont = SelectObject(dc, font);
        const COLORREF oldColor = SetTextColor(dc, kAccentColor);
        const int oldMode = SetBkMode(dc, TRANSPARENT);
        RECT textRect = box;
        const wchar_t* glyph = visual == CheckVisual::Odd ? L"1" : L"2";
        DrawTextW(dc, glyph, -1, &textRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SetBkMode(dc, oldMode);
        SetTextColor(dc, oldColor);
        SelectObject(dc, oldFont);
    }
}

void DrawRow(HDC dc, CpuViewState* state, int itemIndex, const RECT& rowRect, CheckVisual visual) {
    const Metrics& m = state->metrics;
    if (IsHovered(state, itemIndex) || IsFocused(state, itemIndex)) {
        HBRUSH hotBrush = CreateSolidBrush(kHoverColor);
        RECT highlight = rowRect;
        FillRect(dc, &highlight, hotBrush);
        DeleteObject(hotBrush);
    }
    const int boxLeft = rowRect.left + (rowRect.right - rowRect.left - m.boxSize) / 2;
    const int boxTop = rowRect.top + (m.rowH - m.boxSize) / 2;
    RECT box{boxLeft, boxTop, boxLeft + m.boxSize, boxTop + m.boxSize};
    DrawCheckBox(dc, box, visual, IsHovered(state, itemIndex), state->symbolFont, m.dpi);

    if (IsFocused(state, itemIndex)) {
        RECT focus = rowRect;
        InflateRect(&focus, 1, 0);
        DrawFocusRect(dc, &focus);
    }
}

// Processor column: check box that switches the whole physical processor (CPU<N>) plus its
// number, placed to the left of the processor's P/E groups. The processor name and counters are
// shown in the tooltip.
void DrawProcessorHeader(HDC dc, CpuViewState* state, const ViewProcessor& processor) {
    const Metrics& m = state->metrics;
    const bool hot = IsHovered(state, processor.toggleItem);
    if (hot) {
        HBRUSH hotBrush = CreateSolidBrush(kHoverColor);
        FillRect(dc, &processor.labelRect, hotBrush);
        DeleteObject(hotBrush);
    }
    DrawCheckBox(dc, processor.toggleBox, ProcessorVisual(state, processor), hot, state->symbolFont, m.dpi);
    RECT textRect = processor.labelRect;
    DrawTextW(dc, processor.title.c_str(), -1, &textRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (IsFocused(state, processor.toggleItem)) {
        RECT focus{(std::min)(processor.toggleBox.left, processor.labelRect.left) - 1,
                   (std::min)(processor.toggleBox.top, processor.labelRect.top) - 1,
                   (std::max)(processor.toggleBox.right, processor.labelRect.right) + 1,
                   (std::max)(processor.toggleBox.bottom, processor.labelRect.bottom) + 1};
        DrawFocusRect(dc, &focus);
    }
}

void DrawContent(HDC dc, CpuViewState* state) {
    const Metrics& m = state->metrics;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));

    for (const ViewProcessor& processor : state->processors) {
        DrawProcessorHeader(dc, state, processor);

        for (int groupIndex : processor.groups) {
            const ViewGroup& group = state->groups[static_cast<size_t>(groupIndex)];

            // One muted 1 px frame contains the group toggle and all core/thread controls.
            HPEN framePen =
                CreatePen(PS_SOLID, 1, group.efficiency ? kEfficiencyFrameColor : kPerformanceFrameColor);
            HGDIOBJ oldPen = SelectObject(dc, framePen);
            HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
            const int frameRadius = ScaleMetric(5, m.dpi);
            RoundRect(dc, group.frame.left, group.frame.top, group.frame.right, group.frame.bottom, frameRadius * 2,
                      frameRadius * 2);
            SelectObject(dc, oldBrush);
            SelectObject(dc, oldPen);
            DeleteObject(framePen);

            for (int coreIndex : group.cores) {
                ViewCore& core = state->cores[static_cast<size_t>(coreIndex)];

                if (core.threads.size() > 1) {
                    HPEN sepPen = CreatePen(PS_SOLID, 1, kSeparatorColor);
                    HGDIOBJ sepOld = SelectObject(dc, sepPen);
                    for (size_t t = 0; t + 1 < core.threads.size(); ++t) {
                        const int y = core.threadRects[t].bottom + m.sepGap / 2;
                        MoveToEx(dc, core.card.left + m.padX, y, nullptr);
                        LineTo(dc, core.card.right - m.padX, y);
                    }
                    SelectObject(dc, sepOld);
                    DeleteObject(sepPen);
                }

                for (size_t t = 0; t < core.threads.size(); ++t) {
                    DrawRow(dc, state, core.threadItems[t], core.threadRects[t],
                            core.checked[t] ? CheckVisual::Checked : CheckVisual::Unchecked);
                }
            }

            // Group enable/disable checkbox inside the common P/E frame.
            const CheckVisual groupVisual = GroupVisual(state, group);
            DrawCheckBox(dc, group.toggleBox, groupVisual, IsHovered(state, group.toggleItem), state->symbolFont,
                         m.dpi);
            if (IsFocused(state, group.toggleItem)) {
                RECT focus = group.toggleBox;
                InflateRect(&focus, 2, 2);
                DrawFocusRect(dc, &focus);
            }
        }
    }
}

void RecomputeMetrics(CpuViewState* state) {
    Metrics& m = state->metrics;
    m.dpi = WindowDpi(state->hwnd);
    m.padX = ScaleMetric(2, m.dpi);
    m.padY = ScaleMetric(2, m.dpi);
    m.gapText = ScaleMetric(2, m.dpi);
    m.framePad = ScaleMetric(4, m.dpi);
    m.gapX = ScaleMetric(2, m.dpi);
    m.gapY = ScaleMetric(4, m.dpi);
    m.groupGap = ScaleMetric(6, m.dpi);
    m.processorGap = ScaleMetric(8, m.dpi);
    m.contentPadY = ScaleMetric(2, m.dpi);
    m.processorColGap = ScaleMetric(5, m.dpi);
    m.sepGap = ScaleMetric(3, m.dpi);
    m.boxSize = ScaleMetric(12, m.dpi);
    m.toggleGap = ScaleMetric(3, m.dpi);
    m.processorLabelW = ScaleMetric(30, m.dpi);
    m.cardW = (std::max)(m.padX * 2 + m.boxSize, ScaleMetric(24, m.dpi));

    HFONT font = state->font != nullptr ? state->font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    HDC dc = GetDC(state->hwnd);
    if (dc == nullptr) {
        m.rowH = m.boxSize;
        return;
    }
    HGDIOBJ oldFont = SelectObject(dc, font);
    TEXTMETRICW textMetrics{};
    GetTextMetricsW(dc, &textMetrics);
    m.rowH = (std::max)(m.boxSize, static_cast<int>(textMetrics.tmHeight));

    // Tile width is just the centred check box plus small margins: core (P<N>/E<N>) and thread
    // (T<M>) identifiers live in the tooltips, not on the tiles. The processor column is sized
    // for the widest CPU<N> label.
    int maxProcessorLabelWidth = 0;
    for (const ViewProcessor& processor : state->processors) {
        SIZE size{};
        if (GetTextExtentPoint32W(dc, processor.title.c_str(), static_cast<int>(processor.title.size()), &size) !=
            FALSE) {
            maxProcessorLabelWidth = (std::max)(maxProcessorLabelWidth, static_cast<int>(size.cx));
        }
    }
    m.processorLabelW = maxProcessorLabelWidth;

    LOGFONTW logFont{};
    if (GetObjectW(font, sizeof(logFont), &logFont) != 0) {
        logFont.lfHeight = -ScaleMetric(9, m.dpi);
        logFont.lfWeight = FW_SEMIBOLD;
        logFont.lfQuality = ANTIALIASED_QUALITY;
        if (state->symbolFont != nullptr) {
            DeleteObject(state->symbolFont);
        }
        state->symbolFont = CreateFontIndirectW(&logFont);
    }
    SelectObject(dc, oldFont);
    ReleaseDC(state->hwnd, dc);
}

void LayoutContent(CpuViewState* state, int clientWidth) {
    state->items.clear();
    const Metrics& m = state->metrics;
    int y = m.contentPadY;
    bool anyProcessor = false;

    const int processorColW = m.boxSize + m.gapText + m.processorLabelW;
    const int groupBlockExtra = m.boxSize + m.toggleGap;  // group check box + gap before the frame
    const int fixedWidth = processorColW + m.processorColGap + groupBlockExtra + 2 * m.framePad;

    for (size_t pi = 0; pi < state->processors.size(); ++pi) {
        ViewProcessor& processor = state->processors[pi];
        if (processor.groups.empty()) {
            continue;
        }

        // Pass 1: vertical stack of the processor's groups; each group picks its own symmetric
        // column count for the width left after the processor column and the group check box.
        const int groupsTop = y;
        int groupsY = groupsTop;
        int widestBlock = 0;
        std::vector<int> frameWidths(processor.groups.size(), 0);
        for (size_t k = 0; k < processor.groups.size(); ++k) {
            ViewGroup& group = state->groups[static_cast<size_t>(processor.groups[k])];
            const int coreCount = static_cast<int>(group.cores.size());
            if (coreCount == 0) {
                continue;
            }

            int maxThreads = 1;
            for (int coreIndex : group.cores) {
                maxThreads = (std::max)(
                    maxThreads, static_cast<int>(state->cores[static_cast<size_t>(coreIndex)].threads.size()));
            }
            group.cardH = m.padY * 2 + maxThreads * m.rowH + (maxThreads - 1) * m.sepGap;

            int maxCols = 1;
            if (clientWidth > fixedWidth) {
                const int usable = clientWidth - fixedWidth + m.gapX;
                maxCols = (std::max)(1, usable / (m.cardW + m.gapX));
            }
            group.columns = (std::max)(1, CpuViewChooseColumns(coreCount, maxCols));
            group.rows = (coreCount + group.columns - 1) / group.columns;

            const int frameW = 2 * m.framePad + group.columns * m.cardW + (group.columns - 1) * m.gapX;
            const int frameH = 2 * m.framePad + group.rows * group.cardH + (group.rows - 1) * m.gapY;
            group.frame.top = groupsY;
            frameWidths[k] = frameW;
            widestBlock = (std::max)(widestBlock, groupBlockExtra + frameW);
            groupsY = group.frame.top + frameH + m.groupGap;
        }
        const int processorBottom = groupsY - m.groupGap;
        const int processorHeight = (std::max)(m.rowH, processorBottom - groupsTop);

        const int totalW = processorColW + m.processorColGap + widestBlock;
        // Keep the processor checkbox and CPU<N> label close to the left edge instead of
        // centering the whole block. Retain a small margin when there is room for it.
        const int blockX = (std::min)(m.padX, (std::max)(0, clientWidth - totalW));
        const int areaLeft = blockX + processorColW + m.processorColGap;

        // Processor column: check box + CPU<N> directly to the LEFT of all of its groups,
        // vertically centred on the processor's whole P/E block. The groups, with their own
        // check boxes, are centred in the shared area to the right of the processor column.
        processor.toggleBox.left = blockX;
        processor.toggleBox.top = groupsTop + (processorHeight - m.boxSize) / 2;
        processor.toggleBox.right = processor.toggleBox.left + m.boxSize;
        processor.toggleBox.bottom = processor.toggleBox.top + m.boxSize;

        processor.labelRect.left = processor.toggleBox.right + m.gapText;
        processor.labelRect.top = groupsTop + (processorHeight - m.rowH) / 2;
        processor.labelRect.right =
            (std::min)(clientWidth, static_cast<int>(processor.labelRect.left) + m.processorLabelW);
        processor.labelRect.bottom = processor.labelRect.top + m.rowH;

        // Pass 2: items. The processor toggle comes first so it is the first keyboard stop.
        ViewItem processorItem;
        processorItem.kind = ItemKind::ProcessorToggle;
        processorItem.processor = static_cast<int>(pi);
        processorItem.rect = RECT{processor.toggleBox.left, (std::min)(processor.toggleBox.top, processor.labelRect.top),
                                  (std::max)(processor.toggleBox.right, processor.labelRect.right),
                                  (std::max)(processor.toggleBox.bottom, processor.labelRect.bottom)};
        InflateRect(&processorItem.rect, 2, 2);
        state->items.push_back(processorItem);
        processor.toggleItem = static_cast<int>(state->items.size()) - 1;

        for (size_t k = 0; k < processor.groups.size(); ++k) {
            ViewGroup& group = state->groups[static_cast<size_t>(processor.groups[k])];
            const int frameW = frameWidths[k];
            if (frameW <= 0) {
                continue;
            }
            const int blockW = groupBlockExtra + frameW;
            const int blockLeft = areaLeft + (widestBlock - blockW) / 2;
            const int frameH = 2 * m.framePad + group.rows * group.cardH + (group.rows - 1) * m.gapY;

            // The outer frame starts at the group block, so it also encloses the group toggle.
            // The tile area keeps its original position immediately to the right of that toggle.
            group.frame.left = blockLeft;
            group.frame.right = blockLeft + blockW;
            group.frame.bottom = group.frame.top + frameH;
            group.toggleBox.left = group.frame.left + m.framePad;
            group.toggleBox.top = group.frame.top + (frameH - m.boxSize) / 2;
            group.toggleBox.right = group.toggleBox.left + m.boxSize;
            group.toggleBox.bottom = group.toggleBox.top + m.boxSize;

            ViewItem toggleItem;
            toggleItem.kind = ItemKind::GroupToggle;
            toggleItem.processor = static_cast<int>(pi);
            toggleItem.group = processor.groups[k];
            toggleItem.rect = group.toggleBox;
            InflateRect(&toggleItem.rect, 2, 2);
            state->items.push_back(toggleItem);
            group.toggleItem = static_cast<int>(state->items.size()) - 1;

            const int coreCount = static_cast<int>(group.cores.size());
            const int frameInnerW = frameW - 2 * m.framePad;
            const int tileLeft = blockLeft + groupBlockExtra + m.framePad;
            for (int c = 0; c < coreCount; ++c) {
                const int row = c / group.columns;
                const int column = c % group.columns;
                const int rowCores = (std::min)(group.columns, coreCount - row * group.columns);
                const int rowWidth = rowCores * m.cardW + (rowCores - 1) * m.gapX;
                const int rowLeft = tileLeft + (frameInnerW - rowWidth) / 2;

                ViewCore& core = state->cores[static_cast<size_t>(group.cores[static_cast<size_t>(c)])];
                core.card.left = rowLeft + column * (m.cardW + m.gapX);
                core.card.top = group.frame.top + m.framePad + row * (group.cardH + m.gapY);
                core.card.right = core.card.left + m.cardW;
                core.card.bottom = core.card.top + group.cardH;

                core.threadRects.assign(core.threads.size(), RECT{});
                core.threadItems.assign(core.threads.size(), -1);
                int threadTop = core.card.top + m.padY;
                for (size_t t = 0; t < core.threads.size(); ++t) {
                    RECT threadRect{core.card.left + m.padX, threadTop, core.card.right - m.padX,
                                    threadTop + m.rowH};
                    core.threadRects[t] = threadRect;
                    threadTop += m.rowH + m.sepGap;
                }

                // The whole tile is the core tooltip target. Thread rows are added after it, so
                // they take precedence in hit testing; the tile itself never changes selection.
                ViewItem infoItem;
                infoItem.kind = ItemKind::CoreInfo;
                infoItem.processor = static_cast<int>(pi);
                infoItem.group = processor.groups[k];
                infoItem.core = group.cores[static_cast<size_t>(c)];
                infoItem.rect = core.card;
                state->items.push_back(infoItem);
                core.infoItem = static_cast<int>(state->items.size()) - 1;

                for (size_t t = 0; t < core.threads.size(); ++t) {
                    ViewItem threadItem;
                    threadItem.kind = ItemKind::ThreadToggle;
                    threadItem.processor = static_cast<int>(pi);
                    threadItem.group = processor.groups[k];
                    threadItem.core = group.cores[static_cast<size_t>(c)];
                    threadItem.thread = static_cast<int>(t);
                    threadItem.rect = core.threadRects[t];
                    state->items.push_back(threadItem);
                    core.threadItems[t] = static_cast<int>(state->items.size()) - 1;
                }
            }
        }

        y = processorBottom + m.processorGap;
        anyProcessor = true;
    }

    if (anyProcessor) {
        y -= m.processorGap;
    }
    state->contentHeight = y + m.contentPadY;
}

void UpdateLayout(CpuViewState* state) {
    if (state == nullptr || state->hwnd == nullptr || state->layingOut) {
        return;
    }
    state->layingOut = true;
    RecomputeMetrics(state);

    RECT client{};
    GetClientRect(state->hwnd, &client);
    int clientW = client.right - client.left;
    int clientH = client.bottom - client.top;
    if (clientW < 1) {
        clientW = 1;
    }
    if (clientH < 1) {
        clientH = 1;
    }

    LayoutContent(state, clientW);
    bool needScroll = state->contentHeight > clientH;
    if (needScroll != state->scrollBarVisible) {
        state->scrollBarVisible = needScroll;
        ShowScrollBar(state->hwnd, SB_VERT, needScroll ? TRUE : FALSE);
        GetClientRect(state->hwnd, &client);
        clientW = (std::max)(1, static_cast<int>(client.right - client.left));
        clientH = (std::max)(1, static_cast<int>(client.bottom - client.top));
        LayoutContent(state, clientW);
        needScroll = state->contentHeight > clientH;
        if (needScroll != state->scrollBarVisible) {
            state->scrollBarVisible = needScroll;
            ShowScrollBar(state->hwnd, SB_VERT, needScroll ? TRUE : FALSE);
            GetClientRect(state->hwnd, &client);
            clientW = (std::max)(1, static_cast<int>(client.right - client.left));
            clientH = (std::max)(1, static_cast<int>(client.bottom - client.top));
            LayoutContent(state, clientW);
        }
    }

    const int maxScroll = (std::max)(0, state->contentHeight - clientH);
    state->scrollY = std::clamp(state->scrollY, 0, maxScroll);

    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMin = 0;
    info.nMax = (std::max)(0, state->contentHeight - 1);
    info.nPage = static_cast<UINT>(clientH);
    info.nPos = state->scrollY;
    SetScrollInfo(state->hwnd, SB_VERT, &info, TRUE);

    state->layingOut = false;
    InvalidateRect(state->hwnd, nullptr, FALSE);
}

void HideTooltip(CpuViewState* state);

void SetScrollPosition(CpuViewState* state, int position) {
    if (state == nullptr || state->hwnd == nullptr) {
        return;
    }
    RECT client{};
    GetClientRect(state->hwnd, &client);
    const int page = (std::max)(1, static_cast<int>(client.bottom - client.top));
    const int maxScroll = (std::max)(0, state->contentHeight - page);
    position = std::clamp(position, 0, maxScroll);
    if (position == state->scrollY) {
        return;
    }
    state->scrollY = position;
    state->hoverItem = -1;
    KillTimer(state->hwnd, kTooltipTimerId);
    HideTooltip(state);
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_POS;
    info.nPos = position;
    SetScrollInfo(state->hwnd, SB_VERT, &info, TRUE);
    InvalidateRect(state->hwnd, nullptr, FALSE);
}

int HitTestClient(const CpuViewState* state, POINT clientPoint) {
    if (state == nullptr) {
        return -1;
    }
    const POINT contentPoint{clientPoint.x, clientPoint.y + state->scrollY};
    for (int i = static_cast<int>(state->items.size()) - 1; i >= 0; --i) {
        if (PtInRect(&state->items[static_cast<size_t>(i)].rect, contentPoint) != FALSE) {
            return i;
        }
    }
    return -1;
}

void SetGroupAll(CpuViewState* state, ViewGroup& group, bool value) {
    for (int coreIndex : group.cores) {
        ViewCore& core = state->cores[static_cast<size_t>(coreIndex)];
        std::fill(core.checked.begin(), core.checked.end(), value);
    }
}

void SetGroupParity(CpuViewState* state, ViewGroup& group, int parity) {
    for (int coreIndex : group.cores) {
        ViewCore& core = state->cores[static_cast<size_t>(coreIndex)];
        for (size_t t = 0; t < core.checked.size(); ++t) {
            core.checked[t] = (static_cast<int>(t % 2) == parity);
        }
    }
}

void ToggleGroup(CpuViewState* state, ViewGroup& group) {
    if (!group.supportsCycle) {
        const bool all = GroupSelected(state, group) == GroupTotal(state, group);
        SetGroupAll(state, group, !all);
        return;
    }
    const CheckVisual visual = GroupVisual(state, group);
    if (visual == CheckVisual::Checked) {
        SetGroupParity(state, group, 0);  // Only odd threads in each pair (first thread).
    } else if (visual == CheckVisual::Odd) {
        SetGroupParity(state, group, 1);  // Only even threads in each pair (second thread).
    } else if (visual == CheckVisual::Even) {
        SetGroupAll(state, group, false);
    } else {
        SetGroupAll(state, group, true);
    }
}

void SetProcessorAll(CpuViewState* state, const ViewProcessor& processor, bool value) {
    for (int groupIndex : processor.groups) {
        SetGroupAll(state, state->groups[static_cast<size_t>(groupIndex)], value);
    }
}

// Returns true when the selection changed. Core tile labels are hover-only (tooltips).
bool ToggleItem(CpuViewState* state, int itemIndex) {
    if (state == nullptr || itemIndex < 0 || itemIndex >= static_cast<int>(state->items.size())) {
        return false;
    }
    const ViewItem& item = state->items[static_cast<size_t>(itemIndex)];
    if (item.kind == ItemKind::ProcessorToggle) {
        if (item.processor >= 0 && item.processor < static_cast<int>(state->processors.size())) {
            const ViewProcessor& processor = state->processors[static_cast<size_t>(item.processor)];
            // A fully enabled processor turns off; any other state (partial or off) enables all
            // threads of the processor.
            SetProcessorAll(state, processor, ProcessorVisual(state, processor) != CheckVisual::Checked);
            return true;
        }
        return false;
    }
    if (item.kind == ItemKind::GroupToggle) {
        if (item.group >= 0 && item.group < static_cast<int>(state->groups.size())) {
            ToggleGroup(state, state->groups[static_cast<size_t>(item.group)]);
            return true;
        }
        return false;
    }
    if (item.kind == ItemKind::ThreadToggle) {
        if (item.core >= 0 && item.core < static_cast<int>(state->cores.size())) {
            ViewCore& core = state->cores[static_cast<size_t>(item.core)];
            if (item.thread >= 0 && item.thread < static_cast<int>(core.checked.size())) {
                core.checked[static_cast<size_t>(item.thread)] =
                    !core.checked[static_cast<size_t>(item.thread)];
                return true;
            }
        }
    }
    return false;
}

void AddCoreTooltip(const CpuViewState* state, const ViewCore& core, std::wstring& text) {
    const ViewGroup& group = state->groups[static_cast<size_t>(core.groupIndex)];
    // Localize only static fragments. core.title and the registry-provided processor name are
    // dynamic values and must be copied verbatim, even if they contain a Russian UI phrase.
    text += LocalizeText(L"Ядро ");
    text += core.title;
    text += L" (";
    text += LocalizeText(GroupShortName(group.efficiency));
    text += L"), CPU";
    text += std::to_wstring(core.processorNumber);
    text += L"\r\n";
    if (!state->processorName.empty()) {
        text += LocalizeText(L"Процессор: ");
        text += state->processorName;
        text += L"\r\n";
    }
    text += LocalizeText(L"Потоки: ");
    for (size_t t = 0; t < core.threads.size(); ++t) {
        if (t > 0) {
            text += L", ";
        }
        text += ThreadName(t);
    }
    text += LocalizeText(L"\r\nВключено потоков: ");
    text += std::to_wstring(CountSelected(core));
    text += LocalizeText(L" из ");
    text += std::to_wstring(core.threads.size());
}

std::wstring BuildTooltip(const CpuViewState* state, int itemIndex) {
    if (state == nullptr || itemIndex < 0 || itemIndex >= static_cast<int>(state->items.size())) {
        return std::wstring();
    }
    const ViewItem& item = state->items[static_cast<size_t>(itemIndex)];
    std::wstring text;

    if (item.kind == ItemKind::ProcessorToggle) {
        if (item.processor < 0 || item.processor >= static_cast<int>(state->processors.size())) {
            return std::wstring();
        }
        const ViewProcessor& processor = state->processors[static_cast<size_t>(item.processor)];
        const int selected = ProcessorSelected(state, processor);
        const int total = ProcessorTotal(state, processor);
        text = LocalizeText(L"Процессор ");
        text += processor.title;
        if (!state->processorName.empty()) {
            text += L"\r\n";
            text += state->processorName;
        }
        text += L"\r\n";
        if (selected == 0) {
            text += LocalizeText(L"Все потоки выключены");
        } else if (selected == total) {
            text += LocalizeText(L"Включены все потоки");
        } else {
            text += LocalizeText(L"Включена часть потоков");
        }
        text += L" (";
        text += std::to_wstring(selected);
        text += LocalizeText(L" из ");
        text += std::to_wstring(total);
        text += LocalizeText(L")\r\nЩелчок: включить или выключить все потоки процессора");
        return text;
    }

    if (item.kind == ItemKind::GroupToggle) {
        if (item.group < 0 || item.group >= static_cast<int>(state->groups.size())) {
            return std::wstring();
        }
        const ViewGroup& group = state->groups[static_cast<size_t>(item.group)];
        const int selected = GroupSelected(state, group);
        const int total = GroupTotal(state, group);
        text = LocalizeText(GroupDisplayName(group.efficiency));
        if (item.processor >= 0 && item.processor < static_cast<int>(state->processors.size())) {
            text += L" · ";
            text += state->processors[static_cast<size_t>(item.processor)].title;
        }
        text += L"\r\n";
        if (selected == 0) {
            text += LocalizeText(L"Все потоки выключены");
        } else if (selected == total) {
            text += LocalizeText(L"Включены все потоки");
        } else {
            const CheckVisual visual = GroupVisual(state, group);
            if (visual == CheckVisual::Odd) {
                text += LocalizeText(L"Включены только нечётные потоки в парах");
            } else if (visual == CheckVisual::Even) {
                text += LocalizeText(L"Включены только чётные потоки в парах");
            } else {
                text += LocalizeText(L"Включена часть потоков");
            }
        }
        text += L" (";
        text += std::to_wstring(selected);
        text += LocalizeText(L" из ");
        text += std::to_wstring(total);
        text += L")\r\n";
        if (group.supportsCycle) {
            text += LocalizeText(L"Щелчок: все включены → только нечётные в паре → только чётные в паре → все выключены");
        } else {
            text += LocalizeText(L"Щелчок: включить или выключить все потоки");
        }
        return text;
    }

    if (item.core < 0 || item.core >= static_cast<int>(state->cores.size())) {
        return std::wstring();
    }
    const ViewCore& core = state->cores[static_cast<size_t>(item.core)];

    if (item.kind == ItemKind::CoreInfo) {
        AddCoreTooltip(state, core, text);
        return text;
    }

    if (item.thread >= 0 && item.thread < static_cast<int>(core.threads.size())) {
        const LogicalCpu& cpu = core.threads[static_cast<size_t>(item.thread)];
        text = L"CPU";
        text += std::to_wstring(core.processorNumber);
        text += L" · ";
        text += core.title;
        text += L" · ";
        text += ThreadName(static_cast<size_t>(item.thread));
        text += LocalizeText(L"\r\nЛогический процессор: ");
        text += std::to_wstring(cpu.globalIndex);
        text += L"\r\n";
        AddCoreTooltip(state, core, text);
        text += LocalizeText(L"\r\nЩелчок: включить или выключить поток");
    }
    return text;
}

void HideTooltip(CpuViewState* state) {
    if (state == nullptr || state->tooltip == nullptr) {
        return;
    }
    TOOLINFOW toolInfo{};
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    toolInfo.hwnd = state->hwnd;
    toolInfo.uId = 1;
    if (state->tooltipActive) {
        LocalizedSendMessage(state->tooltip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&toolInfo));
        state->tooltipActive = false;
    }
}

// The view paints its own background so the CPU section blends with the property page. Themed
// property sheets paint pages white even though the dialog reports the classic button-face brush
// for WM_CTLCOLORDLG, so sample the already painted page background and use the dialog brush only
// as a fallback.
COLORREF DialogBackgroundColor(HWND hwnd) {
    const HWND parent = GetParent(hwnd);
    if (parent != nullptr) {
        HDC pageDc = GetDC(parent);
        if (pageDc != nullptr) {
            const COLORREF sampled = GetPixel(pageDc, 2, 2);
            ReleaseDC(parent, pageDc);
            if (sampled != CLR_INVALID) {
                return sampled;
            }
        }
        HDC dc = GetDC(hwnd);
        if (dc != nullptr) {
            HBRUSH brush = reinterpret_cast<HBRUSH>(
                LocalizedSendMessage(parent, WM_CTLCOLORDLG, reinterpret_cast<WPARAM>(dc), reinterpret_cast<LPARAM>(parent)));
            ReleaseDC(hwnd, dc);
            if (brush != nullptr) {
                LOGBRUSH logBrush{};
                if (GetObjectW(brush, sizeof(logBrush), &logBrush) != 0 && logBrush.lbStyle == BS_SOLID) {
                    return logBrush.lbColor;
                }
            }
        }
    }
    return GetSysColor(COLOR_WINDOW);
}

void ShowTooltip(CpuViewState* state) {
    if (state == nullptr || state->tooltip == nullptr || state->hoverItem < 0) {
        return;
    }
    state->tooltipText = BuildTooltip(state, state->hoverItem);
    if (state->tooltipText.empty()) {
        HideTooltip(state);
        return;
    }

    TOOLINFOW toolInfo{};
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    toolInfo.hwnd = state->hwnd;
    toolInfo.uId = 1;
    toolInfo.lpszText = state->tooltipText.data();
    // BuildTooltip already localized the static fragments; do not translate dynamic values again.
    ::SendMessageW(state->tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&toolInfo));

    POINT cursor{};
    GetCursorPos(&cursor);
    const int offsetX = ScaleMetric(14, state->metrics.dpi);
    const int offsetY = ScaleMetric(18, state->metrics.dpi);
    const LPARAM position = MAKELPARAM(cursor.x + offsetX, cursor.y + offsetY);
    LocalizedSendMessage(state->tooltip, TTM_TRACKPOSITION, 0, position);
    LocalizedSendMessage(state->tooltip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&toolInfo));
    state->tooltipActive = true;
}

void CreateTooltip(CpuViewState* state) {
    state->tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
                                     WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
                                     CW_USEDEFAULT, CW_USEDEFAULT, state->hwnd, nullptr, state->instance, nullptr);
    if (state->tooltip == nullptr) {
        return;
    }
    TOOLINFOW toolInfo{};
    toolInfo.cbSize = sizeof(toolInfo);
    toolInfo.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    toolInfo.hwnd = state->hwnd;
    toolInfo.uId = 1;
    toolInfo.lpszText = const_cast<wchar_t*>(L"");
    ::SendMessageW(state->tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&toolInfo));
    LocalizedSendMessage(state->tooltip, TTM_SETMAXTIPWIDTH, 0, 340);
}

void RestartHoverTimer(CpuViewState* state) {
    KillTimer(state->hwnd, kTooltipTimerId);
    HideTooltip(state);
    if (state->hoverItem >= 0) {
        SetTimer(state->hwnd, kTooltipTimerId, kTooltipDelayMs, nullptr);
    }
}

void EnsureItemVisible(CpuViewState* state, int itemIndex) {
    if (state == nullptr || itemIndex < 0 || itemIndex >= static_cast<int>(state->items.size())) {
        return;
    }
    RECT client{};
    GetClientRect(state->hwnd, &client);
    const int page = (std::max)(1, static_cast<int>(client.bottom - client.top));
    const RECT& rect = state->items[static_cast<size_t>(itemIndex)].rect;
    if (rect.top < state->scrollY) {
        SetScrollPosition(state, rect.top - ScaleMetric(2, state->metrics.dpi));
    } else if (rect.bottom > state->scrollY + page) {
        SetScrollPosition(state, rect.bottom - page + ScaleMetric(2, state->metrics.dpi));
    }
}

// Only the group toggles and thread check boxes accept keyboard focus; core headers are
// hover-only tooltip targets.
bool IsFocusableItem(const CpuViewState* state, int index) {
    return state != nullptr && index >= 0 && index < static_cast<int>(state->items.size()) &&
           state->items[static_cast<size_t>(index)].kind != ItemKind::CoreInfo;
}

int FirstFocusableItem(const CpuViewState* state) {
    if (state != nullptr) {
        for (int i = 0; i < static_cast<int>(state->items.size()); ++i) {
            if (IsFocusableItem(state, i)) {
                return i;
            }
        }
    }
    return -1;
}

void MoveFocus(CpuViewState* state, int virtualKey) {
    if (state == nullptr || state->items.empty()) {
        return;
    }
    int current = state->focusItem;
    if (!IsFocusableItem(state, current)) {
        current = FirstFocusableItem(state);
        state->focusItem = current;
        if (current < 0) {
            return;
        }
        EnsureItemVisible(state, current);
        InvalidateRect(state->hwnd, nullptr, FALSE);
        return;
    }

    const RECT& currentRect = state->items[static_cast<size_t>(current)].rect;
    const int currentX = (currentRect.left + currentRect.right) / 2;
    const int currentY = (currentRect.top + currentRect.bottom) / 2;
    int best = -1;
    long long bestScore = 0;

    for (int i = 0; i < static_cast<int>(state->items.size()); ++i) {
        if (i == current || !IsFocusableItem(state, i)) {
            continue;
        }
        const RECT& rect = state->items[static_cast<size_t>(i)].rect;
        const int x = (rect.left + rect.right) / 2;
        const int y = (rect.top + rect.bottom) / 2;
        long long primary = 0;
        long long secondary = 0;
        if (virtualKey == VK_LEFT) {
            if (x >= currentX) {
                continue;
            }
            primary = currentX - x;
            secondary = std::abs(y - currentY);
        } else if (virtualKey == VK_RIGHT) {
            if (x <= currentX) {
                continue;
            }
            primary = x - currentX;
            secondary = std::abs(y - currentY);
        } else if (virtualKey == VK_UP) {
            if (y >= currentY) {
                continue;
            }
            primary = currentY - y;
            secondary = std::abs(x - currentX);
        } else if (virtualKey == VK_DOWN) {
            if (y <= currentY) {
                continue;
            }
            primary = y - currentY;
            secondary = std::abs(x - currentX);
        } else {
            continue;
        }
        const long long score = primary * 10000 + secondary;
        if (best < 0 || score < bestScore) {
            best = i;
            bestScore = score;
        }
    }
    if (best >= 0) {
        state->focusItem = best;
        EnsureItemVisible(state, best);
        InvalidateRect(state->hwnd, nullptr, FALSE);
    }
}

void NotifySelectionChanged(CpuViewState* state) {
    if (state == nullptr || state->hwnd == nullptr) {
        return;
    }
    InvalidateRect(state->hwnd, nullptr, FALSE);
    if (state->hoverItem >= 0) {
        RestartHoverTimer(state);
    }
    const HWND parent = GetParent(state->hwnd);
    if (parent != nullptr) {
        LocalizedSendMessage(parent, WM_COMMAND,
                     MAKEWPARAM(GetDlgCtrlID(state->hwnd), kCpuViewSelectionChanged),
                     reinterpret_cast<LPARAM>(state->hwnd));
    }
}

void OnMouseMove(CpuViewState* state, int x, int y) {
    if (!state->trackingMouse) {
        TRACKMOUSEEVENT event{};
        event.cbSize = sizeof(event);
        event.dwFlags = TME_LEAVE;
        event.hwndTrack = state->hwnd;
        TrackMouseEvent(&event);
        state->trackingMouse = true;
    }
    const int hit = HitTestClient(state, POINT{x, y});
    if (hit != state->hoverItem) {
        state->hoverItem = hit;
        RestartHoverTimer(state);
        InvalidateRect(state->hwnd, nullptr, FALSE);
    } else if (state->tooltipActive && hit >= 0) {
        POINT cursor{};
        GetCursorPos(&cursor);
        const int offsetX = ScaleMetric(14, state->metrics.dpi);
        const int offsetY = ScaleMetric(18, state->metrics.dpi);
        LocalizedSendMessage(state->tooltip, TTM_TRACKPOSITION, 0, MAKELPARAM(cursor.x + offsetX, cursor.y + offsetY));
    }
}

struct CpuViewCreateParams {
    CpuViewState* state;
    bool* nccreateSeen;
    bool* stateDestroyed;
};

LRESULT CALLBACK CpuViewWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        const auto* params = create != nullptr ? static_cast<const CpuViewCreateParams*>(create->lpCreateParams) : nullptr;
        if (params == nullptr || params->state == nullptr || params->nccreateSeen == nullptr ||
            params->stateDestroyed == nullptr) {
            return FALSE;
        }
        *params->nccreateSeen = true;
        params->state->creationNCCreateSeen = params->nccreateSeen;
        params->state->creationStateDestroyed = params->stateDestroyed;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(params->state));
        return TRUE;
    }

    CpuViewState* state = GetState(hwnd);
    switch (message) {
        case WM_CREATE: {
            if (state == nullptr) {
                return -1;
            }
            state->hwnd = hwnd;
            CreateTooltip(state);
            state->scrollBarVisible = false;
            ShowScrollBar(hwnd, SB_VERT, FALSE);
            UpdateLayout(state);
            return 0;
        }
        case WM_SIZE: {
            if (state != nullptr) {
                UpdateLayout(state);
            }
            return 0;
        }
        case WM_SETFONT: {
            if (state != nullptr) {
                state->font = reinterpret_cast<HFONT>(wParam);
                UpdateLayout(state);
            }
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            if (state == nullptr) {
                break;
            }
            PAINTSTRUCT paint{};
            HDC dc = BeginPaint(hwnd, &paint);
            RECT client{};
            GetClientRect(hwnd, &client);
            const int width = client.right - client.left;
            const int height = client.bottom - client.top;
            if (width > 0 && height > 0 && dc != nullptr) {
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
                if (mem != nullptr && bitmap != nullptr) {
                    HGDIOBJ oldBitmap = SelectObject(mem, bitmap);
                    const COLORREF backgroundColor = DialogBackgroundColor(hwnd);
                    HBRUSH background = CreateSolidBrush(backgroundColor);
                    FillRect(mem, &client, background);
                    DeleteObject(background);

                    HFONT font =
                        state->font != nullptr ? state->font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
                    HGDIOBJ oldFont = SelectObject(mem, font);
                    POINT oldOrigin{};
                    SetViewportOrgEx(mem, 0, -state->scrollY, &oldOrigin);
                    DrawContent(mem, state);
                    SetViewportOrgEx(mem, oldOrigin.x, oldOrigin.y, nullptr);
                    SelectObject(mem, oldFont);
                    BitBlt(dc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
                    SelectObject(mem, oldBitmap);
                    DeleteObject(bitmap);
                    DeleteDC(mem);
                } else {
                    if (bitmap != nullptr) {
                        DeleteObject(bitmap);
                    }
                    if (mem != nullptr) {
                        DeleteDC(mem);
                    }
                }
            }
            EndPaint(hwnd, &paint);
            return 0;
        }
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            if (state == nullptr) {
                break;
            }
            SetFocus(hwnd);
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int hit = HitTestClient(state, point);
            if (hit >= 0) {
                if (IsFocusableItem(state, hit)) {
                    state->focusItem = hit;
                }
                if (ToggleItem(state, hit)) {
                    NotifySelectionChanged(state);
                } else {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            } else {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            return 0;
        case WM_MOUSEMOVE: {
            if (state != nullptr) {
                OnMouseMove(state, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            if (state != nullptr) {
                state->trackingMouse = false;
                state->hoverItem = -1;
                KillTimer(hwnd, kTooltipTimerId);
                HideTooltip(state);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_TIMER: {
            if (state != nullptr && wParam == kTooltipTimerId) {
                KillTimer(hwnd, kTooltipTimerId);
                ShowTooltip(state);
                return 0;
            }
            break;
        }
        case WM_VSCROLL: {
            if (state == nullptr) {
                break;
            }
            SCROLLINFO info{};
            info.cbSize = sizeof(info);
            info.fMask = SIF_ALL;
            GetScrollInfo(hwnd, SB_VERT, &info);
            int position = state->scrollY;
            switch (LOWORD(wParam)) {
                case SB_LINEUP:
                    position -= state->metrics.rowH;
                    break;
                case SB_LINEDOWN:
                    position += state->metrics.rowH;
                    break;
                case SB_PAGEUP:
                    position -= static_cast<int>(info.nPage);
                    break;
                case SB_PAGEDOWN:
                    position += static_cast<int>(info.nPage);
                    break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    position = info.nTrackPos;
                    break;
                case SB_TOP:
                    position = 0;
                    break;
                case SB_BOTTOM:
                    position = state->contentHeight;
                    break;
                default:
                    return 0;
            }
            SetScrollPosition(state, position);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (state == nullptr) {
                break;
            }
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (delta == 0) {
                return 0;
            }
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            if (lines == 0) {
                return 0;
            }
            state->wheelRemainder += delta;
            const int notches = state->wheelRemainder / WHEEL_DELTA;
            state->wheelRemainder %= WHEEL_DELTA;
            if (notches == 0) {
                return 0;
            }
            RECT client{};
            GetClientRect(hwnd, &client);
            int step = 0;
            if (lines == WHEEL_PAGESCROLL) {
                step = client.bottom - client.top;
            } else {
                step = state->metrics.rowH * static_cast<int>(lines);
            }
            SetScrollPosition(state, state->scrollY - notches * step);
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_SETFOCUS: {
            if (state != nullptr) {
                state->hasFocus = true;
                if (!IsFocusableItem(state, state->focusItem)) {
                    state->focusItem = FirstFocusableItem(state);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_KILLFOCUS: {
            if (state != nullptr) {
                state->hasFocus = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (state == nullptr) {
                break;
            }
            if (wParam == VK_SPACE || wParam == VK_RETURN) {
                if (IsFocusableItem(state, state->focusItem) && ToggleItem(state, state->focusItem)) {
                    NotifySelectionChanged(state);
                }
                return 0;
            }
            if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
                MoveFocus(state, static_cast<int>(wParam));
                return 0;
            }
            break;
        }
        case WM_CHAR: {
            if (wParam == L' ') {
                return 0;
            }
            break;
        }
        case WM_DESTROY: {
            if (state != nullptr) {
                KillTimer(hwnd, kTooltipTimerId);
                if (state->tooltip != nullptr) {
                    DestroyWindow(state->tooltip);
                    state->tooltip = nullptr;
                }
            }
            return 0;
        }
        case WM_NCDESTROY: {
            if (state != nullptr && state->creationStateDestroyed != nullptr) {
                *state->creationStateDestroyed = true;
            }
            const LRESULT result = DefWindowProcW(hwnd, message, wParam, lParam);
            if (state != nullptr) {
                if (state->symbolFont != nullptr) {
                    DeleteObject(state->symbolFont);
                }
                if (state->liveCounted) {
                    state->liveCounted = false;
                    ReleaseLiveCpuView();
                }
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
                delete state;
            }
            return result;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

bool InitializeState(CpuViewState* state, const CpuTopology& topology, const AffinitySelection& initialSelection) {
    state->topology = topology;
    state->cores.reserve(topology.cores.size());
    std::map<uint32_t, int> stateIndexBySource;
    for (const CpuCore& source : topology.cores) {
        ViewCore core;
        core.sourceIndex = source.index;
        core.efficiencyClass = source.efficiencyClass;
        core.threads = source.threads;
        core.checked.assign(source.threads.size(), false);
        stateIndexBySource[source.index] = static_cast<int>(state->cores.size());
        state->cores.push_back(std::move(core));
    }

    const bool defaultAll = initialSelection.empty();
    const AffinitySelection selected = topology.Intersect(initialSelection);
    for (ViewCore& core : state->cores) {
        for (size_t t = 0; t < core.threads.size(); ++t) {
            if (defaultAll) {
                core.checked[t] = true;
                continue;
            }
            const LogicalCpu& cpu = core.threads[t];
            for (const GroupMask& part : selected) {
                if (part.group == cpu.group && (part.mask & (1ull << cpu.indexInGroup)) != 0) {
                    core.checked[t] = true;
                    break;
                }
            }
        }
    }

    // Physical processors (CPU<N>) come first; inside each processor the cores are split into
    // performance (P<N>) and efficiency (E<N>) groups, and threads inside a core are T<M>.
    const std::vector<CpuProcessorGroup> processorGroups = GroupCoresByProcessor(topology);
    for (const CpuProcessorGroup& sourceProcessor : processorGroups) {
        ViewProcessor processor;
        processor.processorIndex = sourceProcessor.processorIndex;
        processor.number = static_cast<int>(sourceProcessor.processorIndex);
        processor.title = L"CPU" + std::to_wstring(processor.number);
        const int stateProcessor = static_cast<int>(state->processors.size());

        for (const CpuCoreGroup& sourceGroup : sourceProcessor.groups) {
            ViewGroup group;
            group.processor = stateProcessor;
            group.efficiency = sourceGroup.efficiency;
            for (uint32_t sourceCoreIndex : sourceGroup.coreIndices) {
                const auto it = stateIndexBySource.find(sourceCoreIndex);
                if (it != stateIndexBySource.end()) {
                    group.cores.push_back(it->second);
                }
            }
            if (group.cores.empty()) {
                continue;
            }
            // The group toggle cycles through SMT states only for a group of multithreaded
            // performance cores; single-threaded and efficiency cores just toggle all threads.
            if (!group.efficiency) {
                group.supportsCycle = std::all_of(group.cores.begin(), group.cores.end(), [state](int coreIndex) {
                    return state->cores[static_cast<size_t>(coreIndex)].threads.size() > 1;
                });
            }
            const int groupIndex = static_cast<int>(state->groups.size());
            int localNumber = 0;
            for (int coreIndex : group.cores) {
                ViewCore& core = state->cores[static_cast<size_t>(coreIndex)];
                core.groupIndex = groupIndex;
                core.processorNumber = processor.number;
                core.title = (group.efficiency ? L"E" : L"P") + std::to_wstring(++localNumber);
            }
            processor.groups.push_back(groupIndex);
            state->groups.push_back(std::move(group));
        }
        if (!processor.groups.empty()) {
            state->processors.push_back(std::move(processor));
        }
    }
    state->processorName = ReadProcessorName();
    return true;
}

std::wstring ClassNameForInstance(HINSTANCE instance) {
    wchar_t buffer[64]{};
    swprintf_s(buffer, L"DeviceAffinityCpuView_%p", static_cast<void*>(instance));
    return std::wstring(buffer);
}

bool EnsureWindowClass(HINSTANCE instance, const std::wstring& className) {
    AcquireSRWLockExclusive(&g_cpuViewClassLock);
    if (g_readyCpuViewClasses.find(instance) != g_readyCpuViewClasses.end()) {
        ReleaseSRWLockExclusive(&g_cpuViewClassLock);
        return true;
    }

    // A previous module instance may have left a class with the same name. It is safe to replace
    // it only when this module has no live view using the class; live views are reservation-counted
    // before CreateWindowExW, and cleanup takes the same lock.
    if (ReadLiveCpuViewCount() == 0 && UnregisterClassW(className.c_str(), instance) == FALSE) {
        const DWORD error = GetLastError();
        if (error != ERROR_CLASS_DOES_NOT_EXIST) {
            ReleaseSRWLockExclusive(&g_cpuViewClassLock);
            return false;
        }
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = CpuViewWndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = className.c_str();
    const bool registered = RegisterClassExW(&windowClass) != 0;
    if (registered) {
        g_readyCpuViewClasses.insert(instance);
    }
    ReleaseSRWLockExclusive(&g_cpuViewClassLock);
    return registered;
}

#ifndef NDEBUG
const ViewItem* FindItemByKind(const CpuViewState* state, CpuViewItemKind kind, uint32_t coreIndex,
                               uint8_t threadIndex, RECT* outRect) {
    if (state == nullptr || outRect == nullptr) {
        return nullptr;
    }
    // For processor and group toggles coreIndex selects the physical processor (CpuCore::
    // processorIndex, that is CPU<N>); threadIndex is ignored.
    if (kind == CpuViewItemKind::ProcessorToggle) {
        for (const ViewProcessor& processor : state->processors) {
            if (processor.processorIndex != coreIndex) {
                continue;
            }
            if (processor.toggleItem < 0 || processor.toggleItem >= static_cast<int>(state->items.size())) {
                return nullptr;
            }
            *outRect = state->items[static_cast<size_t>(processor.toggleItem)].rect;
            return &state->items[static_cast<size_t>(processor.toggleItem)];
        }
        return nullptr;
    }
    if (kind == CpuViewItemKind::PerformanceGroupToggle || kind == CpuViewItemKind::EfficiencyGroupToggle) {
        const bool efficiency = kind == CpuViewItemKind::EfficiencyGroupToggle;
        for (const ViewGroup& group : state->groups) {
            if (group.efficiency != efficiency || group.toggleItem < 0 ||
                group.toggleItem >= static_cast<int>(state->items.size())) {
                continue;
            }
            if (group.processor < 0 || group.processor >= static_cast<int>(state->processors.size()) ||
                state->processors[static_cast<size_t>(group.processor)].processorIndex != coreIndex) {
                continue;
            }
            *outRect = state->items[static_cast<size_t>(group.toggleItem)].rect;
            return &state->items[static_cast<size_t>(group.toggleItem)];
        }
        return nullptr;
    }

    for (const ViewCore& core : state->cores) {
        if (core.sourceIndex != coreIndex) {
            continue;
        }
        if (kind == CpuViewItemKind::CoreInfo) {
            if (core.infoItem < 0 || core.infoItem >= static_cast<int>(state->items.size())) {
                return nullptr;
            }
            *outRect = state->items[static_cast<size_t>(core.infoItem)].rect;
            return &state->items[static_cast<size_t>(core.infoItem)];
        }
        if (kind == CpuViewItemKind::ThreadToggle) {
            if (threadIndex >= core.threadItems.size()) {
                return nullptr;
            }
            const int itemIndex = core.threadItems[threadIndex];
            if (itemIndex < 0 || itemIndex >= static_cast<int>(state->items.size())) {
                return nullptr;
            }
            *outRect = state->items[static_cast<size_t>(itemIndex)].rect;
            return &state->items[static_cast<size_t>(itemIndex)];
        }
    }
    return nullptr;
}
#endif  // NDEBUG

}  // namespace

LONG GetCpuViewLiveCount() {
    return ReadLiveCpuViewCount();
}

void CleanupCpuViewClasses(HINSTANCE instance) {
    AcquireSRWLockExclusive(&g_cpuViewClassLock);
    if (ReadLiveCpuViewCount() == 0) {
        for (auto it = g_readyCpuViewClasses.begin(); it != g_readyCpuViewClasses.end();) {
            if (instance != nullptr && *it != instance) {
                ++it;
                continue;
            }
            const std::wstring className = ClassNameForInstance(*it);
            if (UnregisterClassW(className.c_str(), *it) != FALSE || GetLastError() == ERROR_CLASS_DOES_NOT_EXIST) {
                it = g_readyCpuViewClasses.erase(it);
            } else {
                ++it;
            }
        }
    }
    ReleaseSRWLockExclusive(&g_cpuViewClassLock);
}

HWND CreateCpuView(HWND parent, HINSTANCE instance, int controlId, HFONT font, const RECT& rect,
                   const CpuTopology& topology, const AffinitySelection& initialSelection) {
    const std::wstring className = ClassNameForInstance(instance);

    // Reserve the DLL/lifetime reference before publishing the class or creating the window. This
    // also closes the race with DLL detach and stale-class cleanup.
    ReserveLiveCpuView();
    if (!EnsureWindowClass(instance, className)) {
        ReleaseLiveCpuView();
        return nullptr;
    }

    auto* state = new (std::nothrow) CpuViewState();
    if (state == nullptr) {
        ReleaseLiveCpuView();
        return nullptr;
    }
    state->instance = instance;
    state->font = font;
    if (!InitializeState(state, topology, initialSelection)) {
        delete state;
        ReleaseLiveCpuView();
        return nullptr;
    }
    state->liveCounted = true;

    bool nccreateSeen = false;
    bool stateDestroyed = false;
    CpuViewCreateParams params{state, &nccreateSeen, &stateDestroyed};
    HWND view = CreateWindowExW(0, className.c_str(), L"",
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_CLIPSIBLINGS, rect.left,
                                rect.top, rect.right - rect.left, rect.bottom - rect.top, parent,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)), instance, &params);
    if (view == nullptr) {
        // WM_NCDESTROY deletes the state and releases the reservation when it ran. Otherwise this
        // function still owns both.
        if (!stateDestroyed) {
            delete state;
            ReleaseLiveCpuView();
        }
        return nullptr;
    }
    // The stack flags are no longer needed after successful creation.
    state->creationNCCreateSeen = nullptr;
    state->creationStateDestroyed = nullptr;
    LocalizedSendMessage(view, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    return view;
}

AffinitySelection GetCpuViewSelection(HWND view) {
    CpuViewState* state = GetState(view);
    if (state == nullptr) {
        return AffinitySelection{};
    }
    std::map<uint16_t, uint64_t> masks;
    for (const ViewCore& core : state->cores) {
        for (size_t t = 0; t < core.threads.size(); ++t) {
            if (!core.checked[t]) {
                continue;
            }
            const LogicalCpu& cpu = core.threads[t];
            masks[cpu.group] |= (1ull << cpu.indexInGroup);
        }
    }
    AffinitySelection selection;
    for (const auto& [group, mask] : masks) {
        if (mask != 0) {
            selection.push_back(GroupMask{group, mask});
        }
    }
    return NormalizeSelection(std::move(selection));
}

int GetCpuViewSelectedThreadCount(HWND view) {
    CpuViewState* state = GetState(view);
    if (state == nullptr) {
        return 0;
    }
    int count = 0;
    for (const ViewCore& core : state->cores) {
        count += CountSelected(core);
    }
    return count;
}

int GetCpuViewTotalThreadCount(HWND view) {
    CpuViewState* state = GetState(view);
    if (state == nullptr) {
        return 0;
    }
    int count = 0;
    for (const ViewCore& core : state->cores) {
        count += static_cast<int>(core.threads.size());
    }
    return count;
}

#ifndef NDEBUG
bool GetCpuViewItemRect(HWND view, CpuViewItemKind kind, uint32_t coreIndex, uint8_t threadIndex, RECT* rect) {
    CpuViewState* state = GetState(view);
    if (state == nullptr || rect == nullptr) {
        return false;
    }
    RECT contentRect{};
    if (FindItemByKind(state, kind, coreIndex, threadIndex, &contentRect) == nullptr) {
        return false;
    }
    *rect = contentRect;
    rect->top -= state->scrollY;
    rect->bottom -= state->scrollY;
    return true;
}

bool GetCpuViewItemTooltip(HWND view, CpuViewItemKind kind, uint32_t coreIndex, uint8_t threadIndex,
                           std::wstring& text) {
    CpuViewState* state = GetState(view);
    if (state == nullptr) {
        return false;
    }
    RECT itemRect{};
    const ViewItem* item = FindItemByKind(state, kind, coreIndex, threadIndex, &itemRect);
    if (item == nullptr) {
        return false;
    }
    const int itemIndex = static_cast<int>(item - state->items.data());
    text = BuildTooltip(state, itemIndex);
    return !text.empty();
}
#endif  // NDEBUG

}  // namespace da
