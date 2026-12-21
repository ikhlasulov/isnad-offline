#include "mainwindow.h"

#include "data_ids.h"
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

const wchar_t *const kWindowTitle = L"Иснад";
const UINT kSearchDoneMessage = WM_APP + 42;
const UINT kSearchProgressMessage = WM_APP + 43;
const UINT kLazyLoadMessage = WM_APP + 41;

const wchar_t *const kSearchHelpText =
    L"Несколько слов через пробел — найдутся все, в любом порядке.\r\n"
    L"Регистр и ё/е не важны. Часть слова тоже подойдёт: "
    L"«милость» найдёт «Милостивый».\r\n"
    L"Арабский текст ищется без учёта огласовок и татвиля.";
const wchar_t *const kSearchExamples[3] = {L"милость", L"терпение",
                                           L"Аллах"};
const wchar_t *const kSearchLanguageItems[3] = {L"Русский", L"Арабский",
                                                L"Оба языка"};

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
}

void setButtonChecked(HWND control, bool checked) {
    if (!control) return;
    SendMessageW(control, BM_SETCHECK,
                 checked ? BST_CHECKED : BST_UNCHECKED, 0);
}

std::wstring layerSummary(bool arabic, bool translation) {
    std::wstring summary;
    auto add = [&summary](const wchar_t *label) {
        if (!summary.empty()) summary += L", ";
        summary += label;
    };
    if (arabic) add(L"арабский");
    if (translation) add(L"перевод");
    return summary;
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

void addListColumn(HWND list, int index, const wchar_t *title, int width) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT | LVCF_SUBITEM;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    column.fmt = LVCFMT_LEFT;
    column.iSubItem = index;
    ListView_InsertColumn(list, index, &column);
}

void addListRow(HWND list, int row, const std::vector<std::wstring> &values) {
    if (!list || values.empty()) return;
    LVITEMW item{};
    item.mask = LVIF_TEXT;
    item.iItem = row;
    item.iSubItem = 0;
    item.pszText = const_cast<wchar_t *>(values[0].c_str());
    ListView_InsertItem(list, &item);
    for (size_t i = 1; i < values.size(); ++i) {
        ListView_SetItemText(list, row, static_cast<int>(i),
                             const_cast<wchar_t *>(values[i].c_str()));
    }
}

std::wstring hadithWord(int count) {
    const int mod100 = count % 100;
    const int mod10 = count % 10;
    if (mod100 >= 11 && mod100 <= 14) return L"хадисов";
    if (mod10 == 1) return L"хадис";
    if (mod10 >= 2 && mod10 <= 4) return L"хадиса";
    return L"хадисов";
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

// Asks the window to check whether more hadiths should be lazily loaded when
// the reading control is scrolled or navigated with the keyboard.
LRESULT CALLBACK readerSubclassProc(HWND hwnd, UINT message, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR idSubClass,
                                    DWORD_PTR) {
    if (message == WM_VSCROLL || message == WM_MOUSEWHEEL
        || message == WM_KEYDOWN || message == WM_LBUTTONUP) {
        PostMessageW(GetParent(hwnd), kLazyLoadMessage, 0, 0);
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, &readerSubclassProc, idSubClass);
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
    wc.hbrBackground = nullptr;
    wc.lpszClassName = className();
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    HMENU menu = LoadMenuW(m_instance, MAKEINTRESOURCEW(IDR_MAINMENU));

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
    if (screen) ReleaseDC(nullptr, screen);

    m_hwnd = CreateWindowExW(
        0, className(), kWindowTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, x,
        y, width, height, nullptr, menu, m_instance, this);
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
    populateBookCombo();
    populateSearchLanguage();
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
    if (m_titleFont && m_titleFont != m_font) DeleteObject(m_titleFont);
    if (m_boldFont && m_boldFont != m_font && m_boldFont != m_titleFont) {
        DeleteObject(m_boldFont);
    }
    if (m_font
        && reinterpret_cast<HGDIOBJ>(m_font)
               != GetStockObject(DEFAULT_GUI_FONT)) {
        DeleteObject(m_font);
    }
    m_font = nullptr;
    m_boldFont = nullptr;
    m_titleFont = nullptr;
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
    auto createButton = [this](int id, const wchar_t *text) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | BS_PUSHBUTTON,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };
    m_tab = CreateWindowExW(
        0, WC_TABCONTROLW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS, 0, 0, 0, 0,
        m_hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)),
        m_instance, nullptr);
    const wchar_t *tabTitles[2] = {L"Чтение", L"Поиск"};
    for (int i = 0; i < 2; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t *>(tabTitles[i]);
        TabCtrl_InsertItem(m_tab, i, &item);
    }
    TabCtrl_SetCurSel(m_tab, m_tabIndex);

    // Standard static control gives the tab pages an opaque system window
    // background without any custom painting.
    m_pagePanel = CreateWindowExW(
        0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | SS_WHITERECT, 0, 0, 0, 0,
        m_hwnd, nullptr, m_instance, nullptr);

    auto createStatic = [this](const wchar_t *text, DWORD style, int id = 0) {
        return CreateWindowExW(
            0, L"STATIC", text,
            WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0,
            m_hwnd,
            id ? reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)) : nullptr,
            m_instance, nullptr);
    };

    // Sidebar sections use a bold heading and a standard etched separator
    // instead of an extra group box, so the page stays clean and nothing
    // overlaps the content inside a section.
    auto createSection = [this, &createStatic](const wchar_t *text,
                                               HWND &rule) {
        HWND heading = createStatic(
            text, SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE);
        rule = createStatic(L"", SS_ETCHEDHORZ);
        return heading;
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

    auto createCheck = [this](int id, const wchar_t *text) {
        return CreateWindowExW(
            0, L"BUTTON", text,
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
                | BS_AUTOCHECKBOX,
            0, 0, 0, 0, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), m_instance,
            nullptr);
    };

    // Reading tab: sidebar ---------------------------------------------------
    m_lblBook = createStatic(L"Сборник:", SS_LEFT | SS_NOPREFIX
                                          | SS_CENTERIMAGE);
    m_bookCombo = createCombo(IDC_BOOK_COMBO);
    m_grpSections = createSection(L"Разделы сборника", m_ruleSections);
    m_sectionFilterEdit = createEdit(
        IDC_SECTION_FILTER, L"Фильтр: номер или название", 80, false);
    if (m_sectionFilterEdit) {
        SetWindowSubclass(m_sectionFilterEdit, &enterSubclassProc, 1,
                          IDC_SECTION_FILTER_ACTIVATE);
    }
    m_sectionCount = createStatic(L"Разделов: 0",
                                  SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                      | SS_ENDELLIPSIS,
                                  IDC_SECTION_COUNT);
    m_sectionList = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT
            | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SECTION_LIST)),
        m_instance, nullptr);
    ListView_SetExtendedListViewStyle(
        m_sectionList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    addListColumn(m_sectionList, 0, L"№", 44);
    addListColumn(m_sectionList, 1, L"Раздел", 200);
    addListColumn(m_sectionList, 2, L"Хадисов", 62);

    m_grpQuick = createSection(L"Быстрый переход", m_ruleQuick);
    m_quickHadith = createEdit(IDC_QUICK_HADITH, L"хадис", 5, true);
    if (m_quickHadith) {
        SetWindowSubclass(m_quickHadith, &enterSubclassProc, 1, IDC_QUICK_GO);
    }
    m_quickGo = createButton(IDC_QUICK_GO, L"Открыть");

    // Reading tab: main area ------------------------------------------------
    m_sectionTitle = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                          | SS_ENDELLIPSIS,
                                  IDC_SECTION_TITLE);
    m_sectionMeta = createStatic(L"", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                         | SS_ENDELLIPSIS,
                                 IDC_SECTION_META);
    m_btnPrevSection = createButton(IDC_READ_PREV, L"‹ Раздел");
    m_btnNextSection = createButton(IDC_READ_NEXT, L"Раздел ›");
    m_lblLayers =
        createStatic(L"Вид:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_LABEL_LAYERS);
    m_chkArabic = createCheck(IDC_CHECK_ARABIC, L"Арабский");
    m_chkTranslation = createCheck(IDC_CHECK_TRANSLATION, L"Перевод");
    m_readSeparator = createStatic(L"", SS_ETCHEDHORZ, IDC_READ_SEPARATOR);

    const RECT emptyReaderRect{0, 0, 0, 0};
    m_reader = createReaderWindow(emptyReaderRect, true);

    // Search tab: sidebar ---------------------------------------------------
    m_grpSearchSource = createSection(L"Где искать", m_ruleSearchSource);
    m_lblSearchLanguage = createStatic(
        L"Язык:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
        IDC_LABEL_SEARCH_LANGUAGE);
    m_searchLanguage = createCombo(IDC_SEARCH_LANGUAGE);
    m_grpSearchHow = createSection(L"Как искать", m_ruleSearchHow);
    m_searchHelp = createStatic(kSearchHelpText, SS_LEFT | SS_NOPREFIX,
                                IDC_SEARCH_HELP);
    m_grpSearchExamples =
        createSection(L"Примеры запросов", m_ruleSearchExamples);
    for (int i = 0; i < 3; ++i) {
        m_exampleButtons[i] =
            createButton(IDC_SEARCH_EXAMPLE1 + i, kSearchExamples[i]);
    }

    // Search tab: main area -------------------------------------------------
    m_lblQuery =
        createStatic(L"Найти:", SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE,
                     IDC_LABEL_QUERY);
    m_searchEdit =
        createEdit(IDC_SEARCH_EDIT, L"Слово или часть слова…", 200, false);
    if (m_searchEdit) {
        SetWindowSubclass(m_searchEdit, &enterSubclassProc, 1,
                          IDC_SEARCH_BUTTON);
    }
    m_searchButton = CreateWindowExW(
        0, L"BUTTON", L"Найти",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS
            | BS_DEFPUSHBUTTON,
        0, 0, 0, 0, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_SEARCH_BUTTON)),
        m_instance, nullptr);
    m_searchCount = createStatic(L"Введите запрос для поиска",
                                 SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE
                                     | SS_ENDELLIPSIS,
                                 IDC_SEARCH_COUNT);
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
    addListColumn(m_searchList, 0, L"Сборник", 170);
    addListColumn(m_searchList, 1, L"Хадис", 70);
    addListColumn(m_searchList, 2, L"Язык", 70);
    addListColumn(m_searchList, 3, L"Фрагмент", 400);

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
    SetWindowSubclass(reader, &readerSubclassProc, 2, 0);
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

    LOGFONTW titleLog = baseLog;
    titleLog.lfWeight = FW_BOLD;
    if (titleLog.lfHeight != 0) titleLog.lfHeight = titleLog.lfHeight * 4 / 3;
    m_titleFont = CreateFontIndirectW(&titleLog);
    if (!m_titleFont) m_titleFont = m_boldFont;

    HWND controls[] = {
        m_tab, m_status, m_lblBook, m_bookCombo, m_sectionFilterEdit,
        m_sectionCount, m_sectionList, m_quickHadith, m_quickGo,
        m_sectionTitle, m_sectionMeta, m_btnPrevSection, m_btnNextSection,
        m_lblLayers, m_chkArabic, m_chkTranslation, m_reader,
        m_lblSearchLanguage, m_searchLanguage, m_searchHelp, m_lblQuery,
        m_searchEdit, m_searchButton, m_searchCount, m_searchList,
    };
    for (HWND control : controls) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    HWND boldControls[] = {
        m_grpSections, m_grpQuick, m_grpSearchSource,
        m_grpSearchHow, m_grpSearchExamples,
    };
    for (HWND control : boldControls) {
        if (control) {
            SendMessageW(control, WM_SETFONT,
                         reinterpret_cast<WPARAM>(m_boldFont), TRUE);
        }
    }
    for (HWND control : m_exampleButtons) {
        if (control) {
            SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(m_font),
                         TRUE);
        }
    }
    if (m_sectionTitle) {
        SendMessageW(m_sectionTitle, WM_SETFONT,
                     reinterpret_cast<WPARAM>(m_titleFont), TRUE);
    }
}

void MainWindow::applyTabOrder() {
    // Rebuild the page z-order from bottom to top. The tab control window
    // covers the whole tab rectangle, so it sits at the very bottom with the
    // opaque page panel right above it; headings and labels go above the
    // panel, interactive controls on top. Keyboard traversal follows z-order
    // from top to bottom, so interactive controls are raised in reverse tab
    // order.
    std::vector<HWND> bottomToTop;
    auto add = [&bottomToTop](HWND w) {
        if (w) bottomToTop.push_back(w);
    };
    add(m_tab);
    add(m_pagePanel);
    add(m_ruleSections);
    add(m_ruleQuick);
    add(m_ruleSearchSource);
    add(m_ruleSearchHow);
    add(m_ruleSearchExamples);
    add(m_grpSections);
    add(m_grpQuick);
    add(m_grpSearchSource);
    add(m_grpSearchHow);
    add(m_grpSearchExamples);
    add(m_lblBook);
    add(m_sectionTitle);
    add(m_sectionMeta);
    add(m_sectionCount);
    add(m_readSeparator);
    add(m_lblLayers);
    add(m_lblQuery);
    add(m_lblSearchLanguage);
    add(m_searchHelp);
    add(m_searchCount);
    HWND interactive[] = {
        m_bookCombo, m_sectionFilterEdit, m_sectionList, m_quickHadith,
        m_quickGo, m_btnPrevSection, m_btnNextSection, m_chkArabic,
        m_chkTranslation, m_reader, m_searchEdit, m_searchLanguage,
        m_searchButton, m_exampleButtons[0], m_exampleButtons[1],
        m_exampleButtons[2], m_searchList,
    };
    for (auto it = std::rbegin(interactive); it != std::rend(interactive); ++it) {
        add(*it);
    }
    for (HWND control : bottomToTop) {
        SetWindowPos(control, HWND_TOP, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void MainWindow::updateTabVisibility() {
    const bool reading = m_tabIndex == 0;
    HWND readingControls[] = {
        m_lblBook, m_bookCombo, m_grpSections, m_ruleSections,
        m_sectionFilterEdit, m_sectionCount, m_sectionList, m_grpQuick,
        m_ruleQuick, m_quickHadith, m_quickGo, m_sectionTitle, m_sectionMeta,
        m_btnPrevSection, m_btnNextSection, m_lblLayers, m_chkArabic,
        m_chkTranslation, m_readSeparator, m_reader,
    };
    HWND searchControls[] = {
        m_grpSearchSource, m_ruleSearchSource, m_lblSearchLanguage,
        m_searchLanguage, m_grpSearchHow, m_ruleSearchHow, m_searchHelp,
        m_grpSearchExamples, m_ruleSearchExamples, m_exampleButtons[0],
        m_exampleButtons[1], m_exampleButtons[2], m_lblQuery, m_searchEdit,
        m_searchButton, m_searchCount, m_searchList,
    };
    for (HWND control : readingControls) {
        if (control) ShowWindow(control, reading ? SW_SHOW : SW_HIDE);
    }
    for (HWND control : searchControls) {
        if (control) ShowWindow(control, reading ? SW_HIDE : SW_SHOW);
    }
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
    const int tabY = sx(4);
    const int tabW = std::max(sx(100), width - tabX * 2);
    const int tabH = std::max(sx(100), height - statusHeight - tabY - sx(4));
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

    if (m_pagePanel) MoveWindow(m_pagePanel, cx, cy, cw, ch, TRUE);

    layoutReading(RECT{cx, cy, cx + cw, cy + ch});
    layoutSearch(RECT{cx, cy, cx + cw, cy + ch});
    updateReadingColumns();
    updateSearchColumns();

    m_minTrackWidth = sx(720);
    m_minTrackHeight = sx(560);
}

void MainWindow::layoutReading(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int titleFontHeight =
        dc ? measureFontHeight(dc, m_titleFont) : sx(22);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : fontHeight;
    const int label2W =
        dc ? measureTextWidth(dc, m_font, L"Вид:") + sx(6) : sx(38);
    const int checkGlyphW = GetSystemMetrics(SM_CXMENUCHECK) + sx(8);
    int checkW[2] = {sx(72), sx(68)};
    if (dc) {
        checkW[0] = measureTextWidth(dc, m_font, L"Арабский") + checkGlyphW;
        checkW[1] = measureTextWidth(dc, m_font, L"Перевод") + checkGlyphW;
    }
    if (dc) ReleaseDC(m_hwnd, dc);

    const int pad = sx(8);
    const int gap = sx(8);
    const int rowH = std::max(sx(22), fontHeight + sx(6));
    const int editH = rowH;
    const int btnH = std::max(sx(24), fontHeight + sx(9));
    const int ruleH = sx(2);
    const int sectionInset = headingH + sx(3) + ruleH + sx(6);
    const int labelH = fontHeight + sx(2);

    // Left sidebar: book choice, section filter/list and quick goto.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 26 / 100), sx(250),
                                 sx(320));
    const int sideTop = y + pad;
    const int sideBottom = y + h - pad;
    const int innerX = sideX;
    const int innerW = sideW;

    MoveWindow(m_lblBook, innerX, sideTop, innerW, labelH, TRUE);
    const int bookComboY = sideTop + labelH + sx(2);
    MoveWindow(m_bookCombo, innerX, bookComboY, innerW, sx(200), TRUE);

    const int quickH = sectionInset + editH;
    const int quickY = sideBottom - quickH;
    const int sectionsY = bookComboY + rowH + gap;
    const int sectionsBottom = quickY - gap;

    MoveWindow(m_grpSections, innerX, sectionsY, innerW, headingH, TRUE);
    MoveWindow(m_ruleSections, innerX, sectionsY + headingH + sx(3), innerW,
               ruleH, TRUE);
    const int filterY = sectionsY + sectionInset;
    MoveWindow(m_sectionFilterEdit, innerX, filterY, innerW, editH, TRUE);
    const int countY = filterY + editH + sx(4);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_sectionCount, innerX, countY, innerW, countH, TRUE);
    const int listY = countY + countH + sx(4);
    const int listH = std::max(sx(60), sectionsBottom - listY);
    MoveWindow(m_sectionList, innerX, listY, innerW, listH, TRUE);

    MoveWindow(m_grpQuick, innerX, quickY, innerW, headingH, TRUE);
    MoveWindow(m_ruleQuick, innerX, quickY + headingH + sx(3), innerW,
               ruleH, TRUE);
    const int qy = quickY + sectionInset;
    const int quickEditW = sx(84);
    int qx = innerX;
    MoveWindow(m_quickHadith, qx, qy, quickEditW, editH, TRUE);
    qx += quickEditW + sx(6);
    MoveWindow(m_quickGo, qx, qy + (editH - btnH) / 2,
               std::max(sx(52), innerX + innerW - qx), btnH, TRUE);

    // Main area: section header with navigation, reading options, reader.
    const int mainX = sideX + sideW + sx(10);
    const int mainW = std::max(sx(200), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int navW = sx(104);
    const int titleH = titleFontHeight + sx(2);
    const int metaH = fontHeight + sx(2);
    const int headerH = std::max(btnH, titleH + sx(1) + metaH);
    const int btnY = top + (headerH - btnH) / 2;
    const int nextX = rightEdge - navW;
    const int prevX = nextX - gap - navW;
    const int titleW = std::max(sx(100), prevX - gap - mainX);

    MoveWindow(m_sectionTitle, mainX, top, titleW, titleH, TRUE);
    MoveWindow(m_sectionMeta, mainX, top + titleH + sx(1), titleW, metaH, TRUE);
    MoveWindow(m_btnPrevSection, prevX, btnY, navW, btnH, TRUE);
    MoveWindow(m_btnNextSection, nextX, btnY, navW, btnH, TRUE);

    const int layersY = top + headerH + sx(10);
    int cursor = mainX;
    MoveWindow(m_lblLayers, cursor, layersY, label2W, rowH, TRUE);
    cursor += label2W;
    MoveWindow(m_chkArabic, cursor, layersY, checkW[0], rowH, TRUE);
    cursor += checkW[0] + gap;
    MoveWindow(m_chkTranslation, cursor, layersY, checkW[1], rowH, TRUE);

    const int separatorY = layersY + rowH + sx(6);
    MoveWindow(m_readSeparator, mainX, separatorY, mainW, sx(2), TRUE);
    const int readerTop = separatorY + sx(2) + sx(6);
    MoveWindow(m_reader, mainX, readerTop, mainW,
               std::max(sx(120), y + h - pad - readerTop), TRUE);
}

void MainWindow::layoutSearch(const RECT &inner) {
    const int x = inner.left;
    const int y = inner.top;
    const int w = inner.right - inner.left;
    const int h = inner.bottom - inner.top;
    if (w <= 0 || h <= 0) return;

    HDC dc = GetDC(m_hwnd);
    const int fontHeight = dc ? measureFontHeight(dc, m_font) : sx(15);
    const int headingH = dc ? measureFontHeight(dc, m_boldFont) : fontHeight;
    const int labelQW =
        dc ? measureTextWidth(dc, m_font, L"Найти:") + sx(6) : sx(58);

    const int pad = sx(8);
    const int gap = sx(8);
    const int rowH = std::max(sx(22), fontHeight + sx(6));
    const int editH = rowH;
    const int btnH = std::max(sx(24), fontHeight + sx(9));
    const int ruleH = sx(2);
    const int sectionInset = headingH + sx(3) + ruleH + sx(6);

    // Left sidebar: where to search, help, examples.
    const int sideX = x + pad;
    const int sideW = std::clamp(static_cast<int>(w * 22 / 100), sx(235),
                                 sx(290));
    const int innerX = sideX;
    const int innerW = sideW;
    const int labelH = fontHeight + sx(2);
    const int sourceH = sectionInset + labelH + sx(2) + editH;
    const int helpH = dc ? measureWrappedHeight(
                               dc, m_font, std::wstring(kSearchHelpText),
                               innerW)
                         : sx(60);
    if (dc) ReleaseDC(m_hwnd, dc);
    const int howH = sectionInset + helpH;
    const int exGap = sx(4);

    int gy = y + pad;
    MoveWindow(m_grpSearchSource, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchSource, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    MoveWindow(m_lblSearchLanguage, innerX, gy + sectionInset, innerW,
               labelH, TRUE);
    MoveWindow(m_searchLanguage, innerX,
               gy + sectionInset + labelH + sx(2), innerW, sx(160), TRUE);
    gy += sourceH + gap;

    MoveWindow(m_grpSearchHow, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchHow, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    MoveWindow(m_searchHelp, innerX, gy + sectionInset, innerW, helpH, TRUE);
    gy += howH + gap;

    MoveWindow(m_grpSearchExamples, innerX, gy, innerW, headingH, TRUE);
    MoveWindow(m_ruleSearchExamples, innerX, gy + headingH + sx(3), innerW,
               ruleH, TRUE);
    for (int i = 0; i < 3; ++i) {
        MoveWindow(m_exampleButtons[i], innerX,
                   gy + sectionInset + i * (btnH + exGap), innerW, btnH, TRUE);
    }

    // Main area: query row, result count, results list.
    const int mainX = sideX + sideW + sx(10);
    const int mainW = std::max(sx(240), x + w - pad - mainX);
    const int rightEdge = mainX + mainW;
    const int top = y + pad;
    const int buttonW = sx(92);
    const int rowHeight = std::max(rowH, btnH);

    MoveWindow(m_lblQuery, mainX, top, labelQW, rowH, TRUE);
    const int editX = mainX + labelQW;
    const int editW = std::max(sx(140), rightEdge - buttonW - gap - editX);
    MoveWindow(m_searchEdit, editX, top + (rowHeight - editH) / 2, editW,
               editH, TRUE);
    MoveWindow(m_searchButton, rightEdge - buttonW,
               top + (rowHeight - btnH) / 2, buttonW, btnH, TRUE);

    const int countY = top + rowHeight + sx(6);
    const int countH = fontHeight + sx(2);
    MoveWindow(m_searchCount, mainX, countY, mainW, countH, TRUE);
    const int listTop = countY + countH + sx(4);
    MoveWindow(m_searchList, mainX, listTop, mainW,
               std::max(sx(100), y + h - pad - listTop), TRUE);
}

void MainWindow::updateReadingColumns() {
    if (!m_sectionList) return;
    RECT rc{};
    GetClientRect(m_sectionList, &rc);
    const int listW = std::max(sx(120), static_cast<int>(rc.right - rc.left)
                                            - GetSystemMetrics(SM_CXVSCROLL)
                                            - sx(4));
    const int narrow = sx(36);
    const int count = sx(64);
    ListView_SetColumnWidth(m_sectionList, 0, narrow);
    ListView_SetColumnWidth(m_sectionList, 1,
                            std::max(sx(60), listW - narrow - count));
    ListView_SetColumnWidth(m_sectionList, 2, count);
}

void MainWindow::updateSearchColumns() {
    if (!m_searchList) return;
    RECT rc{};
    GetClientRect(m_searchList, &rc);
    const int listW = std::max(sx(240), static_cast<int>(rc.right - rc.left)
                                             - GetSystemMetrics(SM_CXVSCROLL)
                                             - sx(4));
    const int bookW = std::min(sx(190), listW / 4);
    const int hadithW = sx(68);
    const int langW = sx(72);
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
    if (m_pagePanel) InvalidateRect(m_pagePanel, nullptr, TRUE);
    RedrawWindow(m_hwnd, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN
                     | RDW_UPDATENOW);
    if (focusTab) {
        if (index == 0) {
            if (m_reader && m_hasSection) SetFocus(m_reader);
            else if (m_sectionList) SetFocus(m_sectionList);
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
}

void MainWindow::updateReadingCombos() {
    if (!m_settings) return;
    if (m_bookCombo && m_currentBookNumber > 0) {
        SendMessageW(m_bookCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(m_currentBookNumber - 1), 0);
    }
    setButtonChecked(m_chkArabic, m_settings->showArabic);
    setButtonChecked(m_chkTranslation, m_settings->showTranslation);
}

void MainWindow::populateBookCombo() {
    if (!m_bookCombo || !m_data) return;
    SendMessageW(m_bookCombo, CB_RESETCONTENT, 0, 0);
    for (const BookInfo &info : m_data->books()) {
        const std::wstring label =
            std::to_wstring(info.number) + L". " + wide(info.title);
        SendMessageW(m_bookCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (m_currentBookNumber > 0) {
        SendMessageW(m_bookCombo, CB_SETCURSEL,
                     static_cast<WPARAM>(m_currentBookNumber - 1), 0);
    }
}

void MainWindow::populateSectionList() {
    if (!m_sectionList) return;
    const bool previous = m_suppressListEvents;
    m_suppressListEvents = true;
    ListView_DeleteAllItems(m_sectionList);
    m_visibleSections.clear();
    if (m_hasBook) {
        for (const SectionInfo *info : m_bookSections) {
            if (!info) continue;
            const SectionInfo &section = *info;
            const int number = section.number;
            std::wstring title = wide(section.title);
            if (!m_sectionFilter.empty()) {
                std::wstring haystack =
                    std::to_wstring(number) + L" " + title;
                if (!section.arabicTitle.empty()) {
                    haystack += L" " + wide(section.arabicTitle);
                }
                haystack = lowerWide(haystack);
                if (haystack.find(m_sectionFilter) == std::wstring::npos) {
                    continue;
                }
            }
            if (section.depth > 0) {
                title = std::wstring(
                            static_cast<size_t>(std::min(section.depth, 8)) * 2,
                            L' ')
                    + title;
            }
            const int row = static_cast<int>(m_visibleSections.size());
            std::vector<std::wstring> values = {
                std::to_wstring(number), title,
                std::to_wstring(section.hadithCount),
            };
            addListRow(m_sectionList, row, values);
            LVITEMW item{};
            item.mask = LVIF_PARAM;
            item.iItem = row;
            item.lParam = number;
            ListView_SetItem(m_sectionList, &item);
            m_visibleSections.push_back(number);
        }
    }
    setControlText(m_sectionCount,
                   L"Показано: " + std::to_wstring(m_visibleSections.size())
                       + L" из "
                       + std::to_wstring(m_hasBook
                                             ? m_bookSections.size()
                                             : 0));
    m_suppressListEvents = previous;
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
    populateSectionList();
    refreshSectionListSelection();
}

bool MainWindow::isSectionVisible(int number) const {
    return std::find(m_visibleSections.begin(), m_visibleSections.end(),
                     number) != m_visibleSections.end();
}

int MainWindow::sectionNumberForRow(int row) const {
    if (row < 0 || row >= static_cast<int>(m_visibleSections.size())) return 0;
    return m_visibleSections[static_cast<size_t>(row)];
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
    setControlText(m_sectionTitle, wide(section->title));

    const BookInfo *info =
        m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
    std::wstring meta;
    if (info) {
        meta += wide(info->title);
    }
    const int total = info ? info->hadithCount : 0;
    const int sectionTotal = static_cast<int>(m_bookSections.size());
    meta += L" · раздел " + std::to_wstring(m_currentSectionNumber) + L" из "
        + std::to_wstring(sectionTotal);
    if (section->hadiths.empty()) {
        meta += L" · нет хадисов";
    } else {
        meta += L" · хадис " + std::to_wstring(m_currentHadith) + L" из "
            + std::to_wstring(total);
        meta += L" · в разделе "
            + std::to_wstring(section->hadiths.size()) + L" "
            + hadithWord(static_cast<int>(section->hadiths.size()));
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
                L"‹ Раздел " + std::to_wstring(m_currentSectionNumber - 1);
            SetWindowTextW(m_btnPrevSection, text.c_str());
            EnableWindow(m_btnPrevSection, TRUE);
        } else {
            SetWindowTextW(m_btnPrevSection, L"‹ Раздел");
            EnableWindow(m_btnPrevSection, FALSE);
        }
    }
    if (m_btnNextSection) {
        if (m_currentSectionNumber > 0 && m_currentSectionNumber < total) {
            const std::wstring text = L"Раздел "
                + std::to_wstring(m_currentSectionNumber + 1) + L" ›";
            SetWindowTextW(m_btnNextSection, text.c_str());
            EnableWindow(m_btnNextSection, TRUE);
        } else {
            SetWindowTextW(m_btnNextSection, L"Раздел ›");
            EnableWindow(m_btnNextSection, FALSE);
        }
    }
}

void MainWindow::populateSearchLanguage() {
    if (!m_searchLanguage) return;
    SendMessageW(m_searchLanguage, CB_RESETCONTENT, 0, 0);
    for (const wchar_t *item : kSearchLanguageItems) {
        SendMessageW(m_searchLanguage, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item));
    }
    SendMessageW(m_searchLanguage, CB_SETCURSEL, 0, 0);
}

void MainWindow::updateStatusBar() {
    if (!m_status) return;
    std::wstring text;
    if (m_hasBook) {
        const BookInfo *info =
            m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
        if (info) {
            text = L"Сборник " + std::to_wstring(info->number) + L": "
                + wide(info->title);
        }
        const Section *section = currentSection();
        if (section) {
            text += L" · Раздел " + std::to_wstring(m_currentSectionNumber)
                + L": " + wide(section->title);
            if (m_currentHadith > 0 && info) {
                text += L" · хадис " + std::to_wstring(m_currentHadith)
                    + L" из " + std::to_wstring(info->hadithCount);
            }
        }
        if (m_settings) {
            text += L" · " + layerSummary(m_settings->showArabic,
                                           m_settings->showTranslation);
        }
    }
    SendMessageW(m_status, SB_SETTEXTW, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::refreshWindowTitle() {
    if (!m_hwnd) return;
    std::wstring title = kWindowTitle;
    if (m_hasBook) {
        const BookInfo *info =
            m_data ? m_data->bookInfo(m_currentBookNumber) : nullptr;
        if (info) title += L" — " + wide(info->title);
    }
    SetWindowTextW(m_hwnd, title.c_str());
}

void MainWindow::refreshSectionListSelection() {
    if (!m_sectionList || m_currentSectionNumber < 1) return;
    const bool previous = m_suppressListEvents;
    m_suppressListEvents = true;
    int row = -1;
    for (size_t i = 0; i < m_visibleSections.size(); ++i) {
        if (m_visibleSections[i] == m_currentSectionNumber) {
            row = static_cast<int>(i);
            break;
        }
    }
    if (row >= 0) {
        ListView_SetItemState(m_sectionList, -1, 0,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(m_sectionList, row,
                              LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(m_sectionList, row, FALSE);
    } else {
        ListView_SetItemState(m_sectionList, -1, 0,
                              LVIS_SELECTED | LVIS_FOCUSED);
    }
    m_suppressListEvents = previous;
}

RenderOptions MainWindow::renderOptions() const {
    RenderOptions options;
    if (m_settings) {
        options.showArabic = m_settings->showArabic;
        options.showTranslation = m_settings->showTranslation;
        options.arabicSize = m_settings->arabicSize;
        options.translationSize = m_settings->translationSize;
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
    populateSectionList();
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
            return std::to_wstring(info->number) + L". " + wide(info->title);
        }
    }
    return L"Сборник " + std::to_wstring(book);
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
                L"Не удалось загрузить раздел "
                + std::to_wstring(sectionInfo->number) + L".\n"
                + (loadError.empty() ? std::wstring() : wide(loadError));
            MessageBoxW(m_hwnd, message.c_str(), kWindowTitle,
                        MB_OK | MB_ICONERROR);
            return;
        }
        if (chunkIndex == 0) {
            fresh.number = part.number;
            fresh.title = part.title;
            fresh.arabicTitle = part.arabicTitle;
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
        refreshSectionListSelection();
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
    const bool changed =
        before.showArabic != m_settings->showArabic
        || before.showTranslation != m_settings->showTranslation
        || before.arabicSize != m_settings->arabicSize
        || before.translationSize != m_settings->translationSize;
    updateReadingCombos();
    updateMenuChecks();
    if (changed) rerender(true);
    saveSettings();
}

void MainWindow::quickGoto() {
    if (!m_data) return;
    const std::wstring text = trimWide(controlText(m_quickHadith));
    const BookInfo *info = m_data->bookInfo(m_currentBookNumber);
    const int maxHadith = info && info->hadithCount > 0 ? info->hadithCount : 1;
    int hadith = 0;
    bool valid = false;
    if (!text.empty()) {
        wchar_t *end = nullptr;
        const long value = wcstol(text.c_str(), &end, 10);
        if (end && *end == L'\0' && value >= 1 && value <= maxHadith) {
            hadith = static_cast<int>(value);
            valid = true;
        }
    }
    if (!valid) {
        const std::wstring message = L"Укажите номер хадиса от 1 до "
            + std::to_wstring(maxHadith) + L" для выбранного сборника.";
        MessageBoxW(m_hwnd, message.c_str(), L"Быстрый переход",
                    MB_OK | MB_ICONINFORMATION);
        if (m_quickHadith) {
            SetFocus(m_quickHadith);
            SendMessageW(m_quickHadith, EM_SETSEL, 0, -1);
        }
        return;
    }
    openHadith(m_currentBookNumber, hadith, L"", true);
    if (m_reader) SetFocus(m_reader);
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

void MainWindow::runSearchExample(const wchar_t *query) {
    if (!m_searchEdit) return;
    SetWindowTextW(m_searchEdit, query ? query : L"");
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
    setControlText(m_searchCount, L"Отмена поиска…");
    if (m_searchButton) EnableWindow(m_searchButton, FALSE);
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
        SetWindowTextW(m_searchButton, L"Найти");
    }
    const bool cancelled = job->cancelled.load();
    if (!cancelled && job->ok) {
        m_lastSearchQuery = job->queryWide;
        m_lastSearchQueryUtf8 = job->query;
        m_searchResults = std::move(job->results);
        const int total = static_cast<int>(m_searchResults.size());
        m_suppressListEvents = true;
        ListView_DeleteAllItems(m_searchList);
        if (m_hasVirtualSearchList) {
            ListView_SetItemCountEx(m_searchList, total,
                                    LVSICF_NOINVALIDATEALL | LVSICF_NOSCROLL);
            InvalidateRect(m_searchList, nullptr, TRUE);
        }
        m_suppressListEvents = false;
        std::wstring countText;
        if (total == 0) {
            countText = L"Ничего не найдено";
        } else {
            countText = L"Найдено: " + std::to_wstring(total);
        }
        setControlText(m_searchCount, countText);
        updateSearchColumns();
    } else {
        m_searchResults.clear();
        ListView_SetItemCountEx(m_searchList, 0, 0);
        if (cancelled) {
            setControlText(m_searchCount, L"Поиск отменён");
        } else {
            const std::wstring message = L"Не удалось выполнить поиск.\n"
                + (job->error.empty() ? std::wstring() : wide(job->error));
            MessageBoxW(m_hwnd, message.c_str(), L"Поиск",
                        MB_OK | MB_ICONWARNING);
            setControlText(m_searchCount, L"");
        }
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
        setControlText(m_searchCount, L"Введите запрос для поиска");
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
    setControlText(m_searchCount, L"Поиск…");
    if (m_searchButton) {
        SetWindowTextW(m_searchButton, L"Отмена");
        EnableWindow(m_searchButton, TRUE);
    }
    m_searchThread = CreateThread(nullptr, 0, &MainWindow::searchThreadProc,
                                  job, 0, nullptr);
    if (!m_searchThread) {
        const DWORD code = GetLastError();
        m_searchJob = nullptr;
        delete job;
        if (m_searchButton) SetWindowTextW(m_searchButton, L"Найти");
        MessageBoxW(m_hwnd,
                    (L"Не удалось запустить поток поиска (код "
                     + std::to_wstring(code) + L").").c_str(),
                    L"Поиск", MB_OK | MB_ICONERROR);
        setControlText(m_searchCount, L"");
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
        L"Не удалось сохранить параметры:\n" + m_settingsPath + L"\n\n"
        + error;
    MessageBoxW(m_hwnd, message.c_str(), kWindowTitle,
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
    if (header->hwndFrom == m_sectionList) {
        if (header->code == LVN_ITEMCHANGED) {
            if (m_suppressListEvents) return 0;
            auto *changed = reinterpret_cast<NMLISTVIEW *>(lParam);
            if ((changed->uChanged & LVIF_STATE)
                && (changed->uNewState & LVIS_SELECTED)
                && !(changed->uOldState & LVIS_SELECTED)) {
                const int section = sectionNumberForRow(changed->iItem);
                if (section > 0 && section != m_currentSectionNumber) {
                    openSection(section, 0, L"", false);
                }
            }
            return 0;
        }
        if (header->code == NM_DBLCLK) {
            const int row =
                ListView_GetNextItem(m_sectionList, -1, LVNI_SELECTED);
            const int section = sectionNumberForRow(row);
            if (section > 0) {
                openSection(section, 0, L"", false);
                if (m_reader) SetFocus(m_reader);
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
                    text = info ? wide(info->title)
                        : L"Сборник " + std::to_wstring(result.book);
                } else if (col == 1) {
                    text = std::to_wstring(result.hadith);
                } else if (col == 2) {
                    text = result.languageIndex == 1
                        ? L"Арабский" : L"Русский";
                } else {
                    const bool arabic = result.languageIndex == 1;
                    text = arabic
                        ? sanitizeArabicText(wide(result.snippet))
                        : sanitizeTranslationText(wide(result.snippet));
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
    case WM_ERASEBKGND: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        RECT rc{};
        GetClientRect(m_hwnd, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        const bool onPage = control == m_pagePanel
            || control == m_lblBook || control == m_grpSections
            || control == m_ruleSections || control == m_grpQuick
            || control == m_ruleQuick || control == m_sectionCount
            || control == m_sectionTitle || control == m_sectionMeta
            || control == m_lblLayers || control == m_chkArabic
            || control == m_chkTranslation || control == m_readSeparator
            || control == m_grpSearchSource || control == m_ruleSearchSource
            || control == m_lblSearchLanguage || control == m_grpSearchHow
            || control == m_ruleSearchHow || control == m_searchHelp
            || control == m_grpSearchExamples
            || control == m_ruleSearchExamples || control == m_lblQuery
            || control == m_searchCount;
        const int background = onPage ? COLOR_WINDOW : COLOR_BTNFACE;
        SetBkColor(dc, GetSysColor(background));
        SetTextColor(dc, GetSysColor(
            control && !IsWindowEnabled(control)
                ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(background));
    }
    case WM_SIZE:
        onSize(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case kLazyLoadMessage:
        maybeLoadMoreHadiths();
        return 0;
    case kSearchProgressMessage:
        if (m_searchJob && !m_searchJob->cancelled.load()) {
            setControlText(m_searchCount,
                           L"Поиск… (" + std::to_wstring(wParam) + L" из "
                               + std::to_wstring(lParam) + L")");
        }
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
        if (id == IDC_QUICK_GO && notification == BN_CLICKED) {
            quickGoto();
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
        if (id >= IDC_SEARCH_EXAMPLE1 && id <= IDC_SEARCH_EXAMPLE3
            && notification == BN_CLICKED) {
            runSearchExample(kSearchExamples[id - IDC_SEARCH_EXAMPLE1]);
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
        if ((id == IDC_CHECK_ARABIC || id == IDC_CHECK_TRANSLATION)
            && notification == BN_CLICKED) {
            bool arabic = m_settings->showArabic;
            bool translation = m_settings->showTranslation;
            if (id == IDC_CHECK_ARABIC) arabic = !arabic;
            else translation = !translation;
            if (!arabic && !translation) {
                MessageBeep(MB_OK);
                updateReadingCombos();
                return 0;
            }
            m_settings->showArabic = arabic;
            m_settings->showTranslation = translation;
            updateReadingCombos();
            updateMenuChecks();
            rerender(true);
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
