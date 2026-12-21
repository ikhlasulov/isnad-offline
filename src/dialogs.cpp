#include "dialogs.h"

#include "render.h"
#include "resource.h"
#include "util.h"
#include "version.h"

#include <commctrl.h>
#include <richedit.h>

#include <algorithm>
#include <cwchar>

namespace {

void fillCombo(HWND combo, const std::vector<std::wstring> &items,
               int selected) {
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const std::wstring &item : items) {
        SendMessageW(combo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(item.c_str()));
    }
    if (!items.empty()) {
        selected = std::clamp(selected, 0, static_cast<int>(items.size()) - 1);
        SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
    }
}

bool parseBoundedInt(HWND dlg, int id, int low, int high, int &out) {
    BOOL ok = FALSE;
    UINT value = GetDlgItemInt(dlg, id, &ok, FALSE);
    if (!ok || value < static_cast<UINT>(low)
        || value > static_cast<UINT>(high)) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

void applyDialogIcon(HWND dlg) {
    HINSTANCE instance = reinterpret_cast<HINSTANCE>(
        GetWindowLongPtrW(dlg, GWLP_HINSTANCE));
    HICON large = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    HICON small = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    if (large) {
        SendMessageW(dlg, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(large));
    }
    if (small) {
        SendMessageW(dlg, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(small));
    }
}

std::wstring toCrLf(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size() + 16);
    for (wchar_t ch : text) {
        if (ch == L'\r') continue;
        if (ch == L'\n') out += L"\r\n";
        else out.push_back(ch);
    }
    return out;
}

std::wstring bookLabel(const BookInfo &info) {
    std::wstring label = std::to_wstring(info.number) + L". " + wide(info.title);
    return label;
}

// ---------------------------------------------------------------------------
// Goto hadith dialog

struct GotoContext {
    const DialogHost *host = nullptr;
    int currentBook = 1;
    int currentHadith = 1;
    GotoRequest *result = nullptr;
};

void gotoUpdateRange(HWND dlg, GotoContext *ctx, bool clampValue) {
    HWND combo = GetDlgItem(dlg, IDC_GOTO_BOOK);
    int sel = static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
    if (sel < 0) sel = 0;
    const int book = sel + 1;
    const BookInfo *info = ctx->host->data
        ? ctx->host->data->bookInfo(book)
        : nullptr;
    const int maxHadith = info && info->hadithCount > 0 ? info->hadithCount : 1;
    HWND edit = GetDlgItem(dlg, IDC_GOTO_HADITH);
    HWND spin = GetDlgItem(dlg, IDC_GOTO_HADITH_SPIN);
    SendMessageW(spin, UDM_SETRANGE32, 1, static_cast<LPARAM>(maxHadith));
    const std::wstring hint =
        L"Всего хадисов: " + std::to_wstring(maxHadith);
    SetDlgItemTextW(dlg, IDC_GOTO_HINT, hint.c_str());
    if (clampValue) {
        BOOL ok = FALSE;
        UINT value = GetDlgItemInt(dlg, IDC_GOTO_HADITH, &ok, FALSE);
        int hadith = ok ? static_cast<int>(value) : 1;
        hadith = std::clamp(hadith, 1, maxHadith);
        SetDlgItemInt(dlg, IDC_GOTO_HADITH, static_cast<UINT>(hadith), FALSE);
        SendMessageW(spin, UDM_SETPOS32, 0, static_cast<LPARAM>(hadith));
    }
    (void)edit;
}

INT_PTR CALLBACK gotoProc(HWND dlg, UINT message, WPARAM wParam,
                          LPARAM lParam) {
    GotoContext *ctx = reinterpret_cast<GotoContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<GotoContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        HWND combo = GetDlgItem(dlg, IDC_GOTO_BOOK);
        std::vector<std::wstring> books;
        if (ctx->host->data) {
            for (const BookInfo &info : ctx->host->data->books()) {
                books.push_back(bookLabel(info));
            }
        }
        fillCombo(combo, books, ctx->currentBook - 1);
        HWND edit = GetDlgItem(dlg, IDC_GOTO_HADITH);
        HWND spin = GetDlgItem(dlg, IDC_GOTO_HADITH_SPIN);
        SendMessageW(spin, UDM_SETBUDDY,
                     reinterpret_cast<WPARAM>(edit), 0);
        gotoUpdateRange(dlg, ctx, false);
        int hadith = std::max(1, ctx->currentHadith);
        if (ctx->host->data) {
            const BookInfo *info = ctx->host->data->bookInfo(ctx->currentBook);
            if (info && info->hadithCount > 0) {
                hadith = std::min(hadith, info->hadithCount);
            }
        }
        SetDlgItemInt(dlg, IDC_GOTO_HADITH, static_cast<UINT>(hadith), FALSE);
        SendMessageW(spin, UDM_SETPOS32, 0, static_cast<LPARAM>(hadith));
        SendMessageW(edit, EM_SETSEL, 0, -1);
        SetFocus(edit);
        return FALSE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDC_GOTO_BOOK && code == CBN_SELCHANGE) {
            gotoUpdateRange(dlg, ctx, true);
            return TRUE;
        }
        if (id == IDOK) {
            if (!ctx) return TRUE;
            HWND combo = GetDlgItem(dlg, IDC_GOTO_BOOK);
            int sel = static_cast<int>(
                SendMessageW(combo, CB_GETCURSEL, 0, 0));
            if (sel < 0) sel = 0;
            const int book = sel + 1;
            const BookInfo *info = ctx->host->data
                ? ctx->host->data->bookInfo(book)
                : nullptr;
            const int maxHadith =
                info && info->hadithCount > 0 ? info->hadithCount : 1;
            int hadith = 0;
            if (!parseBoundedInt(dlg, IDC_GOTO_HADITH, 1, maxHadith,
                                 hadith)) {
                const std::wstring text = L"Укажите номер хадиса от 1 до "
                    + std::to_wstring(maxHadith) + L".";
                MessageBoxW(dlg, text.c_str(), L"Перейти к хадису",
                            MB_OK | MB_ICONWARNING);
                HWND edit = GetDlgItem(dlg, IDC_GOTO_HADITH);
                SendMessageW(edit, EM_SETSEL, 0, -1);
                SetFocus(edit);
                return TRUE;
            }
            ctx->result->book = book;
            ctx->result->hadith = hadith;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// Settings dialog

struct SettingsContext {
    const DialogHost *host = nullptr;
    AppSettings draft;
};

void settingsInitSpins(HWND dlg) {
    auto setup = [dlg](int editId, int spinId, int low, int high) {
        HWND edit = GetDlgItem(dlg, editId);
        HWND spin = GetDlgItem(dlg, spinId);
        SendMessageW(spin, UDM_SETBUDDY, reinterpret_cast<WPARAM>(edit), 0);
        SendMessageW(spin, UDM_SETRANGE32, static_cast<WPARAM>(low),
                     static_cast<LPARAM>(high));
    };
    setup(IDC_SET_ARABIC_SIZE, IDC_SET_ARABIC_SPIN, 18, 40);
    setup(IDC_SET_TRANS_SIZE, IDC_SET_TRANS_SPIN, 9, 16);
}

INT_PTR CALLBACK settingsProc(HWND dlg, UINT message, WPARAM wParam,
                              LPARAM lParam) {
    SettingsContext *ctx = reinterpret_cast<SettingsContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<SettingsContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        ctx->draft = *ctx->host->settings;
        CheckDlgButton(dlg, IDC_SET_SHOW_ARABIC,
                       ctx->draft.showArabic ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(
            dlg, IDC_SET_SHOW_TRANSLATION,
            ctx->draft.showTranslation ? BST_CHECKED : BST_UNCHECKED);
        SetDlgItemInt(dlg, IDC_SET_ARABIC_SIZE,
                      static_cast<UINT>(ctx->draft.arabicSize), FALSE);
        SetDlgItemInt(dlg, IDC_SET_TRANS_SIZE,
                      static_cast<UINT>(ctx->draft.translationSize), FALSE);
        settingsInitSpins(dlg);
        SendMessageW(GetDlgItem(dlg, IDC_SET_ARABIC_SPIN), UDM_SETPOS32, 0,
                     static_cast<LPARAM>(ctx->draft.arabicSize));
        SendMessageW(GetDlgItem(dlg, IDC_SET_TRANS_SPIN), UDM_SETPOS32, 0,
                     static_cast<LPARAM>(ctx->draft.translationSize));
        CheckDlgButton(dlg, IDC_SET_OPEN_LAST,
                       ctx->draft.openLastPosition ? BST_CHECKED
                                                   : BST_UNCHECKED);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        if (id == IDOK) {
            if (!ctx) return TRUE;
            int arabicSize = 0;
            int transSize = 0;
            const bool arabicOk =
                parseBoundedInt(dlg, IDC_SET_ARABIC_SIZE, 18, 40, arabicSize);
            const bool transOk =
                parseBoundedInt(dlg, IDC_SET_TRANS_SIZE, 9, 16, transSize);
            if (!arabicOk || !transOk) {
                MessageBoxW(dlg,
                            L"Размер арабского текста должен быть от 18 до 40 pt,\n"
                            L"размер текста перевода — от 9 до 16 pt.",
                            L"Настройки", MB_OK | MB_ICONWARNING);
                HWND focus = GetDlgItem(
                    dlg, arabicOk ? IDC_SET_TRANS_SIZE : IDC_SET_ARABIC_SIZE);
                SendMessageW(focus, EM_SETSEL, 0, -1);
                SetFocus(focus);
                return TRUE;
            }
            const bool showArabic =
                IsDlgButtonChecked(dlg, IDC_SET_SHOW_ARABIC) == BST_CHECKED;
            const bool showTranslation =
                IsDlgButtonChecked(dlg, IDC_SET_SHOW_TRANSLATION)
                == BST_CHECKED;
            if (!showArabic && !showTranslation) {
                MessageBoxW(dlg,
                            L"Включите хотя бы один слой отображения: "
                            L"арабский или перевод.",
                            L"Настройки", MB_OK | MB_ICONWARNING);
                if (HWND first = GetDlgItem(dlg, IDC_SET_SHOW_ARABIC)) {
                    SetFocus(first);
                }
                return TRUE;
            }
            AppSettings updated = ctx->draft;
            updated.showArabic = showArabic;
            updated.showTranslation = showTranslation;
            updated.arabicSize = arabicSize;
            updated.translationSize = transSize;
            updated.openLastPosition =
                IsDlgButtonChecked(dlg, IDC_SET_OPEN_LAST) == BST_CHECKED;
            updated.clamp();
            *ctx->host->settings = updated;
            EndDialog(dlg, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) {
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// About books dialog

struct AboutBooksContext {
    const DialogHost *host = nullptr;
    HWND richEdit = nullptr;
    HFONT font = nullptr;
};

void setAboutBookText(HWND dlg, AboutBooksContext *ctx, int index) {
    (void)dlg;
    if (!ctx || !ctx->richEdit || !ctx->host->data) return;
    const std::vector<BookInfo> &books = ctx->host->data->books();
    if (index < 0 || index >= static_cast<int>(books.size())) return;
    const BookInfo &info = books[static_cast<size_t>(index)];
    std::wstring text;
    text += wide(info.title);
    if (!info.arabicTitle.empty()) {
        text += L"\r\n";
        text += sanitizeArabicText(wide(info.arabicTitle));
    }
    text += L"\r\n\r\n";
    text += toCrLf(sanitizeTranslationText(wide(info.description)));
    text += L"\r\n\r\n";
    text += L"Разделов: " + std::to_wstring(info.sectionCount)
        + L"\r\nХадисов: " + std::to_wstring(info.hadithCount)
        + L"\r\nИсточник: isnad.link";

    SendMessageW(ctx->richEdit, WM_SETREDRAW, FALSE, 0);
    SendMessageW(ctx->richEdit, EM_SETREADONLY, FALSE, 0);
    SendMessageW(ctx->richEdit, WM_SETTEXT, 0,
                 reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(ctx->richEdit, EM_SETREADONLY, TRUE, 0);
    if (ctx->font) {
        SendMessageW(ctx->richEdit, WM_SETFONT,
                     reinterpret_cast<WPARAM>(ctx->font), TRUE);
    }
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BACKCOLOR;
    cf.dwEffects = 0;
    cf.yHeight = 9 * 20;
    cf.crTextColor = GetSysColor(COLOR_WINDOWTEXT);
    cf.crBackColor = GetSysColor(COLOR_WINDOW);
    wcsncpy(cf.szFaceName, L"Segoe UI", LF_FACESIZE - 1);
    cf.szFaceName[LF_FACESIZE - 1] = L'\0';
    SendMessageW(ctx->richEdit, EM_SETCHARFORMAT, SCF_ALL,
                 reinterpret_cast<LPARAM>(&cf));
    SendMessageW(ctx->richEdit, EM_SETBKGNDCOLOR, 0,
                 GetSysColor(COLOR_WINDOW));
    CHARRANGE start{0, 0};
    SendMessageW(ctx->richEdit, EM_EXSETSEL, 0,
                 reinterpret_cast<LPARAM>(&start));
    SendMessageW(ctx->richEdit, EM_SCROLLCARET, 0, 0);
    SendMessageW(ctx->richEdit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(ctx->richEdit, nullptr, TRUE);
}

INT_PTR CALLBACK aboutBooksProc(HWND dlg, UINT message, WPARAM wParam,
                                LPARAM lParam) {
    AboutBooksContext *ctx = reinterpret_cast<AboutBooksContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<AboutBooksContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        HWND placeholder = GetDlgItem(dlg, IDC_ABOUT_BOOKS_TEXT);
        RECT rc{};
        if (placeholder) GetWindowRect(placeholder, &rc);
        MapWindowPoints(nullptr, dlg, reinterpret_cast<POINT *>(&rc), 2);
        if (placeholder) DestroyWindow(placeholder);
        HFONT dlgFont = reinterpret_cast<HFONT>(SendMessageW(
            GetDlgItem(dlg, IDCANCEL), WM_GETFONT, 0, 0));
        ctx->font = dlgFont;
        ctx->richEdit = CreateWindowExW(
            WS_EX_CLIENTEDGE, richEditClassName(), L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE
                | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL,
            rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, dlg,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IDC_ABOUT_BOOKS_TEXT)),
            ctx->host->instance, nullptr);
        if (ctx->richEdit && dlgFont) {
            SendMessageW(ctx->richEdit, WM_SETFONT,
                         reinterpret_cast<WPARAM>(dlgFont), TRUE);
        }
        HWND combo = GetDlgItem(dlg, IDC_ABOUT_BOOKS_COMBO);
        fillCombo(combo, bookTitles(*ctx->host->data), 0);
        setAboutBookText(dlg, ctx, 0);
        return TRUE;
    }
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);
        if (id == IDC_ABOUT_BOOKS_COMBO && code == CBN_SELCHANGE) {
            int sel = static_cast<int>(SendMessageW(
                GetDlgItem(dlg, IDC_ABOUT_BOOKS_COMBO), CB_GETCURSEL, 0, 0));
            setAboutBookText(dlg, ctx, sel);
            return TRUE;
        }
        if (id == IDOK || id == IDCANCEL || id == IDCLOSE) {
            EndDialog(dlg, id);
            return TRUE;
        }
        break;
    }
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------------------
// About dialog

INT_PTR CALLBACK aboutProc(HWND dlg, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    (void)lParam;
    switch (message) {
    case WM_INITDIALOG: {
        applyDialogIcon(dlg);
        if (HWND icon = GetDlgItem(dlg, IDC_ABOUT_ICON)) {
            HINSTANCE instance = reinterpret_cast<HINSTANCE>(
                GetWindowLongPtrW(dlg, GWLP_HINSTANCE));
            HICON appIcon = static_cast<HICON>(LoadImageW(
                instance, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
                LR_DEFAULTCOLOR | LR_SHARED));
            if (appIcon) {
                SendMessageW(icon, STM_SETICON,
                             reinterpret_cast<WPARAM>(appIcon), 0);
            }
        }
        const std::wstring text =
            std::wstring(L"Версия ") + APP_VERSION + L"\r\n\r\n"
            L"Офлайн-читалка сборников хадисов на русском и арабском "
            L"языках.\r\n\r\n"
            L"Источник текстов: isnad.link — 9 сборников хадисов "
            L"(Аль-Арба‘уна ан-Нававиййа, Рийад ас-салихин, Сахих "
            L"аль-Бухари, Сахих Муслим, Сунан Аби Дауд, Сунан ат-Тирмизи, "
            L"Сунан ан-Насаи, Сунан Ибн Маджах, Сильсиля аль-ахадис "
            L"ас-сахиха).\r\n\r\n"
            L"Шрифт арабского текста: системный Tahoma.\r\n\r\n"
            L"Программа работает без интернета и не собирает данные.";
        SetDlgItemTextW(dlg, IDC_ABOUT_TEXT, text.c_str());
        if (HWND ok = GetDlgItem(dlg, IDOK)) SetFocus(ok);
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL
            || LOWORD(wParam) == IDCLOSE) {
            EndDialog(dlg, LOWORD(wParam));
            return TRUE;
        }
        break;
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

}  // namespace

std::vector<std::wstring> bookTitles(const HadithData &data) {
    std::vector<std::wstring> titles;
    for (const BookInfo &info : data.books()) {
        titles.push_back(bookLabel(info));
    }
    return titles;
}

bool showGotoDialog(const DialogHost &host, int currentBook, int currentHadith,
                    GotoRequest &out) {
    GotoContext ctx;
    ctx.host = &host;
    ctx.currentBook = std::clamp(currentBook, 1, HadithData::bookCount());
    ctx.currentHadith = std::max(1, currentHadith);
    ctx.result = &out;
    return DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_GOTO_HADITH),
                           host.owner, gotoProc,
                           reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

bool showSettingsDialog(const DialogHost &host) {
    if (!host.settings || !host.data) return false;
    SettingsContext ctx;
    ctx.host = &host;
    return DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_SETTINGS),
                           host.owner, settingsProc,
                           reinterpret_cast<LPARAM>(&ctx)) == IDOK;
}

void showAboutBooksDialog(const DialogHost &host) {
    if (!host.data) return;
    AboutBooksContext ctx;
    ctx.host = &host;
    DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_ABOUT_BOOKS),
                    host.owner, aboutBooksProc,
                    reinterpret_cast<LPARAM>(&ctx));
}

void showAboutDialog(const DialogHost &host) {
    DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_ABOUT), host.owner,
                    aboutProc, 0);
}
