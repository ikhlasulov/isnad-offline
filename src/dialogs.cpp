#include "dialogs.h"

#include "localize.h"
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

std::string contentLanguage(const DialogHost &host) {
    return host.settings ? host.settings->contentLanguage : std::string("ru");
}

std::wstring bookLabel(const BookInfo &info, const std::string &language) {
    std::wstring label =
        std::to_wstring(info.number) + L". " + wide(info.titleFor(language));
    return label;
}

void localizeCaption(HWND dlg, const wchar_t *ru, const wchar_t *en) {
    SetWindowTextW(dlg, tr(ru, en).c_str());
}

void localizeItem(HWND dlg, int id, const wchar_t *ru, const wchar_t *en) {
    SetDlgItemTextW(dlg, id, tr(ru, en).c_str());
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
        tr(L"от 1 до ", L"1 to ") + std::to_wstring(maxHadith);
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
        localizeCaption(dlg, L"Перейти к хадису", L"Go to hadith");
        localizeItem(dlg, IDC_GOTO_BOOK_LABEL, L"&Сборник:", L"&Collection:");
        localizeItem(dlg, IDC_GOTO_HADITH_LABEL, L"&Хадис:", L"&Hadith:");
        localizeItem(dlg, IDOK, L"ОК", L"OK");
        localizeItem(dlg, IDCANCEL, L"Отмена", L"Cancel");
        HWND combo = GetDlgItem(dlg, IDC_GOTO_BOOK);
        std::vector<std::wstring> books;
        if (ctx->host->data) {
            const std::string language = contentLanguage(*ctx->host);
            for (const BookInfo &info : ctx->host->data->books()) {
                books.push_back(bookLabel(info, language));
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
                const std::wstring text =
                    tr(L"Укажите номер хадиса от 1 до ",
                       L"Enter a hadith number from 1 to ")
                    + std::to_wstring(maxHadith)
                    + tr(L".", L".");
                const std::wstring title =
                    tr(L"Перейти к хадису", L"Go to hadith");
                MessageBoxW(dlg, text.c_str(), title.c_str(),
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
        localizeCaption(dlg, L"Настройки", L"Settings");
        localizeItem(dlg, IDC_SET_READING_GROUP, L"Чтение", L"Reading");
        localizeItem(dlg, IDC_SET_LAYERS_LABEL, L"Пока&зывать:", L"&Show:");
        localizeItem(dlg, IDC_SET_SHOW_ARABIC, L"&Арабский", L"&Arabic");
        localizeItem(dlg, IDC_SET_SHOW_TRANSLATION, L"Пе&ревод",
                     L"&Translation");
        localizeItem(dlg, IDC_SET_OPEN_LAST,
                     L"&Открывать последнюю сохранённую позицию",
                     L"&Open last saved position");
        localizeItem(dlg, IDC_SET_FONTS_GROUP, L"Шрифты", L"Fonts");
        localizeItem(dlg, IDC_SET_ARABIC_SIZE_LABEL,
                     L"Размер &арабского текста, пт (18–40):",
                     L"&Arabic text size, pt (18–40):");
        localizeItem(dlg, IDC_SET_TRANS_SIZE_LABEL,
                     L"Размер &текста перевода, пт (9–16):",
                     L"&Translation text size, pt (9–16):");
        localizeItem(dlg, IDC_SET_LANGUAGE_LABEL, L"&Язык:", L"&Language:");
        localizeItem(dlg, IDOK, L"ОК", L"OK");
        localizeItem(dlg, IDCANCEL, L"Отмена", L"Cancel");
        HWND language = GetDlgItem(dlg, IDC_SET_LANGUAGE);
        fillCombo(language,
                  {L"Русский", L"English"},
                  ctx->host->settings->language == "en" ? 1 : 0);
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
                const std::wstring title = tr(L"Настройки", L"Settings");
                const std::wstring message = tr(
                    L"Размер арабского текста должен быть от 18 до 40 пт,\n"
                    L"размер текста перевода — от 9 до 16 пт.",
                    L"Arabic text size must be between 18 and 40 pt,\n"
                    L"translation text size must be between 9 and 16 pt.");
                MessageBoxW(dlg, message.c_str(), title.c_str(),
                            MB_OK | MB_ICONWARNING);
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
                const std::wstring title = tr(L"Настройки", L"Settings");
                const std::wstring message = tr(
                    L"Включите хотя бы один слой отображения: "
                    L"арабский или перевод.",
                    L"Enable at least one display layer: "
                    L"Arabic or translation.");
                MessageBoxW(dlg, message.c_str(), title.c_str(),
                            MB_OK | MB_ICONWARNING);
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
            const int languageSel = static_cast<int>(SendMessageW(
                GetDlgItem(dlg, IDC_SET_LANGUAGE), CB_GETCURSEL, 0, 0));
            updated.language = languageSel == 1 ? "en" : "ru";
            updated.clamp();
            *ctx->host->settings = updated;
            setUiLanguage(updated.language);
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
    HWND textEdit = nullptr;
    HFONT font = nullptr;
};

void setAboutBookText(HWND dlg, AboutBooksContext *ctx, int index) {
    (void)dlg;
    if (!ctx || !ctx->textEdit || !ctx->host->data) return;
    const std::vector<BookInfo> &books = ctx->host->data->books();
    if (index < 0 || index >= static_cast<int>(books.size())) return;
    const BookInfo &info = books[static_cast<size_t>(index)];
    const std::string language = contentLanguage(*ctx->host);
    std::wstring text;
    text += wide(info.titleFor(language));
    if (!info.arabicTitle.empty()) {
        text += L"\r\n";
        text += sanitizeArabicText(wide(info.arabicTitle));
    }
    text += L"\r\n\r\n";
    text += toCrLf(sanitizeTranslationText(
        wide(info.descriptionFor(language)), language));
    text += L"\r\n\r\n";
    text += tr(L"Разделов: ", L"Sections: ")
        + std::to_wstring(info.sectionCount)
        + L"\r\n" + tr(L"Хадисов: ", L"Hadiths: ")
        + std::to_wstring(info.hadithCount)
        + L"\r\n" + tr(L"Источник: ", L"Source: ") + L"isnad.link";
    SetWindowTextW(ctx->textEdit, text.c_str());
    SendMessageW(ctx->textEdit, EM_SETSEL, 0, 0);
    SendMessageW(ctx->textEdit, WM_VSCROLL, SB_TOP, 0);
}

INT_PTR CALLBACK aboutBooksProc(HWND dlg, UINT message, WPARAM wParam,
                                LPARAM lParam) {
    AboutBooksContext *ctx = reinterpret_cast<AboutBooksContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_CTLCOLORSTATIC: {
        HDC dc = reinterpret_cast<HDC>(wParam);
        HWND control = reinterpret_cast<HWND>(lParam);
        if (ctx && control == ctx->textEdit) {
            SetBkColor(dc, GetSysColor(COLOR_WINDOW));
            SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
            return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_WINDOW));
        }
        break;
    }
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<AboutBooksContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        localizeCaption(dlg, L"О сборниках", L"About collections");
        localizeItem(dlg, IDC_ABOUT_BOOKS_LABEL, L"&Сборник:",
                     L"&Collection:");
        localizeItem(dlg, IDCANCEL, L"Закрыть", L"Close");
        ctx->textEdit = GetDlgItem(dlg, IDC_ABOUT_BOOKS_TEXT);
        if (ctx->textEdit) {
            LONG_PTR exStyle = GetWindowLongPtrW(ctx->textEdit, GWL_EXSTYLE);
            SetWindowLongPtrW(ctx->textEdit, GWL_EXSTYLE,
                              exStyle | WS_EX_CLIENTEDGE);
            SetWindowPos(ctx->textEdit, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                             | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            NONCLIENTMETRICSW metrics{};
            metrics.cbSize = sizeof(metrics);
            if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,
                                      sizeof(metrics), &metrics, 0)) {
                ctx->font = CreateFontIndirectW(&metrics.lfMessageFont);
            }
            HFONT dlgFont = ctx->font
                ? ctx->font
                : reinterpret_cast<HFONT>(SendMessageW(
                      GetDlgItem(dlg, IDCANCEL), WM_GETFONT, 0, 0));
            if (dlgFont) {
                SendMessageW(ctx->textEdit, WM_SETFONT,
                             reinterpret_cast<WPARAM>(dlgFont), TRUE);
            }
        }
        HWND combo = GetDlgItem(dlg, IDC_ABOUT_BOOKS_COMBO);
        fillCombo(combo,
                  bookTitles(*ctx->host->data, contentLanguage(*ctx->host)),
                  0);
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
    case WM_DESTROY:
        if (ctx && ctx->font) {
            DeleteObject(ctx->font);
            ctx->font = nullptr;
        }
        return FALSE;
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

struct AboutContext {
    HFONT boldFont = nullptr;
};

INT_PTR CALLBACK aboutProc(HWND dlg, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    AboutContext *ctx = reinterpret_cast<AboutContext *>(
        GetWindowLongPtrW(dlg, GWLP_USERDATA));
    switch (message) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<AboutContext *>(lParam);
        SetWindowLongPtrW(dlg, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(ctx));
        applyDialogIcon(dlg);
        localizeCaption(dlg, L"О программе Иснад", L"About Isnad");
        localizeItem(dlg, IDC_ABOUT_TITLE, L"Иснад", L"Isnad");
        localizeItem(dlg, IDOK, L"ОК", L"OK");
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
            tr(L"Версия ", L"Version ") + APP_VERSION + L"\r\n\r\n"
            + tr(
                L"Офлайн-читалка сборников хадисов на русском и арабском "
                L"языках.\r\n\r\n"
                L"Источник текстов: isnad.link — 9 сборников хадисов "
                L"(Аль-Арба‘уна ан-Нававиййа, Рийад ас-салихин, Сахих "
                L"аль-Бухари, Сахих Муслим, Сунан Аби Дауд, Сунан "
                L"ат-Тирмизи, Сунан ан-Насаи, Сунан Ибн Маджах, Сильсиля "
                L"аль-ахадис ас-сахиха).\r\n\r\n"
                L"Шрифт арабского текста: системный Tahoma.\r\n\r\n"
                L"Программа работает без интернета и не собирает данные.",
                L"Offline hadith collection reader in Russian and Arabic."
                L"\r\n\r\n"
                L"Text source: isnad.link — 9 hadith collections "
                L"(Al-Arba'un an-Nawawiyya, Riyad as-Salihin, Sahih "
                L"al-Bukhari, Sahih Muslim, Sunan Abi Dawud, Sunan "
                L"at-Tirmidhi, Sunan an-Nasa'i, Sunan Ibn Majah, Silsilat "
                L"al-Ahadith as-Sahiha).\r\n\r\n"
                L"Arabic text font: system Tahoma.\r\n\r\n"
                L"The program works offline and does not collect data.");
        SetDlgItemTextW(dlg, IDC_ABOUT_TEXT, text.c_str());
        HFONT baseFont = reinterpret_cast<HFONT>(SendMessageW(
            GetDlgItem(dlg, IDOK), WM_GETFONT, 0, 0));
        if (baseFont) {
            LOGFONTW log{};
            if (GetObjectW(baseFont, sizeof(log), &log)) {
                log.lfWeight = FW_BOLD;
                ctx->boldFont = CreateFontIndirectW(&log);
                if (ctx->boldFont) {
                    SendMessageW(GetDlgItem(dlg, IDC_ABOUT_TITLE),
                                 WM_SETFONT,
                                 reinterpret_cast<WPARAM>(ctx->boldFont),
                                 TRUE);
                }
            }
        }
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
    case WM_DESTROY:
        if (ctx && ctx->boldFont) {
            DeleteObject(ctx->boldFont);
            ctx->boldFont = nullptr;
        }
        return FALSE;
    case WM_CLOSE:
        EndDialog(dlg, IDCANCEL);
        return TRUE;
    default:
        break;
    }
    return FALSE;
}

}  // namespace

std::vector<std::wstring> bookTitles(const HadithData &data,
                                     const std::string &language) {
    std::vector<std::wstring> titles;
    for (const BookInfo &info : data.books()) {
        titles.push_back(bookLabel(info, language));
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
    AboutContext ctx;
    DialogBoxParamW(host.instance, MAKEINTRESOURCEW(IDD_ABOUT), host.owner,
                    aboutProc, reinterpret_cast<LPARAM>(&ctx));
}
