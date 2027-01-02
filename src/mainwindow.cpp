#include "mainwindow.h"

#include "data_ids.h"
#include "localize.h"
#include "resource.h"
#include "util.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cwchar>
#include <iterator>
#include <string>
#include <vector>

#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif

namespace {

const UINT kSearchDoneMessage = WM_APP + 42;
const UINT kSearchProgressMessage = WM_APP + 43;
const UINT kLazyLoadMessage = WM_APP + 41;

std::wstring brandTitle() {
    return tr(L"Иснад", L"Isnad");
}

std::wstring searchHintText() {
    return tr(
        L"Несколько слов через пробел — должны встретиться все. "
        L"Регистр и «ё/е» не важны; арабский текст ищется без огласовок.",
        L"Separate words with spaces — all must match. Case and "
        L"«ё/е» are ignored; Arabic is searched without diacritics.");
}

std::wstring searchPromptText() {
    return tr(L"Введите слово или фразу и нажмите „Найти“.",
              L"Enter a word or phrase and click “Search”.");
}

std::wstring searchBusyText() {
    return tr(L"Поиск…", L"Searching…");
}

std::wstring searchNotFoundText() {
    return tr(
        L"Ничего не найдено. Измените запрос или выберите другой язык "
        L"поиска.",
        L"Nothing found. Change the query or choose another search "
        L"language.");
}

std::wstring searchExamplesLinkText() {
    return tr(
        L"Например: <a href=\"#0\">милость</a> · "
        L"<a href=\"#1\">терпение</a> · <a href=\"#2\">Аллах</a>",
        L"Examples (Russian): <a href=\"#0\">милость</a> · "
        L"<a href=\"#1\">терпение</a> · <a href=\"#2\">Аллах</a>");
}

std::wstring searchExampleQuery(int index) {
    // Search packs index Russian and Arabic, so example links must always run
    // queries that exist in those packs regardless of the UI language.
    switch (index) {
    case 0: return L"милость";
    case 1: return L"терпение";
    default: return L"Аллах";
    }
}

std::vector<std::wstring> searchLanguageItems() {
    return {
        tr(L"Русский", L"Russian"),
        tr(L"Арабский", L"Arabic"),
        tr(L"Оба языка", L"Both languages"),
    };
}

std::wstring prevSectionButtonText(int number) {
    if (number > 0) {
        return tr(L"‹ Раздел ", L"‹ Section ") + std::to_wstring(number);
    }
    return tr(L"‹ Раздел", L"‹ Section");
}

std::wstring nextSectionButtonText(int number) {
    if (number > 0) {
        return tr(L"Раздел ", L"Section ") + std::to_wstring(number) + L" ›";
    }
    return tr(L"Раздел ›", L"Section ›");
}

std::wstring searchResultLanguageLabel(const SearchResult &result) {
    if (result.languageIndex == 1 || result.languageKey == "ar") {
        return tr(L"Арабский", L"Arabic");
    }
    if (result.languageKey == "en") {
        return tr(L"Английский", L"English");
    }
    return tr(L"Русский", L"Russian");
}

#ifndef WC_LINK
#define WC_LINK L"SysLink"
#endif

std::wstring controlText(HWND control) {
    if (!control) return {};
    int length = GetWindowTextLengthW(control);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

void setControlText(HWND control, const std::wstring &text) {
    if (!control) return;
    if (controlText(control) == text) return;
    SetWindowTextW(control, text.c_str());
    if ((GetWindowLongPtrW(control, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) {
        HWND parent = GetParent(control);
        RECT rect{};
        if (parent && GetWindowRect(control, &rect)) {
            MapWindowPoints(nullptr, parent,
                            reinterpret_cast<POINT *>(&rect), 2);
            RedrawWindow(parent, &rect, nullptr,
                         RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN
                             | RDW_UPDATENOW);
        }
    }
}

int measureTextWidth(HDC dc, HFONT font, const std::wstring &text) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()),
                          &size);
    SelectObject(dc, oldFont);
    return size.cx;
}

int measureFontHeight(HDC dc, HFONT font) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    TEXTMETRICW metrics{};
    GetTextMetricsW(dc, &metrics);
    SelectObject(dc, oldFont);
    return metrics.tmHeight;
}

int measureWrappedHeight(HDC dc, HFONT font, const std::wstring &text,
                         int width) {
    HGDIOBJ oldFont = SelectObject(dc, font);
    RECT rc{0, 0, std::max(1, width), 0};
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc,
              DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, oldFont);
    return std::max(1, static_cast<int>(rc.bottom - rc.top));
}

void addListColumn(HWND list, int index, const wchar_t *title, int width,
                   int fmt = LVCFMT_LEFT) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    column.fmt = fmt;
    column.iSubItem = index;
    ListView_InsertColumn(list, index, &column);
}

void setListColumnText(HWND list, int index, const std::wstring &title) {
    if (!list) return;
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_SUBITEM;
    column.pszText = const_cast<wchar_t *>(title.c_str());
    column.iSubItem = index;
    ListView_SetColumn(list, index, &column);
}

void setCueBanner(HWND edit, const std::wstring &cue) {
    if (!edit) return;
    SendMessageW(edit, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(cue.c_str()));
}

// Posts a BN_CLICKED notification for refData when Enter is pressed in a
// single-line edit control.
LRESULT CALLBACK enterSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR idSubClass,
                                   DWORD_PTR refData) {
    if (message == WM_KEYDOWN && wParam == VK_RETURN) {
        PostMessageW(GetParent(hwnd), WM_COMMAND,
                     MAKEWPARAM(static_cast<int>(refData), BN_CLICKED),
                     reinterpret_cast<LPARAM>(hwnd));
        return 0;
    }
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &enterSubclassProc, idSubClass);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

struct ReaderScrollState {
    int wheelAccum = 0;
};

int readerVisibleLines(HWND hwnd) {
    const int lineCount =
        static_cast<int>(SendMessageW(hwnd, EM_GETLINECOUNT, 0, 0));
    if (lineCount <= 1) return 1;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE;
    if (GetScrollInfo(hwnd, SB_VERT, &info) && info.nPage > 0
        && info.nMax > 0) {
        const double averageLineHeight =
            static_cast<double>(info.nMax) / static_cast<double>(lineCount);
        if (averageLineHeight > 0.0) {
            const int lines = static_cast<int>(
                static_cast<double>(info.nPage) / averageLineHeight);
            if (lines > 0) return lines;
        }
    }
    RECT rc{};
    GetClientRect(hwnd, &rc);
    return std::max(1, static_cast<int>(rc.bottom - rc.top) / 20);
}

// Handles wheel scrolling by whole lines so RichEdit's built-in smooth-scroll
// animation is not used (it stays enabled even when Windows animations are
// turned off).
void scrollReaderByWheel(HWND hwnd, WPARAM wParam, ReaderScrollState *state) {
    const int delta = static_cast<short>(HIWORD(wParam));
    if (delta == 0) return;
    UINT linesPerNotch = 3;
    if (!SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &linesPerNotch, 0)
        || linesPerNotch == 0) {
        linesPerNotch = 3;
    }
    const int linesPerStep = linesPerNotch == WHEEL_PAGESCROLL
        ? readerVisibleLines(hwnd)
        : static_cast<int>(linesPerNotch);
    int accum = (state ? state->wheelAccum : 0)
        + delta * std::max(1, linesPerStep);
    const int lines = accum / WHEEL_DELTA;
    if (state) state->wheelAccum = accum % WHEEL_DELTA;
    if (lines != 0) SendMessageW(hwnd, EM_LINESCROLL, 0, -lines);
}

// Asks the window to check whether more hadiths should be lazily loaded when
// the reading control is scrolled or navigated with the keyboard.
LRESULT CALLBACK readerSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR idSubClass,
                                    DWORD_PTR refData) {
    if (message == WM_MOUSEWHEEL) {
        scrollReaderByWheel(hwnd, wParam,
                            reinterpret_cast<ReaderScrollState *>(refData));
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
        return 0;
    }
    if (message == WM_VSCROLL || message == WM_KEYDOWN
        || message == WM_LBUTTONUP) {
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &readerSubclassProc, idSubClass);
        delete reinterpret_cast<ReaderScrollState *>(refData);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

HTREEITEM findTreeItemByParam(HWND tree, HTREEITEM item, int target) {
    while (item) {
        TVITEMW tv{};
        tv.mask = TVIF_PARAM;
        tv.hItem = item;
        if (TreeView_GetItem(tree, &tv)
            && static_cast<int>(tv.lParam) == target) {
            return item;
        }
        HTREEITEM child = TreeView_GetChild(tree, item);
        if (child) {
            HTREEITEM found = findTreeItemByParam(tree, child, target);
            if (found) return found;
        }
        item = TreeView_GetNextSibling(tree, item);
    }
    return nullptr;
}

void expandTreeBranch(HWND tree, HTREEITEM item) {
    int guard = 0;
    while (item && guard++ < 64) {
        TreeView_Expand(tree, item, TVE_EXPAND);
        item = TreeView_GetParent(tree, item);
    }
}

void expandAllTreeItems(HWND tree, HTREEITEM item) {
    while (item) {
        HTREEITEM child = TreeView_GetChild(tree, item);
        if (child) {
            TreeView_Expand(tree, item, TVE_EXPAND);
            expandAllTreeItems(tree, child);
        }
        item = TreeView_GetNextSibling(tree, item);
    }
}
// Paints the SysLink background with the parent's system button face colour
// instead of the default white window background.
LRESULT CALLBACK linkSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                  LPARAM lParam, UINT_PTR idSubClass,
                                  DWORD_PTR) {
    if (message == WM_ERASEBKGND) {
        HDC dc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &linkSubclassProc, idSubClass);
    }
    return DefSubclassProc(hwnd, message, wParam, lParam);
}

}  // namespace

struct SearchJob {
    MainWindow *window = nullptr;
    std::string query;
    std::wstring queryWide;
    int languageIndex = 0;
    std::vector<SearchResult> results;
    std::string error;
    bool ok = false;
    std::atomic<bool> cancelled{false};
};

MainWindow::MainWindow(HINSTANCE instance, AppSettings *settings,
                       HadithData *data, std::wstring settingsPath)
    : m_instance(instance),
      m_settings(settings),
      m_data(data),
      m_search(data),
      m_settingsPath(std::move(settingsPath)),
      m_rng(static_cast<unsigned>(GetTickCount())
            ^ (static_cast<unsigned>(GetCurrentProcessId()) << 16)) {}

MainWindow::~MainWindow() = default;

const wchar_t *MainWindow::className() {
    return L"IsnadMainWindow";
}

UINT MainWindow::showWindowMessage() {
    return RegisterWindowMessageW(L"IsnadShowWindow");
}

int MainWindow::sx(int px) const {
    return MulDiv(px, m_dpi, 96);
}

bool MainWindow::create(int showCommand) {
    const HICON largeIcon =
        LoadIconW(m_instance, MAKEINTRESOURCEW(IDI_APP));
    const HICON smallIcon = static_cast<HICON>(LoadImageW(
        m_instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::windowProc;
    wc.hInstance = m_instance;
    wc.hIcon = largeIcon;
    wc.hIconSm = smallIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = className();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    HMENU menu = buildMenu();

    HDC screen = GetDC(nullptr);
    int screenDpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    if (screenDpi < 72 || screenDpi > 480) screenDpi = 96;
    int width = MulDiv(m_settings->windowW, screenDpi, 96);
    int height = MulDiv(m_settings->windowH, screenDpi, 96);
    int x = CW_USEDEFAULT;
    int y = CW_USEDEFAULT;
    if (m_settings->windowSaved && m_settings->windowW >= 720
        && m_settings->windowH >= 560) {
        const int savedX = MulDiv(m_settings->windowX, screenDpi, 96);
        const int savedY = MulDiv(m_settings->windowY, screenDpi, 96);
        RECT proposed{savedX, savedY, savedX + width, savedY + height};
        HMONITOR monitor = MonitorFromRect(&proposed, MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            RECT visible{};
            IntersectRect(&visible, &proposed, &info.rcWork);
            if ((visible.right - visible.left) >= MulDiv(200, screenDpi, 96)
                && (visible.bottom - visible.top) >= MulDiv(120, screenDpi, 96)) {
                x = savedX;
                y = savedY;
            } else {
                x = info.rcWork.left
                    + std::max(0, static_cast<int>(
                          ((info.rcWork.right - info.rcWork.left) - width)
                          / 2));
                y = info.rcWork.top
                    + std::max(0, static_cast<int>(
                          ((info.rcWork.bottom - info.rcWork.top) - height)
                          / 2));
            }
        } else {
            x = savedX;
            y = savedY;
        }
    }

    m_hwnd = CreateWindowExW(
        0, className(), brandTitle().c_str(),
        WS_OVERLAPPEDWINDOW, x, y, width, height, nullptr,
        menu, m_instance, this);
    if (!m_hwnd) {
        if (menu) DestroyMenu(menu);
        return false;
    }
    m_menu = menu;

    if (largeIcon) {
        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(largeIcon));
    }
    if (smallIcon) {
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(smallIcon));
    }

    if (m_settings->windowMaximized && showCommand != SW_SHOWMINIMIZED
        && showCommand != SW_SHOWMINNOACTIVE) {
        showCommand = SW_SHOWMAXIMIZED;
    }
    ShowWindow(m_hwnd, showCommand);
    UpdateWindow(m_hwnd);
    return true;
}

HMENU MainWindow::buildMenu() const {
    HMENU menu = CreateMenu();
    if (!menu) return nullptr;
    auto append = [](HMENU parent, UINT flags, UINT_PTR id,
                     const std::wstring &text) {
        AppendMenuW(parent, flags, id, text.c_str());
    };
    auto addSubmenu = [&](const std::wstring &title) {
        HMENU sub = CreatePopupMenu();
        if (sub) {
            AppendMenuW(menu, MF_POPUP | MF_STRING,
                        reinterpret_cast<UINT_PTR>(sub), title.c_str());
        }
        return sub;
    };

    if (HMENU collection = addSubmenu(tr(L"&Сборник", L"&Collection"))) {
        append(collection, MF_STRING, IDM_PREV_BOOK,
               tr(L"&Предыдущий сборник", L"&Previous collection"));
        append(collection, MF_STRING, IDM_NEXT_BOOK,
               tr(L"С&ледующий сборник", L"&Next collection"));
        append(collection, MF_SEPARATOR, 0, L"");
        append(collection, MF_STRING, IDM_PREV_SECTION,
               tr(L"Пре&дыдущий раздел", L"Pre&vious section"));
        append(collection, MF_STRING, IDM_NEXT_SECTION,
               tr(L"След&ующий раздел", L"Ne&xt section"));
        append(collection, MF_SEPARATOR, 0, L"");
        append(collection, MF_STRING, IDM_RANDOM_HADITH,
               tr(L"Случайный &хадис", L"&Random hadith"));
        append(collection, MF_SEPARATOR, 0, L"");
        append(collection, MF_STRING, IDM_EXIT, tr(L"В&ыход", L"E&xit"));
    }
    if (HMENU edit = addSubmenu(tr(L"П&равка", L"&Edit"))) {
        append(edit, MF_STRING, IDM_FOCUS_SEARCH,
               tr(L"&Найти\tCtrl+F", L"&Find\tCtrl+F"));
        append(edit, MF_STRING, IDM_GOTO_HADITH,
               tr(L"Перейти &к хадису…\tCtrl+G",
                  L"&Go to hadith…\tCtrl+G"));
    }
    if (HMENU view = addSubmenu(tr(L"&Вид", L"&View"))) {
        append(view, MF_STRING, IDM_VIEW_ARABIC,
               tr(L"&Арабский", L"&Arabic"));
        append(view, MF_STRING, IDM_VIEW_TRANSLATION,
               tr(L"&Перевод", L"&Translation"));
        append(view, MF_SEPARATOR, 0, L"");
        append(view, MF_STRING, IDM_SETTINGS,
               tr(L"&Настройки…", L"&Settings…"));
    }
    if (HMENU help = addSubmenu(tr(L"С&правка", L"&Help"))) {
        append(help, MF_STRING, IDM_ABOUT_BOOKS,
               tr(L"О &сборниках", L"&About collections"));
        append(help, MF_SEPARATOR, 0, L"");
        append(help, MF_STRING, IDM_ABOUT,
               tr(L"&О программе\tF1", L"&About Isnad\tF1"));
    }
    return menu;
}

std::string MainWindow::contentLanguage() const {
    return m_settings ? m_settings->contentLanguage : std::string("ru");
}

void MainWindow::applyLocalization() {
    if (!m_hwnd) return;
    HMENU fresh = buildMenu();
    if (fresh) {
        HMENU old = GetMenu(m_hwnd);
        SetMenu(m_hwnd, fresh);
        if (old && old != fresh) DestroyMenu(old);
        m_menu = fresh;
        DrawMenuBar(m_hwnd);
    }
    if (m_tab) {
        const std::wstring tabTitles[2] = {
            tr(L"Чтение", L"Reading"),
            tr(L"Поиск", L"Search"),
        };
        for (int i = 0; i < 2; ++i) {
            TCITEMW item{};
            item.mask = TCIF_TEXT;
            item.pszText = const_cast<wchar_t *>(tabTitles[i].c_str());
            TabCtrl_SetItem(m_tab, i, &item);
        }
    }
    setControlText(m_bookLabel, tr(L"Сборник:", L"Collection:"));
    setControlText(m_sectionsHeading, tr(L"Разделы", L"Sections"));
    setControlText(m_filterLabel, tr(L"Фильтр:", L"Filter:"));
    setCueBanner(m_sectionFilterEdit,
                 tr(L"номер или название", L"number or title"));
    setControlText(m_lblQuery, tr(L"Найти:", L"Find:"));
    setCueBanner(m_searchEdit,
                 tr(L"Слово или часть слова…",
                    L"Word or part of a word…"));
    setControlText(m_searchScopeLabel, tr(L"Язык:", L"Language:"));
    setControlText(m_searchHint, searchHintText());
    setControlText(m_searchExamplesLink, searchExamplesLinkText());
    if (m_searchButton) {
        setControlText(m_searchButton,
                       m_searchJob ? tr(L"Отмена", L"Cancel")
                                   : tr(L"Найти", L"Search"));
    }
    populateSearchLanguage();
    setListColumnText(m_searchList, 0,
                      tr(L"Сборник", L"Collection"));
    setListColumnText(m_searchList, 1, tr(L"Хадис", L"Hadith"));
    setListColumnText(m_searchList, 2, tr(L"Язык", L"Language"));
    setListColumnText(m_searchList, 3, tr(L"Фрагмент", L"Snippet"));
    if (m_searchList) InvalidateRect(m_searchList, nullptr, TRUE);
    populateBookCombo();
    populateSectionTree();
    refreshSectionTreeSelection();
    updateSectionHeader();
    updateSectionNavButtons();
    updateMenuChecks();
    setSearchState(m_searchState);
    refreshWindowTitle();
    updateStatusBar();
    layout();
}

LRESULT CALLBACK MainWindow::windowProc(HWND hwnd, UINT message, WPARAM wParam,
                                        LPARAM lParam) {
    MainWindow *self = nullptr;
    if (message == WM_NCCREATE) {
        auto *createStruct = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<MainWindow *>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<MainWindow *>(
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->handleMessage(message, wParam, lParam);
}

bool MainWindow::onCreate() {
    HDC screen = GetDC(nullptr);
    int dpi = screen ? GetDeviceCaps(screen, LOGPIXELSX) : 96;
    if (screen) ReleaseDC(nullptr, screen);
    if (dpi < 72 || dpi > 480) dpi = 96;
    m_dpi = dpi;
    m_tabIndex = std::clamp(m_settings->activeTab, 0, 1);

    if (!m_richEditReady) m_richEditReady = loadRichEditLibrary();
    createControls();
    applyFonts();
    applyTabOrder();
    applyLocalization();
    updateReadingCombos();
    updateMenuChecks();
    updateTabVisibility();
    layout();

    const int startBook =
        m_settings->openLastPosition ? m_settings->lastBook : 1;
    const int startHadith =
        m_settings->openLastPosition ? m_settings->lastHadith : 1;
    openHadith(startBook, startHadith, L"");
    if (m_tabIndex == 1 && m_searchEdit) {
        SetFocus(m_searchEdit);
    } else if (m_reader) {
        SetFocus(m_reader);
    }
    return true;
}

void MainWindow::onDestroy() {
    if (m_searchJob) {
        m_searchJob->cancelled.store(true);
        if (m_searchThread) {
            WaitForSingleObject(m_searchThread, INFINITE);
            CloseHandle(m_searchThread);
            m_searchThread = nullptr;
        }
        delete m_searchJob;
        m_searchJob = nullptr;
    }
    saveWindowState();
    if (m_boldFont && m_boldFont != m_font) {
        DeleteObject(m_boldFont);
    }
    if (m_font
        && reinterpret_cast<HGDIOBJ>(m_font)
               != GetStockObject(DEFAULT_GUI_FONT)) {
        DeleteObject(m_font);
    }
    m_font = nullptr;
    m_boldFont = nullptr;
    m_hwnd = nullptr;
    m_menu = nullptr;
}

void MainWindow::onSize(int width, int height) {
    (void)width;
    (void)height;
    layout();
    if (m_hasBook && m_currentSectionNumber > 0 && m_tabIndex == 0) {
        SetTimer(m_hwnd, 1, 150, nullptr);
    }
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void MainWindow::createControls() {
    auto createButton = [this](int id, const wchar_t *text,
                               bool defaultButton = false) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | (defaultButton ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };
    m_tab = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0,
        m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)),
        m_instance, nullptr);
    const std::wstring tabTitles[2] = {
        tr(L"Чтение", L"Reading"),
        tr(L"Поиск", L"Search"),
    };
    for (int i = 0; i < 2; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t *>(tabTitles[i].c_str());
        TabCtrl_InsertItem(m_tab, i, &item);
    }
    TabCtrl_SetCurSel(m_tab, m_tabIndex);

    auto createStatic = [this](const wchar_t *text, DWORD style, int id = 0) {
        return CreateWindowExW(
            WS_EX_TRANSPARENT, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0,
            m_hwnd,
            id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
            m_instance, nullptr);
    };

    auto createEdit = [this](int id, const wchar_t *cue, int limit,
                             bool numeric) {
        DWORD style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
            | ES_AUTOHSCROLL;
        if (numeric) style |= ES_NUMBER;
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", style, 0,
                                    0, 0, 0, m_hwnd,
                                    reinterpret_cast<HMENU>(
                                        static_cast<INT_PTR>(id)),
                                    m_instance, nullptr);
        if (edit) {
            if (cue) {
                SendMessageW(edit, EM_SETCUEBANNER, TRUE,
                             reinterpret_cast<LPARAM>(cue));
            }
            if (limit > 0) SendMessageW(edit, EM_LIMITTEXT, limit, 0);
        }
        return edit;
    };

    auto createCombo = [this](int id) {
        return CreateWindowExW(
            WS_EX_CLIENTEDGE, L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | WS_VSCROLL
                | CBS_DROPDOWNLIST,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };

    // Reading tab: sidebar ---------------------------------------------------
    m_bookLabel = createStatic(tr(L"Сборник:", L"Collection:").c_str(),
                               SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                               IDC_BOOK_LABEL);
    m_bookCombo = createCombo(IDC_BOOK_COMBO);
    m_sectionsHeading = createStatic(
        tr(L"Разделы", L"Sections").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE, IDC_SECTIONS_HEADING);
    m_filterLabel =
        createStatic(tr(L"Фильтр:", L"Filter:").c_str(),
                     SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_FILTER_LABEL);
    const std::wstring sectionFilterCue =
        tr(L"номер или название", L"number or title");
    m_sectionFilterEdit = createEdit(
        IDC_SECTION_FILTER, sectionFilterCue.c_str(), 80, false);
    if (m_sectionFilterEdit) {
        SetWindowSubclass(m_sectionFilterEdit, &enterSubclassProc, 1,
                          IDC_SECTION_FILTER_ACTIVATE);
    }
    m_sectionCount = createStatic(L"",
                                  SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                      | SS_ENDELLIPSIS,
                                  IDC_SECTION_COUNT);
    m_sectionTree = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
            | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_HASLINES
            | TVS_SHOWSELALWAYS,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SECTION_TREE)),
        m_instance, nullptr);

    // Reading tab: main area ------------------------------------------------
    m_sectionTitle = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                          | SS_ENDELLIPSIS,
                                  IDC_SECTION_TITLE);
    m_sectionMeta = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                         | SS_ENDELLIPSIS,
                                 IDC_SECTION_META);
    m_btnPrevSection =
        createButton(IDC_READ_PREV, prevSectionButtonText(0).c_str());
    m_btnNextSection =
        createButton(IDC_READ_NEXT, nextSectionButtonText(0).c_str());

    const RECT emptyReaderRect{0, 0, 0, 0};
    m_reader = createReaderWindow(emptyReaderRect, true);

    // Search tab: one full-width column -------------------------------------
    m_lblQuery =
        createStatic(tr(L"Найти:", L"Find:").c_str(),
                     SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_LABEL_QUERY);
    const std::wstring searchCue =
        tr(L"Слово или часть слова…", L"Word or part of a word…");
    m_searchEdit =
        createEdit(IDC_SEARCH_EDIT, searchCue.c_str(), 200, false);
    if (m_searchEdit) {
        SetWindowSubclass(m_searchEdit, &enterSubclassProc, 1,
                          IDC_SEARCH_BUTTON);
    }
    m_searchButton =
        createButton(IDC_SEARCH_BUTTON, tr(L"Найти", L"Search").c_str(),
                     true);
    m_searchScopeLabel = createStatic(
        tr(L"Язык:", L"Language:").c_str(),
        SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
        IDC_LABEL_SEARCH_LANGUAGE);
    m_searchLanguage = createCombo(IDC_SEARCH_LANGUAGE);
    const std::wstring searchHint = searchHintText();
    m_searchHint = createStatic(searchHint.c_str(), SS_LEFT | SS_NOPREFIX,
                                IDC_SEARCH_HINT);
    const std::wstring searchPrompt = searchPromptText();
    m_searchEmpty = createStatic(searchPrompt.c_str(), SS_LEFT | SS_NOPREFIX,
                                 IDC_SEARCH_EMPTY);
    const std::wstring searchExamples = searchExamplesLinkText();
    m_searchExamplesLink = CreateWindowExW(
        0, WC_LINK, searchExamples.c_str(),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, 0, 0, 0,
        m_hwnd,
        reinterpret_cast<HMENU>(
            static_cast<INT_PTR>(IDC_SEARCH_EXAMPLES_LINK)),
        m_instance, nullptr);
    if (m_searchExamplesLink) {
        SetWindowSubclass(m_searchExamplesLink, &linkSubclassProc, 3, 0);
    }
    m_searchList = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT
            | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_LIST)),
        m_instance, nullptr);
    m_hasVirtualSearchList = m_searchList != nullptr;
    ListView_SetExtendedListViewStyle(
        m_searchList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    addListColumn(m_searchList, 0, tr(L"Сборник", L"Collection").c_str(),
                  180);
    addListColumn(m_searchList, 1, tr(L"Хадис", L"Hadith").c_str(), 52,
                  LVCFMT_RIGHT);
    addListColumn(m_searchList, 2, tr(L"Язык", L"Language").c_str(), 70);
    addListColumn(m_searchList, 3, tr(L"Фрагмент", L"Snippet").c_str(), 400);

    m_status = CreateWindowExW(
        0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0,
        0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_STATUS)), m_instance,
        nullptr);
}

HWND MainWindow::createReaderWindow(const RECT &rect, bool visible) {
    DWORD style = WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | WS_VSCROLL
        | ES_MULTILINE | ES_READONLY | ES_NOHIDESEL | ES_AUTOVSCROLL;
    if (visible) style |= WS_VISIBLE;
    HWND reader = CreateWindowExW(
        WS_EX_CLIENTEDGE, richEditClassName(), L"", style, rect.left, rect.top,
        rect.right - rect.left, rect.bottom - rect.top, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_READER)), m_instance,
        nullptr);
    if (!reader) return nullptr;
    auto *scrollState = new ReaderScrollState();
    if (!SetWindowSubclass(reader, &readerSubclassProc, 2,
                           reinterpret_cast<DWORD_PTR>(scrollState))) {
        delete scrollState;
    }
    SendMessageW(reader, EM_EXLIMITTEXT, 0, 0x7FFFFFFE);
    SendMessageW(reader, EM_SETUNDOLIMIT, 0, 0);
    SendMessageW(reader, EM_SETEVENTMASK, 0, ENM_SELCHANGE);
    SendMessageW(reader, EM_SETREADONLY, TRUE, 0);
    if (m_font) {
        SendMessageW(reader, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                     TRUE);
    }
    return reader;
}

void MainWindow::applyRenderDocument(const RenderDocument &doc,
                                     const RenderOptions &options) {
    if (!m_hwnd) return;
    HWND old = m_reader;
    RECT rect{0, 0, 0, 0};
    bool hadFocus = false;
    if (old) {
        RECT windowRect{};
        if (GetWindowRect(old, &windowRect)) {
            MapWindowPoints(nullptr, m_hwnd,
                            reinterpret_cast<POINT *>(&windowRect), 2);
            rect = windowRect;
        }
        hadFocus = GetFocus() == old;
    }
    // Wine's RichEdit becomes very slow when a large document is replaced via
    // WM_SETTEXT in the same control. Building each document in a fresh
    // control and swapping it in keeps section switches fast and flicker-free.
    HWND reader = createReaderWindow(rect, false);
    if (!reader) {
        if (old) applyDocumentToRichEdit(old, doc, options);
        return;
    }
    applyDocumentToRichEdit(reader, doc, options);
    m_reader = reader;
    applyTabOrder();
    ShowWindow(reader, m_tabIndex == 0 ? SW_SHOW : SW_HIDE);
    if (old) DestroyWindow(old);
    if (hadFocus) SetFocus(reader);
}

void MainWindow::applyFonts() {
    HFONT baseFont = nullptr;
    LOGFONTW baseLog{};
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics),
                              &metrics, 0)) {
        baseFont = CreateFontIndirectW(&metrics.lfMessageFont);
        baseLog = metrics.lfMessageFont;
        if (metrics.lfMessageFont.lfFaceName[0] != L'\0') {
            m_systemFace = metrics.lfMessageFont.lfFaceName;
        }
    }
    if (!baseFont) {
        baseFont = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        GetObjectW(baseFont, sizeof(baseLog), &baseLog);
    }
    m_font = baseFont;

    LOGFONTW boldLog = baseLog;
    boldLog.lfWeight = FW_BOLD;
    m_boldFont = CreateFontIndirectW(&boldLog);
    if (!m_boldFont) m_boldFont = m_font;

    HWND controls[] = {
        m_tab, m_status, m_bookLabel, m_bookCombo, m_filterLabel,
        m_sectionFilterEdit, m_sectionCount, m_sectionTree, m_sectionMeta,
        m_btnPrevSection, m_btnNextSection, m_reader, m_lblQuery,
        m_searchEdit, m_searchButton, m_searchScopeLabel, m_searchLanguage,
        m_searchHint, m_searchEmpty, m_searchExamplesLink, m_searchList,
    };
    for (HWND control : controls) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    HWND boldControls[] = {m_sectionsHeading, m_sectionTitle};
    for (HWND control : boldControls) {
        if (control) {
            SendMessageW(control, WM_SETFONT,
                         reinterpret_cast<WPARAM>(m_boldFont), TRUE);
        }
    }
}

void MainWindow::applyTabOrder() {
    // Rebuild the page z-order from bottom to top. The tab control window
    // covers the whole tab rectangle, so it sits at the very bottom; the
    // grey page background and labels go above it, interactive controls on
    // top. Keyboard traversal follows z-order from top to bottom, so
    // interactive controls are raised in reverse tab order.
    std::vector<HWND> bottomToTop;
    auto add = [&bottomToTop](HWND w) {
        if (w) bottomToTop.push_back(w);
    };
    add(m_tab);
    add(m_bookLabel);
    add(m_sectionsHeading);
    add(m_filterLabel);
    add(m_sectionCount);
    add(m_sectionTitle);
    add(m_sectionMeta);
    add(m_lblQuery);
    add(m_searchScopeLabel);
    add(m_searchHint);
    add(m_searchEmpty);
    HWND interactive[] = {
        m_bookCombo, m_sectionFilterEdit, m_sectionTree, m_btnPrevSection,
        m_btnNextSection, m_reader, m_searchEdit, m_searchLanguage,
        m_searchButton, m_searchExamplesLink, m_searchList,
    };
    for (auto it = std::rbegin(interactive); it != std::rend(interactive);
         ++it) {
        add(*it);
    }
    for (HWND control : bottomToTop) {
        SetWindowPos(control, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void MainWindow::updateSearchVisibility() {
    const bool search = m_tabIndex == 1;
    const bool showList = search && m_searchState == SearchState::Found;
    const bool showEmpty = search && m_searchState != SearchState::Found;
    const bool showLink = search && m_searchState == SearchState::Idle;
    if (m_searchList) {
        ShowWindow(m_searchList, showList ? SW_SHOW : SW_HIDE);
    }
    if (m_searchEmpty) {
        ShowWindow(m_searchEmpty, showEmpty ? SW_SHOW : SW_HIDE);
    }
    if (m_searchExamplesLink) {
        ShowWindow(m_searchExamplesLink, showLink ? SW_SHOW : SW_HIDE);
    }
}

void MainWindow::setSearchState(SearchState state) {
    m_searchState = state;
    if (m_searchEmpty) {
        std::wstring text = searchPromptText();
        if (state == SearchState::Running) text = searchBusyText();
        else if (state == SearchState::Empty) text = searchNotFoundText();
        setControlText(m_searchEmpty, text);
    }
    updateSearchVisibility();
    layout();
    updateStatusBar();
}

void MainWindow::updateTabVisibility() {
    const bool reading = m_tabIndex == 0;
    HWND readingControls[] = {
        m_bookLabel, m_bookCombo, m_sectionsHeading, m_filterLabel,
        m_sectionFilterEdit, m_sectionCount, m_sectionTree, m_sectionTitle,
        m_sectionMeta, m_btnPrevSection, m_btnNextSection, m_reader,
    };
    HWND searchControls[] = {
        m_lblQuery, m_searchEdit, m_searchButton, m_searchScopeLabel,
        m_searchLanguage, m_searchHint,
    };
    for (HWND control : readingControls) {
        if (control) ShowWindow(control, reading ? SW_SHOW : SW_HIDE);
    }
    for (HWND control : searchControls) {
        if (control) ShowWindow(control, reading ? SW_HIDE : SW_SHOW);
    }
    updateSearchVisibility();
}

void MainWindow::layout() {
    if (!m_hwnd || !m_tab || !m_status) return;
    RECT client{};
    GetClientRect(m_hwnd, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0) return;

    RECT statusRect{};
    GetWindowRect(m_status, &statusRect);
    int statusHeight = statusRect.bottom - statusRect.top;
    if (statusHeight <= 0) statusHeight = sx(24);
    MoveWindow(m_status, 0, height - statusHeight, width, statusHeight, TRUE);

    const int tabX = sx(8);
    const int tabY = sx(6);
    const int tabW = std::max(sx(100), width - tabX * 2);
    const int tabH = std::max(sx(100), height - statusHeight - tabY - sx(6));
    MoveWindow(m_tab, tabX, tabY, tabW, tabH, TRUE);

    RECT content{0, 0, tabW, tabH};
    TabCtrl_AdjustRect(m_tab, FALSE, &content);
    POINT origin{content.left, content.top};
    MapWindowPoints(m_tab, m_hwnd, &origin, 1);
    const int cx = origin.x;
    const int cy = origin.y;
    const int cw =
        std::max(sx(50), static_cast<int>(content.right - content.left));
    const int ch =
        std::max(sx(50), static_cast<int>(content.bottom - content.top));

    layoutReading(RECT{cx, cy, cx + cw, cy + ch});
    layoutSearch(RECT{cx, cy, cx + cw, cy + ch});
    updateSearchColumns();

    m_minTrackWidth = sx(720);
    m_minTrackHeight = sx(500);
}

void MainWindow::layoutReading(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : sx(17);
    const int bookLabelW = dc
        ? measureTextWidth(dc, m_font, tr(L"Сборник:", L"Collection:"))
            + sx(7)
        : sx(62);
    const int filterLabelW = dc
        ? measureTextWidth(dc, m_font, tr(L"Фильтр:", L"Filter:")) + sx(7)
        : sx(55);
    int maxBigLabelW = sx(80);
    if (dc) {
        const int total = std::max(
            1, static_cast<int>(m_bookSections.size()));
        const int prevW =
            measureTextWidth(dc, m_font, prevSectionButtonText(total));
        const int nextW =
            measureTextWidth(dc, m_font, nextSectionButtonText(total));
        maxBigLabelW = std::max(prevW, nextW);
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(11);
    const int gap = sx(7);
    const int gapSide = sx(11);
    const int controlH = std::max(sx(23), fontHeight + sx(8));

    // Left sidebar: book combo, heading, filter, counter, section tree.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 28 / 100), sx(250),
                                 sx(340));
    const int sideTop = y + pad;
    const int sideBottom = y + h - pad;
    MoveWindow(m_bookLabel, sideX, sideTop, bookLabelW, controlH, TRUE);
    MoveWindow(m_bookCombo, sideX + bookLabelW, sideTop,
               std::max(sx(80), sideW - bookLabelW), sx(200), TRUE);

    const int headingY = sideTop + controlH + gapSide;
    MoveWindow(m_sectionsHeading, sideX, headingY, sideW, headingH, TRUE);

    const int filterY = headingY + headingH + gap;
    MoveWindow(m_filterLabel, sideX, filterY, filterLabelW, controlH, TRUE);
    MoveWindow(m_sectionFilterEdit, sideX + filterLabelW, filterY,
               std::max(sx(60), sideW - filterLabelW), controlH, TRUE);

    const int countY = filterY + controlH + sx(4);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_sectionCount, sideX, countY, sideW, countH, TRUE);

    const int treeY = countY + countH + gap;
    const int treeH = std::max(sx(80), sideBottom - treeY);
    MoveWindow(m_sectionTree, sideX, treeY, sideW, treeH, TRUE);

    // Main area: section header with fixed-width navigation, reader.
    const int mainX = sideX + sideW + gapSide;
    const int mainW = std::max(sx(200), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int titleH = headingH + sx(2);
    const int metaH = fontHeight + sx(2);
    const int headerH = std::max(controlH, titleH + sx(1) + metaH);
    const int navW = std::max(sx(75), maxBigLabelW + sx(24));
    const int btnY = top + (headerH - controlH) / 2;
    const int nextX = rightEdge - navW;
    const int prevX = nextX - gap - navW;
    const int titleW = std::max(sx(100), prevX - gap - mainX);

    MoveWindow(m_sectionTitle, mainX, top, titleW, titleH, TRUE);
    MoveWindow(m_sectionMeta, mainX, top + titleH + sx(1), titleW, metaH,
               TRUE);
    MoveWindow(m_btnPrevSection, prevX, btnY, navW, controlH, TRUE);
    MoveWindow(m_btnNextSection, nextX, btnY, navW, controlH, TRUE);

    const int readerY = top + headerH + gapSide;
    MoveWindow(m_reader, mainX, readerY, mainW,
               std::max(sx(120), y + h - pad - readerY), TRUE);
}

void MainWindow::layoutSearch(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int queryLabelW = dc
        ? measureTextWidth(dc, m_font, tr(L"Найти:", L"Find:")) + sx(7)
        : sx(53);
    const int scopeLabelW = dc
        ? measureTextWidth(dc, m_font, tr(L"Язык:", L"Language:")) + sx(7)
        : sx(47);
    int maxScopeW = sx(120);
    if (dc) {
        for (const std::wstring &item : searchLanguageItems()) {
            maxScopeW = std::max(maxScopeW,
                                 measureTextWidth(dc, m_font, item));
        }
    }
    const int buttonTextW = dc
        ? std::max(measureTextWidth(dc, m_font, tr(L"Найти", L"Search")),
                   measureTextWidth(dc, m_font, tr(L"Отмена", L"Cancel")))
        : sx(60);
    const std::wstring searchHint = searchHintText();
    const int hintH = dc
        ? std::max(fontHeight + sx(2),
                   measureWrappedHeight(dc, m_font, searchHint, w - sx(22)))
        : sx(20);
    int emptyH = fontHeight + sx(2);
    if (dc && m_searchEmpty) {
        emptyH = std::max(fontHeight + sx(2),
                          measureWrappedHeight(dc, m_font,
                                               controlText(m_searchEmpty),
                                               w - sx(22)));
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(11);
    const int gap = sx(7);
    const int controlH = std::max(sx(23), fontHeight + sx(8));
    const int cx = x + pad;
    const int contentW = std::max(sx(200), w - pad * 2);
    const int rightEdge = cx + contentW;
    const int top = y + pad;

    // 1. Query row.
    const int buttonW = std::max(sx(75), buttonTextW + sx(24));
    MoveWindow(m_lblQuery, cx, top, queryLabelW, controlH, TRUE);
    const int editX = cx + queryLabelW;
    const int editW =
        std::max(sx(140), rightEdge - buttonW - gap - editX);
    MoveWindow(m_searchEdit, editX, top, editW, controlH, TRUE);
    MoveWindow(m_searchButton, rightEdge - buttonW, top, buttonW, controlH,
               TRUE);

    // 2. Scope row.
    const int scopeY = top + controlH + gap;
    const int scopeComboW =
        std::max(sx(180), static_cast<int>(maxScopeW * 130 / 100));
    MoveWindow(m_searchScopeLabel, cx, scopeY, scopeLabelW, controlH, TRUE);
    MoveWindow(m_searchLanguage, cx + scopeLabelW, scopeY,
               std::min(scopeComboW, contentW - scopeLabelW), sx(160), TRUE);

    // 3. Short hint.
    const int hintY = scopeY + controlH + sx(4);
    MoveWindow(m_searchHint, cx, hintY, contentW, hintH, TRUE);

    // 4. Results area: list or empty state with SysLink examples.
    const int resultsY = hintY + hintH + gap;
    const int resultsH = std::max(sx(80), y + h - pad - resultsY);
    MoveWindow(m_searchList, cx, resultsY, contentW, resultsH, TRUE);
    MoveWindow(m_searchEmpty, cx, resultsY + sx(2), contentW, emptyH, TRUE);
    const int linkH = fontHeight + sx(8);
    MoveWindow(m_searchExamplesLink, cx, resultsY + sx(2) + emptyH + gap,
               contentW, linkH, TRUE);
}

void MainWindow::updateSearchColumns() {
    if (!m_searchList) return;
    RECT rc{};
    GetClientRect(m_searchList, &rc);
    const int listW = std::max(sx(240), static_cast<int>(rc.right - rc.left)
                                             - GetSystemMetrics(SM_CXVSCROLL)
                                             - sx(4));
    HDC dc = GetDC(m_hwnd);
    int maxBookW = sx(130);
    if (dc && m_data) {
        for (const BookInfo &info : m_data->books()) {
            const std::wstring title =
                wide(info.titleFor(contentLanguage()));
            maxBookW = std::max(
                maxBookW, measureTextWidth(dc, m_font, title));
        }
    }
    if (dc) ReleaseDC(m_hwnd, dc);
    const int bookW =
        std::clamp(static_cast<int>(maxBookW * 130 / 100), sx(110),
                   sx(300));
    const int hadithW = sx(52);
    const int langW = sx(70);
    ListView_SetColumnWidth(m_searchList, 0, bookW);
    ListView_SetColumnWidth(m_searchList, 1, hadithW);
    ListView_SetColumnWidth(m_searchList, 2, langW);
    ListView_SetColumnWidth(m_searchList, 3,
                            std::max(sx(80), listW - bookW - hadithW - langW));
}

void MainWindow::showTab(int index, bool focusTab) {
    index = std::clamp(index, 0, 1);
    if (m_tab) TabCtrl_SetCurSel(m_tab, index);
    m_tabIndex = index;
    if (m_settings) m_settings->activeTab = index;
    updateTabVisibility();
    layout();
    updateStatusBar();
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN
                     | RDW_UPDATENOW);
    if (focusTab) {
        if (index == 0) {
            if (m_reader && m_hasSection) SetFocus(m_reader);
            else if (m_sectionTree) SetFocus(m_sectionTree);
        } else if (m_searchEdit) {
            SetFocus(m_searchEdit);
        }
    }
}

void MainWindow::updateMenuChecks() {
    if (!m_hwnd || !m_settings) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    CheckMenuItem(menu, IDM_VIEW_ARABIC,
                  MF_BYCOMMAND
                      | (m_settings->showArabic ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(
        menu, IDM_VIEW_TRANSLATION,
        MF_BYCOMMAND
            | (m_settings->showTranslation ? MF_CHECKED : MF_UNCHECKED));
    updateMenuState();
}

void MainWindow::updateMenuState() {
    if (!m_hwnd) return;
    HMENU menu = GetMenu(m_hwnd);
    if (!menu) return;
    const int totalSections = m_hasBook
        ? static_cast<int>(m_bookSections.size())
        : 0;
    const bool hasBook = m_hasBook && m_currentBookNumber > 0;
    EnableMenuItem(menu, IDM_PREV_BOOK,
                   MF_BYCOMMAND
                       | ((hasBook && m_currentBookNumber > 1)
                              ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, IDM_NEXT_BOOK,
                   MF_BYCOMMAND
                       | ((hasBook
                           && m_currentBookNumber < HadithData::bookCount())
                              ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, IDM_PREV_SECTION,
                   MF_BYCOMMAND
                       | ((hasBook && m_currentSectionNumber > 1)
                              ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, IDM_NEXT_SECTION,
                   MF_BYCOMMAND
                       | ((hasBook && m_currentSectionNumber > 0
                           && m_currentSectionNumber < totalSections)
                              ? MF_ENABLED : MF_GRAYED));
}

void MainWindow::updateReadingCombos() {
    if (!m_settings) return;
    if (m_bookCombo && m_currentBookNumber > 0) {
        SendMessageW(m_bookCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(m_currentBookNumber - 1), 0);
    }
}

void MainWindow::populateBookCombo() {
    if (!m_bookCombo || !m_data) return;
    SendMessageW(m_bookCombo, CB_RESETCONTENT, 0, 0);
    const std::string language = contentLanguage();
    for (const BookInfo &info : m_data->books()) {
        const std::wstring label = std::to_wstring(info.number) + L". "
            + wide(info.titleFor(language));
        SendMessageW(m_bookCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (m_currentBookNumber > 0) {
        SendMessageW(m_bookCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(m_currentBookNumber - 1), 0);
    }
}

void MainWindow::populateSectionTree() {
    if (!m_sectionTree) return;
    const bool previous = m_suppressTreeEvents;
    m_suppressTreeEvents = true;
    TreeView_DeleteAllItems(m_sectionTree);
    m_visibleSections.clear();

    if (m_hasBook && !m_bookSections.empty()) {
        const int count = static_cast<int>(m_bookSections.size());
        std::vector<int> parentIndex(static_cast<size_t>(count), -1);
        std::vector<int> stack;
        for (int i = 0; i < count; ++i) {
            const SectionInfo *info = m_bookSections[static_cast<size_t>(i)];
            const int depth = info ? info->depth : 0;
            while (!stack.empty()) {
                const SectionInfo *top =
                    m_bookSections[static_cast<size_t>(stack.back())];
                if (top && top->depth < depth) break;
                stack.pop_back();
            }
            if (!stack.empty()) parentIndex[static_cast<size_t>(i)] = stack.back();
            stack.push_back(i);
        }

        std::vector<bool> matched(static_cast<size_t>(count), false);
        std::vector<bool> included(static_cast<size_t>(count), false);
        for (int i = 0; i < count; ++i) {
            const SectionInfo *info = m_bookSections[static_cast<size_t>(i)];
            if (!info) continue;
            bool match = true;
            if (!m_sectionFilter.empty()) {
                std::wstring haystack = std::to_wstring(info->number) + L" "
                    + wide(info->title) + L" "
                    + wide(info->titleFor(contentLanguage()));
                if (!info->arabicTitle.empty()) {
                    haystack += L" " + wide(info->arabicTitle);
                }
                haystack = lowerWide(haystack);
                match = haystack.find(m_sectionFilter) != std::wstring::npos;
            }
            matched[static_cast<size_t>(i)] = match;
            if (match) {
                m_visibleSections.push_back(info->number);
                int ancestor = i;
                while (ancestor >= 0) {
                    included[static_cast<size_t>(ancestor)] = true;
                    ancestor = parentIndex[static_cast<size_t>(ancestor)];
                }
            }
        }

        std::vector<HTREEITEM> items(static_cast<size_t>(count), nullptr);
        for (int i = 0; i < count; ++i) {
            if (!included[static_cast<size_t>(i)]) continue;
            const SectionInfo *info = m_bookSections[static_cast<size_t>(i)];
            if (!info) continue;
            const std::wstring title =
                wide(info->titleFor(contentLanguage()));
            HTREEITEM parent = TVI_ROOT;
            const int parentIdx = parentIndex[static_cast<size_t>(i)];
            if (parentIdx >= 0
                && parentIdx < count
                && items[static_cast<size_t>(parentIdx)]) {
                parent = items[static_cast<size_t>(parentIdx)];
            }
            TVITEMW tv{};
            tv.mask = TVIF_TEXT | TVIF_PARAM;
            tv.pszText = const_cast<wchar_t *>(title.c_str());
            tv.lParam = info->number;
            TVINSERTSTRUCTW insert{};
            insert.hParent = parent;
            insert.hInsertAfter = TVI_LAST;
            insert.item = tv;
            items[static_cast<size_t>(i)] = TreeView_InsertItem(m_sectionTree,
                                                                &insert);
        }
        if (!m_sectionFilter.empty()) {
            // Expand all branches that contain matches to keep them visible.
            expandAllTreeItems(m_sectionTree, TreeView_GetRoot(m_sectionTree));
        } else {
            HTREEITEM root = TreeView_GetRoot(m_sectionTree);
            while (root) {
                TreeView_Expand(m_sectionTree, root, TVE_EXPAND);
                root = TreeView_GetNextSibling(m_sectionTree, root);
            }
            HTREEITEM current = treeItemForSection(m_currentSectionNumber);
            if (current) expandTreeBranch(m_sectionTree, current);
        }
    }
    setControlText(
        m_sectionCount,
        tr(L"Показано: ", L"Shown: ")
            + std::to_wstring(m_visibleSections.size())
            + tr(L" из ", L" of ")
            + std::to_wstring(m_hasBook ? m_bookSections.size() : 0));
    m_suppressTreeEvents = previous;
}

void MainWindow::applySectionFilter(const std::wstring &text,
                                    bool updateEdit) {
    const std::wstring normalized = lowerWide(trimWide(text));
    if (updateEdit && m_sectionFilterEdit) {
        m_suppressFilterEvents = true;
        setControlText(m_sectionFilterEdit, text);
        m_suppressFilterEvents = false;
    }
    if (normalized == m_sectionFilter) return;
    m_sectionFilter = normalized;
    populateSectionTree();
    refreshSectionTreeSelection();
}

bool MainWindow::isSectionVisible(int number) const {
    return std::find(m_visibleSections.begin(), m_visibleSections.end(),
                     number) != m_visibleSections.end();
}

HTREEITEM MainWindow::treeItemForSection(int number) const {
    if (!m_sectionTree || number < 1) return nullptr;
    return findTreeItemByParam(m_sectionTree,
                               TreeView_GetRoot(m_sectionTree), number);
}

HTREEITEM MainWindow::treeParentItem(HTREEITEM item) const {
    if (!m_sectionTree || !item) return nullptr;
    return TreeView_GetParent(m_sectionTree, item);
}

const Section *MainWindow::currentSection() const {
    if (!m_hasSection || m_currentSectionNumber < 1
        || m_currentSection.number != m_currentSectionNumber) {
        return nullptr;
    }
    return &m_currentSection;
}

void MainWindow::updateSectionHeader() {
    const Section *section = currentSection();
    if (!section) {
        setControlText(m_sectionTitle, L"");
        setControlText(m_sectionMeta, L"");
        return;
    }
    const std::string language = contentLanguage();
    setControlText(m_sectionTitle, wide(section->titleFor(language)));

    const BookInfo *info =
        m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
    std::wstring meta;
    if (info) {
        meta += wide(info->titleFor(language));
    }
    const int sectionTotal = static_cast<int>(m_bookSections.size());
    meta += tr(L" · раздел ", L" · section ")
        + std::to_wstring(m_currentSectionNumber)
        + tr(L" из ", L" of ") + std::to_wstring(sectionTotal);
    int sectionHadiths = static_cast<int>(section->hadiths.size());
    if (m_currentSectionNumber >= 1
        && m_currentSectionNumber <= static_cast<int>(m_bookSections.size())) {
        const SectionInfo *sectionInfo =
            m_bookSections[static_cast<size_t>(m_currentSectionNumber - 1)];
        if (sectionInfo) sectionHadiths = sectionInfo->hadithCount;
    }
    if (sectionHadiths <= 0) {
        meta += tr(L" · хадисов нет", L" · no hadiths");
    } else {
        meta += tr(L" · хадисов: ", L" · hadiths: ")
            + std::to_wstring(sectionHadiths);
    }
    setControlText(m_sectionMeta, meta);
}

void MainWindow::updateSectionNavButtons() {
    const int total = m_hasBook
        ? static_cast<int>(m_bookSections.size())
        : 0;
    if (m_btnPrevSection) {
        if (m_currentSectionNumber > 1) {
            const std::wstring text =
                prevSectionButtonText(m_currentSectionNumber - 1);
            SetWindowTextW(m_btnPrevSection, text.c_str());
            EnableWindow(m_btnPrevSection, TRUE);
        } else {
            const std::wstring text = prevSectionButtonText(0);
            SetWindowTextW(m_btnPrevSection, text.c_str());
            EnableWindow(m_btnPrevSection, FALSE);
        }
    }
    if (m_btnNextSection) {
        if (m_currentSectionNumber > 0 && m_currentSectionNumber < total) {
            const std::wstring text =
                nextSectionButtonText(m_currentSectionNumber + 1);
            SetWindowTextW(m_btnNextSection, text.c_str());
            EnableWindow(m_btnNextSection, TRUE);
        } else {
            const std::wstring text = nextSectionButtonText(0);
            SetWindowTextW(m_btnNextSection, text.c_str());
            EnableWindow(m_btnNextSection, FALSE);
        }
    }
    updateMenuState();
}

void MainWindow::populateSearchLanguage() {
    if (!m_searchLanguage) return;
    const LRESULT previous =
        SendMessageW(m_searchLanguage, CB_GETCURSEL, 0, 0);
    SendMessageW(m_searchLanguage, CB_RESETCONTENT, 0, 0);
    for (const std::wstring &item : searchLanguageItems()) {
        SendMessageW(m_searchLanguage, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item.c_str()));
    }
    const WPARAM selection =
        previous == CB_ERR ? 0 : static_cast<WPARAM>(previous);
    SendMessageW(m_searchLanguage, CB_SETCURSEL, selection, 0);
}

void MainWindow::updateStatusBar() {
    if (!m_status) return;
    std::wstring text;
    if (m_tabIndex == 0) {
        if (m_hasSection) {
            const BookInfo *info =
                m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
            if (m_currentHadith > 0 && info) {
                text = tr(L"Хадис ", L"Hadith ")
                    + std::to_wstring(m_currentHadith)
                    + tr(L" из ", L" of ")
                    + std::to_wstring(info->hadithCount);
            } else if (m_currentHadith <= 0 && currentSection()) {
                text = tr(L"Хадисов нет", L"No hadiths");
            }
        }
    } else {
        switch (m_searchState) {
        case SearchState::Idle:
            text = tr(L"Введите запрос", L"Enter a query");
            break;
        case SearchState::Running:
            text = tr(L"Поиск…", L"Searching…");
            break;
        case SearchState::Found:
            text = tr(L"Найдено: ", L"Found: ")
                + std::to_wstring(m_searchResults.size());
            break;
        case SearchState::Empty:
            text = tr(L"Ничего не найдено", L"Nothing found");
            break;
        }
    }
    SendMessageW(m_status, SB_SETTEXTW, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::refreshWindowTitle() {
    if (!m_hwnd) return;
    const std::wstring brand = brandTitle();
    std::wstring title = brand;
    if (m_hasBook) {
        const BookInfo *info =
            m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
        if (info) {
            const std::string &bookTitle =
                info->titleFor(contentLanguage());
            if (!bookTitle.empty()) {
                title = wide(bookTitle) + L" — " + brand;
            }
        }
    }
    SetWindowTextW(m_hwnd, title.c_str());
}

void MainWindow::refreshSectionTreeSelection() {
    if (!m_sectionTree) return;
    const bool previous = m_suppressTreeEvents;
    m_suppressTreeEvents = true;
    HTREEITEM item = nullptr;
    if (m_currentSectionNumber >= 1
        && (m_sectionFilter.empty()
            || isSectionVisible(m_currentSectionNumber))) {
        item = treeItemForSection(m_currentSectionNumber);
    }
    if (item) {
        expandTreeBranch(m_sectionTree, item);
        TreeView_SelectItem(m_sectionTree, item);
        TreeView_EnsureVisible(m_sectionTree, item);
    } else {
        TreeView_SelectItem(m_sectionTree, nullptr);
    }
    m_suppressTreeEvents = previous;
}

RenderOptions MainWindow::renderOptions() const {
    RenderOptions options;
    if (m_settings) {
        options.showArabic = m_settings->showArabic;
        options.showTranslation = m_settings->showTranslation;
        options.arabicSize = m_settings->arabicSize;
        options.translationSize = m_settings->translationSize;
        options.translationLanguage = m_settings->contentLanguage;
    }
    options.systemFace = m_systemFace;
    options.arabicFace = L"Tahoma";
    if (m_reader) {
        RECT rc{};
        if (GetClientRect(m_reader, &rc) && rc.right > rc.left) {
            options.wrapWidth =
                std::max(120, static_cast<int>(rc.right - rc.left) - 4);
        }
    }
    return options;
}

int MainWindow::currentHadithFromCaret() const {
    if (!m_reader || !m_hasBook) return 0;
    CHARRANGE range{0, 0};
    SendMessageW(m_reader, EM_EXGETSEL, 0,
                 reinterpret_cast<LPARAM>(&range));
    return m_document.hadithAtPosition(range.cpMin);
}

void MainWindow::updateHadithFromCaret() {
    if (!m_hasSection || !m_reader || m_suppressSelection) return;
    const int hadith = currentHadithFromCaret();
    if (hadith > 0 && hadith != m_currentHadith) {
        m_currentHadith = hadith;
        if (m_settings && m_settings->openLastPosition) {
            m_settings->lastBook = m_currentBookNumber;
            m_settings->lastSection = m_currentSectionNumber;
            m_settings->lastHadith = hadith;
        }
        updateSectionHeader();
        updateStatusBar();
    }
}

bool MainWindow::ensureBookLoaded(int book) {
    if (!m_data) return false;
    if (m_hasBook && m_currentBookNumber == book) return true;
    book = std::clamp(book, 1, HadithData::bookCount());
    if (!m_data->bookInfo(book)) return false;
    m_currentBookNumber = book;
    m_hasBook = true;
    m_hasSection = false;
    m_currentSection = Section{};
    m_currentSectionNumber = 0;
    m_loadedChunks = 0;
    m_bookSections.clear();
    for (const SectionInfo &info : m_data->sections()) {
        if (info.book == book) m_bookSections.push_back(&info);
    }
    std::sort(m_bookSections.begin(), m_bookSections.end(),
              [](const SectionInfo *a, const SectionInfo *b) {
                  return a->number < b->number;
              });
    populateSectionTree();
    if (m_bookCombo) {
        SendMessageW(m_bookCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(book - 1), 0);
    }
    return !m_bookSections.empty();
}

int MainWindow::findSectionForHadith(int book, int hadith) const {
    return m_data ? m_data->sectionForHadith(book, hadith) : 0;
}

int MainWindow::firstNonEmptySection() const {
    for (size_t i = 0; i < m_bookSections.size(); ++i) {
        if (m_bookSections[i] && m_bookSections[i]->hadithCount > 0) {
            return static_cast<int>(i) + 1;
        }
    }
    return m_bookSections.empty() ? 0 : 1;
}

std::wstring MainWindow::bookTitle(int book) const {
    if (m_data) {
        const BookInfo *info = m_data->bookInfo(book);
        if (info) {
            return std::to_wstring(info->number) + L". "
                + wide(info->titleFor(contentLanguage()));
        }
    }
    return tr(L"Сборник ", L"Collection ") + std::to_wstring(book);
}

void MainWindow::openSection(int sectionNumber, int targetHadith,
                             const std::wstring &queryText,
                             bool highlightBlock) {
    if (!m_hasBook || !m_data) return;
    const int totalSections = static_cast<int>(m_bookSections.size());
    if (totalSections <= 0) return;
    sectionNumber = std::clamp(sectionNumber, 1, totalSections);
    const SectionInfo *sectionInfo = m_bookSections[static_cast<size_t>(sectionNumber - 1)];
    if (!sectionInfo) return;
    const int totalChunks =
        m_data->sectionChunkCount(m_currentBookNumber, sectionInfo->number);
    if (totalChunks <= 0) return;
    int hadith = 0;
    int targetChunk = 0;
    if (sectionInfo->hadithCount > 0 && sectionInfo->firstHadith > 0) {
        hadith = std::clamp(targetHadith, sectionInfo->firstHadith,
                            sectionInfo->lastHadith);
        const int relative = hadith - sectionInfo->firstHadith;
        targetChunk = relative / IDR_DATA_HADITHS_PER_CHUNK;
    }
    targetChunk = std::clamp(targetChunk, 0, totalChunks - 1);
    Section fresh;
    for (int chunkIndex = 0; chunkIndex <= targetChunk; ++chunkIndex) {
        Section part;
        std::string loadError;
        if (!m_data->loadSectionChunk(m_currentBookNumber, sectionInfo->number,
                                      chunkIndex, part, &loadError)) {
            const std::wstring message =
                tr(L"Не удалось загрузить раздел ",
                   L"Could not load section ")
                + std::to_wstring(sectionInfo->number) + L".\n"
                + (loadError.empty() ? std::wstring() : wide(loadError));
            const std::wstring title = brandTitle();
            MessageBoxW(m_hwnd, message.c_str(), title.c_str(),
                        MB_OK | MB_ICONERROR);
            return;
        }
        if (chunkIndex == 0) {
            fresh.number = part.number;
            fresh.title = part.title;
            fresh.arabicTitle = part.arabicTitle;
            fresh.localizedTitles = part.localizedTitles;
            fresh.depth = part.depth;
            fresh.hadiths.reserve(
                static_cast<size_t>(std::max(0, sectionInfo->hadithCount)));
        }
        fresh.hadiths.insert(fresh.hadiths.end(),
                             std::make_move_iterator(part.hadiths.begin()),
                             std::make_move_iterator(part.hadiths.end()));
    }
    m_currentSection = std::move(fresh);
    m_loadedChunks = targetChunk + 1;
    const Section &section = m_currentSection;

    if (!section.hadiths.empty()) {
        hadith = std::clamp(targetHadith, section.hadiths.front().n,
                            section.hadiths.back().n);
        bool found = false;
        for (const Hadith &item : section.hadiths) {
            if (item.n == hadith) {
                found = true;
                break;
            }
        }
        if (!found) hadith = section.hadiths.front().n;
    } else {
        hadith = 0;
    }

    m_currentSectionNumber = sectionNumber;
    m_currentHadith = hadith;
    m_hasSection = true;

    const RenderOptions options = renderOptions();
    m_lastWrapWidth = options.wrapWidth;
    m_document = buildRenderDocument(section, options);
    m_highlightSection = 0;
    m_highlightHadith = 0;
    m_highlightQuery.clear();

    m_suppressSelection = true;
    applyRenderDocument(m_document, options);
    if (hadith > 0) {
        if (!queryText.empty()) {
            m_highlightSection = sectionNumber;
            m_highlightHadith = hadith;
            m_highlightQuery = queryText;
            highlightQuery(m_reader, m_document, hadith,
                           queryWordsWide(queryText));
        } else if (highlightBlock) {
            highlightHadithBlock(m_reader, m_document, hadith);
        } else {
            focusHadith(m_reader, m_document, hadith);
        }
    } else if (m_reader) {
        CHARRANGE start{0, 0};
        SendMessageW(m_reader, EM_EXSETSEL, 0,
                     reinterpret_cast<LPARAM>(&start));
        SendMessageW(m_reader, EM_SCROLLCARET, 0, 0);
    }
    m_suppressSelection = false;

    if (m_settings) {
        m_settings->lastBook = m_currentBookNumber;
        m_settings->lastSection = sectionNumber;
        m_settings->lastHadith = std::max(1, hadith);
    }

    updateSectionHeader();
    updateSectionNavButtons();
    if (!m_sectionFilter.empty() && !isSectionVisible(sectionNumber)
        && m_sectionFilterEdit) {
        applySectionFilter(L"", true);
    } else {
        refreshSectionTreeSelection();
    }
    refreshWindowTitle();
    updateStatusBar();
    saveSettings();
    PostMessageW(m_hwnd, kLazyLoadMessage, 0, 0);
}

void MainWindow::openHadith(int book, int hadith,
                            const std::wstring &queryText,
                            bool highlightBlock) {
    if (!m_data) return;
    book = std::clamp(book, 1, HadithData::bookCount());
    if (!ensureBookLoaded(book)) return;
    const BookInfo *info = m_data->bookInfo(book);
    const int maxHadith = info && info->hadithCount > 0 ? info->hadithCount : 1;
    hadith = std::clamp(hadith, 1, maxHadith);
    int section = findSectionForHadith(book, hadith);
    if (section <= 0) {
        section = firstNonEmptySection();
    }
    if (section <= 0) return;
    openSection(section, hadith, queryText, highlightBlock);
}

void MainWindow::openBook(int book, int targetHadith,
                          const std::wstring &highlightQuery,
                          bool highlightBlock) {
    openHadith(book, targetHadith, highlightQuery, highlightBlock);
}

int MainWindow::adjacentSection(int delta) const {
    if (!m_hasBook) return 0;
    const int total = static_cast<int>(m_bookSections.size());
    if (total <= 0) return 0;
    return std::clamp(m_currentSectionNumber + delta, 1, total);
}

void MainWindow::navigateSection(int delta) {
    if (!m_hasBook) return;
    const int target = adjacentSection(delta);
    if (target <= 0 || target == m_currentSectionNumber) return;
    int hadith = 0;
    const size_t index = static_cast<size_t>(target - 1);
    if (index < m_bookSections.size() && m_bookSections[index]) {
        hadith = m_bookSections[index]->firstHadith;
    }
    openSection(target, hadith, L"", false);
}

void MainWindow::rerender(bool preservePosition) {
    if (!m_hasSection) return;
    const Section *section = currentSection();
    if (!section) return;
    const int keepHadith = preservePosition ? std::max(0, m_currentHadith) : 1;
    const RenderOptions options = renderOptions();
    m_lastWrapWidth = options.wrapWidth;
    m_document = buildRenderDocument(*section, options);
    m_suppressSelection = true;
    applyRenderDocument(m_document, options);
    if (m_highlightHadith > 0 && m_highlightHadith == keepHadith
        && !m_highlightQuery.empty()) {
        highlightQuery(m_reader, m_document, keepHadith,
                       queryWordsWide(m_highlightQuery));
    } else if (keepHadith > 0) {
        focusHadith(m_reader, m_document, keepHadith);
    }
    m_suppressSelection = false;
    updateSectionHeader();
    updateStatusBar();
    saveSettings();
}

bool MainWindow::appendNextSectionChunk() {
    if (!m_data || !m_hasSection || !m_reader) return false;
    const int totalChunks = m_data->sectionChunkCount(
        m_currentBookNumber, m_currentSectionNumber);
    if (m_loadedChunks >= totalChunks) return false;
    const RenderOptions options = renderOptions();
    if (options.wrapWidth != m_lastWrapWidth) {
        rerender(true);
        return false;
    }
    Section chunk;
    std::string error;
    if (!m_data->loadSectionChunk(m_currentBookNumber, m_currentSectionNumber,
                                  m_loadedChunks, chunk, &error)) {
        return false;
    }
    const int oldLength = static_cast<int>(m_document.text.size());
    RenderDocument chunkDocument = buildRenderDocument(chunk, options);
    appendDocumentToRichEdit(m_reader, chunkDocument, options, oldLength);
    appendRenderDocument(m_document, chunkDocument);
    m_currentSection.hadiths.insert(
        m_currentSection.hadiths.end(),
        std::make_move_iterator(chunk.hadiths.begin()),
        std::make_move_iterator(chunk.hadiths.end()));
    ++m_loadedChunks;
    return true;
}

void MainWindow::maybeLoadMoreHadiths() {
    if (!m_data || !m_hasSection || !m_reader || m_tabIndex != 0) return;
    const int totalChunks = m_data->sectionChunkCount(
        m_currentBookNumber, m_currentSectionNumber);
    if (m_loadedChunks >= totalChunks) return;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (!GetScrollInfo(m_reader, SB_VERT, &info)) return;
    if (info.nPage == 0 || info.nMax <= static_cast<int>(info.nPage)) {
        if (appendNextSectionChunk()) {
            PostMessageW(m_hwnd, kLazyLoadMessage, 0, 0);
        }
        return;
    }
    if (static_cast<int>(info.nPos) + static_cast<int>(info.nPage) + 3
        >= info.nMax) {
        appendNextSectionChunk();
    }
}

void MainWindow::showGotoDialog() {
    if (!m_data || !m_settings) return;
    DialogHost host{m_instance, m_hwnd, m_settings, m_data};
    GotoRequest request;
    request.book = m_currentBookNumber > 0 ? m_currentBookNumber : 1;
    request.hadith = m_currentHadith > 0 ? m_currentHadith : 1;
    if (::showGotoDialog(host, request.book, request.hadith, request)) {
        openHadith(request.book, request.hadith, L"", true);
        if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
    }
}

void MainWindow::showSettingsDialog() {
    if (!m_data || !m_settings) return;
    DialogHost host{m_instance, m_hwnd, m_settings, m_data};
    const AppSettings before = *m_settings;
    if (!::showSettingsDialog(host)) return;
    m_settings->clamp();
    const bool languageChanged =
        before.language != m_settings->language;
    const bool contentChanged =
        before.contentLanguage != m_settings->contentLanguage;
    const bool changed =
        before.showArabic != m_settings->showArabic
        || before.showTranslation != m_settings->showTranslation
        || before.arabicSize != m_settings->arabicSize
        || before.translationSize != m_settings->translationSize
        || contentChanged;
    setUiLanguage(m_settings->language);
    saveSettings();
    if (languageChanged) {
        applyLocalization();
        layout();
    }
    updateReadingCombos();
    updateMenuChecks();
    if (changed || languageChanged) rerender(true);
    if (languageChanged) layout();
    saveSettings();
}

void MainWindow::openRandomHadith() {
    if (!m_data) return;
    int total = 0;
    for (const BookInfo &info : m_data->books()) {
        total += std::max(0, info.hadithCount);
    }
    if (total <= 0) return;
    std::uniform_int_distribution<int> dist(1, total);
    int pick = dist(m_rng);
    int book = 1;
    int hadith = 1;
    for (const BookInfo &info : m_data->books()) {
        const int count = std::max(0, info.hadithCount);
        if (pick <= count) {
            book = info.number;
            hadith = pick;
            break;
        }
        pick -= count;
    }
    if (m_tabIndex != 0) showTab(0, false);
    openHadith(book, hadith, L"", true);
    if (m_reader) SetFocus(m_reader);
}

void MainWindow::runSearchExample(const std::wstring &query) {
    if (!m_searchEdit) return;
    SetWindowTextW(m_searchEdit, query.c_str());
    doSearch();
    if (m_searchList) SetFocus(m_searchList);
}

DWORD WINAPI MainWindow::searchThreadProc(LPVOID param) {
    SearchJob *job = reinterpret_cast<SearchJob *>(param);
    if (!job || !job->window) return 0;
    MainWindow *window = job->window;
    job->ok = window->m_search.search(
        job->query, job->languageIndex, job->results, &job->error,
        &job->cancelled, [window](int step, int total) {
            if (window->m_hwnd) {
                PostMessageW(window->m_hwnd, kSearchProgressMessage,
                             static_cast<WPARAM>(step),
                             static_cast<LPARAM>(total));
            }
        });
    if (window->m_hwnd) {
        PostMessageW(window->m_hwnd, kSearchDoneMessage, 0,
                     reinterpret_cast<LPARAM>(job));
    }
    return 0;
}

void MainWindow::cancelSearch() {
    if (!m_searchJob) return;
    m_searchJob->cancelled.store(true);
    if (m_searchButton) {
        EnableWindow(m_searchButton, FALSE);
    }
}

void MainWindow::finishSearch(SearchJob *job) {
    if (!job) return;
    if (m_searchThread) {
        CloseHandle(m_searchThread);
        m_searchThread = nullptr;
    }
    if (job != m_searchJob) {
        delete job;
        return;
    }
    m_searchJob = nullptr;
    if (m_searchButton) {
        EnableWindow(m_searchButton, TRUE);
        const std::wstring buttonText = tr(L"Найти", L"Search");
        SetWindowTextW(m_searchButton, buttonText.c_str());
    }
    const bool cancelled = job->cancelled.load();
    if (!cancelled && job->ok) {
        m_lastSearchQuery = job->queryWide;
        m_lastSearchQueryUtf8 = job->query;
        m_searchResults = std::move(job->results);
        const int total = static_cast<int>(m_searchResults.size());
        m_suppressTreeEvents = true;
        ListView_DeleteAllItems(m_searchList);
        if (m_hasVirtualSearchList) {
            ListView_SetItemCountEx(m_searchList, total,
                                    LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
            InvalidateRect(m_searchList, nullptr, TRUE);
        }
        m_suppressTreeEvents = false;
        updateSearchColumns();
        setSearchState(total == 0 ? SearchState::Empty
                                  : SearchState::Found);
    } else if (cancelled) {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        m_lastSearchQuery.clear();
        m_lastSearchQueryUtf8.clear();
        setSearchState(SearchState::Idle);
    } else {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        setSearchState(SearchState::Idle);
        const std::wstring message = tr(L"Не удалось выполнить поиск.\n",
                                        L"Could not run the search.\n")
            + (job->error.empty() ? std::wstring() : wide(job->error));
        const std::wstring title = brandTitle();
        MessageBoxW(m_hwnd, message.c_str(), title.c_str(),
                    MB_OK | MB_ICONERROR);
    }
    delete job;
}

void MainWindow::doSearch() {
    if (!m_searchEdit || !m_searchList) return;
    if (m_searchJob) {
        cancelSearch();
        return;
    }
    const std::wstring query = trimWide(controlText(m_searchEdit));
    if (query.empty()) {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        m_lastSearchQuery.clear();
        m_lastSearchQueryUtf8.clear();
        setSearchState(SearchState::Idle);
        SetFocus(m_searchEdit);
        return;
    }
    const int sel = static_cast<int>(
        SendMessageW(m_searchLanguage, CB_GETCURSEL, 0, 0));
    const int languageIndex = sel == 1 ? 1 : (sel == 2 ? -1 : 0);
    SearchJob *job = new SearchJob;
    job->window = this;
    job->query = utf8(query);
    job->queryWide = query;
    job->languageIndex = languageIndex;
    m_searchJob = job;
    m_searchResults.clear();
    ListView_SetItemCountEx(m_searchList, 0, 0);
    setSearchState(SearchState::Running);
    if (m_searchButton) {
        const std::wstring cancelText = tr(L"Отмена", L"Cancel");
        SetWindowTextW(m_searchButton, cancelText.c_str());
        EnableWindow(m_searchButton, TRUE);
    }
    m_searchThread = CreateThread(nullptr, 0, &MainWindow::searchThreadProc,
                                  job, 0, nullptr);
    if (!m_searchThread) {
        m_searchJob = nullptr;
        delete job;
        if (m_searchButton) {
            const std::wstring buttonText = tr(L"Найти", L"Search");
            SetWindowTextW(m_searchButton, buttonText.c_str());
        }
        setSearchState(SearchState::Idle);
        const std::wstring message = tr(
            L"Не удалось запустить поиск.\n"
            L"Закройте программу и запустите её снова.",
            L"Could not start the search.\n"
            L"Close the program and start it again.");
        const std::wstring title = brandTitle();
        MessageBoxW(m_hwnd, message.c_str(), title.c_str(),
                    MB_OK | MB_ICONERROR);
    }
}

void MainWindow::activateSearchResult(int row) {
    if (!m_searchList || row < 0) return;
    int index = row;
    if (!m_hasVirtualSearchList) {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        if (!ListView_GetItem(m_searchList, &item)) return;
        index = static_cast<int>(item.lParam);
    }
    if (index < 0
        || index >= static_cast<int>(m_searchResults.size())) {
        return;
    }
    const SearchResult result = m_searchResults[static_cast<size_t>(index)];
    const std::wstring query = m_lastSearchQuery;
    showTab(0, false);
    openHadith(result.book, result.hadith, query, false);
    if (m_reader) SetFocus(m_reader);
}

void MainWindow::executeCommand(int id) {
    if (!m_settings) return;
    switch (id) {
    case IDM_PREV_BOOK:
        if (m_currentBookNumber > 1) {
            openHadith(m_currentBookNumber - 1, 1, L"");
            if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        }
        break;
    case IDM_NEXT_BOOK:
        if (m_currentBookNumber > 0
            && m_currentBookNumber < HadithData::bookCount()) {
            openHadith(m_currentBookNumber + 1, 1, L"");
            if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        }
        break;
    case IDM_PREV_SECTION:
        navigateSection(-1);
        if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        break;
    case IDM_NEXT_SECTION:
        navigateSection(1);
        if (m_tabIndex == 0 && m_reader) SetFocus(m_reader);
        break;
    case IDM_RANDOM_HADITH:
        openRandomHadith();
        break;
    case IDM_GOTO_HADITH:
        showGotoDialog();
        break;
    case IDM_EXIT:
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
        break;
    case IDM_SETTINGS:
        showSettingsDialog();
        break;
    case IDM_VIEW_ARABIC:
    case IDM_VIEW_TRANSLATION: {
        bool arabic = m_settings->showArabic;
        bool translation = m_settings->showTranslation;
        if (id == IDM_VIEW_ARABIC) arabic = !arabic;
        else translation = !translation;
        if (!arabic && !translation) {
            MessageBeep(MB_OK);
            updateMenuChecks();
            break;
        }
        if (arabic != m_settings->showArabic
            || translation != m_settings->showTranslation) {
            m_settings->showArabic = arabic;
            m_settings->showTranslation = translation;
            updateReadingCombos();
            updateMenuChecks();
            rerender(true);
        }
        break;
    }
    case IDM_FOCUS_SEARCH:
        showTab(1, true);
        if (m_searchEdit) {
            SetFocus(m_searchEdit);
            SendMessageW(m_searchEdit, EM_SETSEL, 0, -1);
        }
        break;
    case IDM_ABOUT_BOOKS: {
        DialogHost host{m_instance, m_hwnd, m_settings, m_data};
        showAboutBooksDialog(host);
        break;
    }
    case IDM_ABOUT: {
        DialogHost host{m_instance, m_hwnd, m_settings, m_data};
        showAboutDialog(host);
        break;
    }
    default:
        break;
    }
}

void MainWindow::saveSettings() {
    if (!m_settings || m_settingsPath.empty()) return;
    std::wstring error;
    if (m_settings->save(m_settingsPath, &error)) return;
    const std::wstring message =
        tr(L"Не удалось сохранить параметры:\n",
           L"Could not save settings:\n")
        + m_settingsPath + L"\n\n" + error;
    const std::wstring title = brandTitle();
    MessageBoxW(m_hwnd, message.c_str(), title.c_str(),
                MB_OK | MB_ICONERROR);
}

void MainWindow::saveWindowState() {
    if (!m_hwnd || !m_settings) return;
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    RECT rect{};
    bool maximized = false;
    if (GetWindowPlacement(m_hwnd, &placement)) {
        maximized = placement.showCmd == SW_SHOWMAXIMIZED;
        if (placement.showCmd == SW_SHOWMINIMIZED
            || placement.showCmd == SW_SHOWMAXIMIZED) {
            rect = placement.rcNormalPosition;
        } else if (!GetWindowRect(m_hwnd, &rect)) {
            rect = placement.rcNormalPosition;
        }
    } else if (!GetWindowRect(m_hwnd, &rect)) {
        return;
    }
    const int width = rect.right - rect.left;
    const int height = rect.bottom - rect.top;
    const int dpi = m_dpi > 0 ? m_dpi : 96;
    if (MulDiv(width, 96, dpi) >= 720 && MulDiv(height, 96, dpi) >= 560) {
        m_settings->windowSaved = true;
        m_settings->windowX = MulDiv(rect.left, 96, dpi);
        m_settings->windowY = MulDiv(rect.top, 96, dpi);
        m_settings->windowW = MulDiv(width, 96, dpi);
        m_settings->windowH = MulDiv(height, 96, dpi);
        m_settings->windowMaximized = maximized;
    }
    m_settings->activeTab = m_tabIndex;
    saveSettings();
}

LRESULT MainWindow::handleNotify(LPARAM lParam) {
    NMHDR *header = reinterpret_cast<NMHDR *>(lParam);
    if (!header) return 0;
    if (header->hwndFrom == m_tab && header->code == TCN_SELCHANGE) {
        showTab(TabCtrl_GetCurSel(m_tab), true);
        return 0;
    }
    if (header->hwndFrom == m_sectionTree) {
        if (header->code == TVN_SELCHANGEDW) {
            if (m_suppressTreeEvents) return 0;
            auto *changed = reinterpret_cast<NMTREEVIEWW *>(lParam);
            HTREEITEM item = changed ? changed->itemNew.hItem : nullptr;
            if (!item) return 0;
            TVITEMW tv{};
            tv.mask = TVIF_PARAM;
            tv.hItem = item;
            if (!TreeView_GetItem(m_sectionTree, &tv)) return 0;
            const int section = static_cast<int>(tv.lParam);
            if (section > 0 && section != m_currentSectionNumber) {
                openSection(section, 0, L"", false);
            }
            return 0;
        }
        return 0;
    }
    if (header->hwndFrom == m_searchList) {
        if (header->code == LVN_GETDISPINFOW) {
            auto *disp = reinterpret_cast<NMLVDISPINFOW *>(lParam);
            const int row = disp ? disp->item.iItem : -1;
            if (!disp || row < 0
                || row >= static_cast<int>(m_searchResults.size())) {
                return 0;
            }
            if (disp->item.mask & LVIF_TEXT) {
                const SearchResult &result =
                    m_searchResults[static_cast<size_t>(row)];
                const int col = disp->item.iSubItem;
                std::wstring text;
                if (col == 0) {
                    const BookInfo *info =
                        m_data ? m_data->bookInfo(result.book) : nullptr;
                    text = info
                        ? wide(info->titleFor(contentLanguage()))
                        : tr(L"Сборник ", L"Collection ")
                            + std::to_wstring(result.book);
                } else if (col == 1) {
                    text = std::to_wstring(result.hadith);
                } else if (col == 2) {
                    text = searchResultLanguageLabel(result);
                } else {
                    const bool arabic = result.languageIndex == 1;
                    text = arabic
                        ? sanitizeArabicText(wide(result.snippet))
                        : sanitizeTranslationText(wide(result.snippet),
                                                  result.languageKey);
                }
                if (col >= 0 && col < 4) {
                    m_searchDispText[col] = std::move(text);
                    disp->item.pszText =
                        const_cast<wchar_t *>(m_searchDispText[col].c_str());
                }
            }
            return 0;
        }
        if (header->code == NM_DBLCLK) {
            const int row =
                ListView_GetNextItem(m_searchList, -1, LVNI_SELECTED);
            if (row >= 0) activateSearchResult(row);
            return 0;
        }
        if (header->code == LVN_KEYDOWN) {
            auto *key = reinterpret_cast<NMLVKEYDOWN *>(lParam);
            if (key->wVKey == VK_RETURN) {
                const int row =
                    ListView_GetNextItem(m_searchList, -1, LVNI_SELECTED);
                if (row >= 0) activateSearchResult(row);
            }
            return 0;
        }
        return 0;
    }
    if (header->hwndFrom == m_searchExamplesLink
        && (header->code == NM_CLICK || header->code == NM_RETURN)) {
        auto *link = reinterpret_cast<NMLINK *>(lParam);
        if (link) {
            const int index = link->item.iLink;
            if (index >= 0 && index < 3) {
                runSearchExample(searchExampleQuery(index));
            }
        }
        return 0;
    }
    if (header->hwndFrom == m_reader) {
        if (header->code == EN_SELCHANGE) {
            updateHadithFromCaret();
            return 0;
        }
        return 0;
    }
    return 0;
}

LRESULT MainWindow::handleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        return onCreate() ? 0 : -1;
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        wchar_t className[64] = L"";
        if (control) GetClassNameW(control, className, 64);
        const bool windowBackground =
            message == WM_CTLCOLOREDIT
            || _wcsnicmp(className, L"RICHEDIT", 8) == 0
            || _wcsicmp(className, L"EDIT") == 0;
        if (windowBackground) {
            SetBkMode(dc, OPAQUE);
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(
                control && !IsWindowEnabled(control)
                    ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
            return reinterpret_cast<LRESULT>(
                GetSysColorBrush(COLOR_WINDOW));
        }
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    }
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetStockObject(NULL_BRUSH));
    }
    case WM_SIZE:
        onSize(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case kLazyLoadMessage:
        maybeLoadMoreHadiths();
        return 0;
    case kSearchProgressMessage:
        return 0;
    case kSearchDoneMessage:
        finishSearch(reinterpret_cast<SearchJob *>(lParam));
        return 0;
    case WM_TIMER:
        if (wParam == 1) {
            KillTimer(m_hwnd, 1);
            if (m_hasBook && m_currentSectionNumber > 0 && m_tabIndex == 0) {
                const RenderOptions options = renderOptions();
                if (options.wrapWidth != m_lastWrapWidth) rerender(true);
            }
            return 0;
        }
        break;
    case WM_GETMINMAXINFO: {
        auto *info = reinterpret_cast<MINMAXINFO *>(lParam);
        info->ptMinTrackSize.x = m_minTrackWidth;
        info->ptMinTrackSize.y = m_minTrackHeight;
        return 0;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int notification = HIWORD(wParam);
        if (id == IDC_SECTION_FILTER && notification == EN_CHANGE) {
            if (!m_suppressFilterEvents && m_sectionFilterEdit) {
                applySectionFilter(controlText(m_sectionFilterEdit), false);
            }
            return 0;
        }
        if (id == IDC_SECTION_FILTER_ACTIVATE) {
            if (!m_visibleSections.empty()) {
                openSection(m_visibleSections.front(), 0, L"", false);
                if (m_reader) SetFocus(m_reader);
            }
            return 0;
        }
        if (id == IDC_READ_PREV && notification == BN_CLICKED) {
            navigateSection(-1);
            if (m_reader) SetFocus(m_reader);
            return 0;
        }
        if (id == IDC_READ_NEXT && notification == BN_CLICKED) {
            navigateSection(1);
            if (m_reader) SetFocus(m_reader);
            return 0;
        }
        if (id == IDC_BOOK_COMBO && notification == CBN_SELCHANGE) {
            const int sel = static_cast<int>(
                SendMessageW(m_bookCombo, CB_GETCURSEL, 0, 0));
            const int book = sel + 1;
            if (book >= 1 && book <= HadithData::bookCount()
                && book != m_currentBookNumber) {
                openHadith(book, 1, L"");
                if (m_reader) SetFocus(m_reader);
            }
            return 0;
        }
        if (id == IDC_SEARCH_LANGUAGE && notification == CBN_SELCHANGE) {
            if (!m_lastSearchQuery.empty()
                && trimWide(controlText(m_searchEdit)) == m_lastSearchQuery
                && !m_searchJob) {
                doSearch();
            }
            return 0;
        }
        if (id == IDC_SEARCH_BUTTON && notification == BN_CLICKED) {
            if (m_searchJob) cancelSearch();
            else doSearch();
            return 0;
        }
        if (id >= IDM_PREV_BOOK && id <= IDM_ABOUT) {
            executeCommand(id);
            return 0;
        }
        break;
    }
    case WM_NOTIFY:
        return handleNotify(lParam);
    case WM_CLOSE:
        DestroyWindow(m_hwnd);
        return 0;
    case WM_DESTROY:
        onDestroy();
        PostQuitMessage(0);
        return 0;
    default:
        if (message == showWindowMessage() && message != 0) {
            if (IsIconic(m_hwnd)) ShowWindow(m_hwnd, SW_RESTORE);
            else ShowWindow(m_hwnd, SW_SHOW);
            SetForegroundWindow(m_hwnd);
            return 0;
        }
        break;
    }
    return DefWindowProcW(m_hwnd, message, wParam, lParam);
}
