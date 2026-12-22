#include "render.h"

#include "localize.h"
#include "search.h"
#include "util.h"

#include <richedit.h>

#include <algorithm>
#include <cwchar>

#ifndef EM_SETUNDOLIMIT
#define EM_SETUNDOLIMIT (WM_USER + 82)
#endif

namespace {

HMODULE g_richEditModule = nullptr;
const wchar_t *g_richEditClass = nullptr;

void appendText(RenderDocument &doc, const std::wstring &text, RunKind kind) {
    if (text.empty()) return;
    const int start = static_cast<int>(doc.text.size());
    doc.text += text;
    const int end = static_cast<int>(doc.text.size());
    if (!doc.runs.empty() && doc.runs.back().kind == kind
        && doc.runs.back().end == start) {
        doc.runs.back().end = end;
        return;
    }
    FormatRun run;
    run.start = start;
    run.end = end;
    run.kind = kind;
    doc.runs.push_back(run);
}

void appendBreak(RenderDocument &doc) {
    doc.text.push_back(L'\r');
}

void appendParagraph(RenderDocument &doc, const std::wstring &text,
                     RunKind runKind, ParagraphKind paragraphKind) {
    const int start = static_cast<int>(doc.text.size());
    appendText(doc, text, runKind);
    appendBreak(doc);
    ParagraphRange paragraph;
    paragraph.start = start;
    paragraph.end = static_cast<int>(doc.text.size());
    paragraph.kind = paragraphKind;
    doc.paragraphs.push_back(paragraph);
}

void appendTranslationParagraph(RenderDocument &doc, const std::wstring &text) {
    const int start = static_cast<int>(doc.text.size());
    appendText(doc, text, RunKind::Translation);
    appendBreak(doc);
    ParagraphRange paragraph;
    paragraph.start = start;
    paragraph.end = static_cast<int>(doc.text.size());
    paragraph.kind = ParagraphKind::Translation;
    doc.paragraphs.push_back(paragraph);
}

CHARFORMAT2W makeCharFormat(const RenderOptions &options, RunKind kind) {
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_BOLD | CFM_ITALIC | CFM_COLOR
        | CFM_BACKCOLOR;
    cf.dwEffects = 0;
    cf.crBackColor = GetSysColor(COLOR_WINDOW);
    cf.crTextColor = GetSysColor(COLOR_WINDOWTEXT);
    const std::wstring systemFace =
        options.systemFace.empty() ? std::wstring(L"Segoe UI")
                                   : options.systemFace;
    std::wstring face = systemFace;
    int size = options.translationSize;
    switch (kind) {
    case RunKind::Title:
        cf.dwEffects = CFE_BOLD;
        break;
    case RunKind::TitleArabic:
        cf.dwEffects = CFE_BOLD;
        face = options.arabicFace.empty() ? std::wstring(L"Tahoma")
                                          : options.arabicFace;
        size = options.arabicSize;
        break;
    case RunKind::Arabic:
        face = options.arabicFace.empty() ? std::wstring(L"Tahoma")
                                          : options.arabicFace;
        size = options.arabicSize;
        break;
    case RunKind::Translation:
        break;
    }
    cf.yHeight = static_cast<LONG>(std::clamp(size, 6, 72) * 20);
    wcsncpy(cf.szFaceName, face.c_str(), LF_FACESIZE - 1);
    cf.szFaceName[LF_FACESIZE - 1] = L'\0';
    return cf;
}

bool runMatchesBase(RunKind kind) {
    return kind == RunKind::Translation;
}

PARAFORMAT2 makeParagraphFormat(ParagraphKind kind, bool lastInHadith,
                                int arabicSize) {
    PARAFORMAT2 pf{};
    pf.cbSize = sizeof(pf);
    pf.dwMask = PFM_ALIGNMENT | PFM_STARTINDENT | PFM_RIGHTINDENT
        | PFM_SPACEBEFORE | PFM_SPACEAFTER;
    pf.wAlignment = PFA_LEFT;
    pf.dxStartIndent = 0;
    pf.dxRightIndent = 0;
    pf.dySpaceBefore = 0;
    pf.dySpaceAfter = 0;
    switch (kind) {
    case ParagraphKind::Title:
        pf.dxStartIndent = 220;
        pf.dxRightIndent = 100;
        pf.dySpaceBefore = 180;
        pf.dySpaceAfter = 80;
        break;
    case ParagraphKind::TitleArabic:
        pf.dwMask |= PFM_RTLPARA;
        pf.wEffects |= PFE_RTLPARA;
        pf.wAlignment = PFA_RIGHT;
        pf.dxStartIndent = 220;
        pf.dxRightIndent = 220;
        pf.dySpaceBefore = 100;
        pf.dySpaceAfter = 160;
        break;
    case ParagraphKind::Arabic:
        pf.dwMask |= PFM_RTLPARA;
        pf.wEffects |= PFE_RTLPARA;
        pf.wAlignment = PFA_RIGHT;
        pf.dxStartIndent = 220;
        pf.dxRightIndent = 220;
        pf.dySpaceAfter = 200;
        break;
    case ParagraphKind::ArabicWrap:
        pf.dwMask |= PFM_RTLPARA;
        pf.wEffects |= PFE_RTLPARA;
        pf.wAlignment = PFA_RIGHT;
        pf.dxStartIndent = 220;
        pf.dxRightIndent = 220;
        pf.dySpaceAfter = std::max<LONG>(80, arabicSize * 5);
        break;
    case ParagraphKind::Translation:
        pf.dxStartIndent = 220;
        pf.dxRightIndent = 100;
        pf.dySpaceAfter = 120;
        break;
    }
    if (lastInHadith) {
        pf.dySpaceAfter = std::max(pf.dySpaceAfter, 260L);
    }
    return pf;
}

bool sameParagraphFormat(const PARAFORMAT2 &a, const PARAFORMAT2 &b) {
    return a.wAlignment == b.wAlignment && a.wEffects == b.wEffects
        && a.dxStartIndent == b.dxStartIndent
        && a.dxRightIndent == b.dxRightIndent
        && a.dySpaceBefore == b.dySpaceBefore
        && a.dySpaceAfter == b.dySpaceAfter;
}

void selectRange(HWND edit, int start, int end) {
    CHARRANGE range{start, end};
    SendMessageW(edit, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
}

void enableRichEditBackground(HWND edit) {
    SendMessageW(edit, EM_SETBKGNDCOLOR, 0, GetSysColor(COLOR_WINDOW));
}


bool isDisplayOpenBracket(wchar_t ch) {
    return ch == L'(' || ch == L'[' || ch == L'{'
        || ch == L'\u00AB' || ch == L'\u2039';
}

bool isDisplayCloseBracket(wchar_t ch) {
    return ch == L')' || ch == L']' || ch == L'}'
        || ch == L'\u00BB' || ch == L'\u203A';
}

wchar_t matchingOpenBracket(wchar_t ch) {
    switch (ch) {
    case L')': return L'(';
    case L']': return L'[';
    case L'}': return L'{';
    case L'\u00BB': return L'\u00AB';
    case L'\u203A': return L'\u2039';
    default: return L'\0';
    }
}

wchar_t matchingCloseBracket(wchar_t ch) {
    switch (ch) {
    case L'(': return L')';
    case L'[': return L']';
    case L'{': return L'}';
    case L'\u00AB': return L'\u00BB';
    case L'\u2039': return L'\u203A';
    default: return L'\0';
    }
}

bool isArabicDisplayChar(wchar_t ch) {
    return (ch >= 0x0600 && ch <= 0x06FF)
        || (ch >= 0x0750 && ch <= 0x077F)
        || (ch >= 0x08A0 && ch <= 0x08FF)
        || (ch >= 0xFB50 && ch <= 0xFEFF);
}

int bracketBalanceScore(const std::wstring &line, bool flipOrnate) {
    std::vector<wchar_t> stack;
    int bad = 0;
    for (wchar_t ch : line) {
        if (ch == 0xFD3E) ch = flipOrnate ? L')' : L'(';
        else if (ch == 0xFD3F) ch = flipOrnate ? L'(' : L')';
        if (isDisplayOpenBracket(ch)) {
            stack.push_back(ch);
        } else if (isDisplayCloseBracket(ch)) {
            if (!stack.empty()
                && stack.back() == matchingOpenBracket(ch)) {
                stack.pop_back();
            } else {
                ++bad;
            }
        }
    }
    return bad + static_cast<int>(stack.size());
}

std::wstring normalizeBracketLine(const std::wstring &line, bool rtl) {
    bool flipOrnate = false;
    const bool hasOrnate = line.find(static_cast<wchar_t>(0xFD3E))
            != std::wstring::npos
        || line.find(static_cast<wchar_t>(0xFD3F)) != std::wstring::npos;
    if (hasOrnate) {
        const int scoreA = bracketBalanceScore(line, false);
        const int scoreB = bracketBalanceScore(line, true);
        if (scoreB < scoreA) {
            flipOrnate = true;
        } else if (scoreA == scoreB) {
            const size_t posE = line.find(static_cast<wchar_t>(0xFD3E));
            const size_t posF = line.find(static_cast<wchar_t>(0xFD3F));
            const bool firstIsE =
                posE != std::wstring::npos
                && (posF == std::wstring::npos || posE < posF);
            flipOrnate = !firstIsE;
        }
    }

    std::wstring ascii;
    ascii.reserve(line.size());
    for (wchar_t ch : line) {
        if (ch == 0xFD3E) {
            ascii.push_back(flipOrnate ? L')' : L'(');
        } else if (ch == 0xFD3F) {
            ascii.push_back(flipOrnate ? L'(' : L')');
        } else {
            ascii.push_back(ch);
        }
    }

    struct OpenEntry {
        wchar_t ch;
        size_t pos;
    };
    std::vector<OpenEntry> stack;
    std::vector<bool> keep(ascii.size(), false);
    std::wstring replaced = ascii;
    for (size_t i = 0; i < ascii.size(); ++i) {
        const wchar_t ch = ascii[i];
        if (isDisplayOpenBracket(ch)) {
            stack.push_back({ch, i});
            continue;
        }
        if (!isDisplayCloseBracket(ch)) continue;
        const wchar_t want = matchingOpenBracket(ch);
        int found = -1;
        for (int k = static_cast<int>(stack.size()) - 1; k >= 0; --k) {
            if (stack[static_cast<size_t>(k)].ch == want) {
                found = k;
                break;
            }
        }
        if (found >= 0) {
            const OpenEntry opener = stack[static_cast<size_t>(found)];
            stack.resize(static_cast<size_t>(found));
            keep[opener.pos] = true;
            keep[i] = true;
        } else if (!stack.empty()) {
            const OpenEntry opener = stack.back();
            stack.pop_back();
            replaced[i] = matchingCloseBracket(opener.ch);
            keep[opener.pos] = true;
            keep[i] = true;
        }
    }

    std::wstring clean;
    clean.reserve(ascii.size());
    bool hasArabic = false;
    for (size_t i = 0; i < ascii.size(); ++i) {
        wchar_t ch = ascii[i];
        if (isDisplayOpenBracket(ch) || isDisplayCloseBracket(ch)) {
            if (!keep[i]) continue;
            ch = replaced[i];
        }
        if (isArabicDisplayChar(ch)) hasArabic = true;
        clean.push_back(ch);
    }

    if (!rtl && !hasArabic) return clean;

    // Pin bracket direction explicitly. RichEdit may otherwise resolve
    // neutral brackets around a right-to-left insertion to the direction of
    // that insertion (or leave a bracket at a wrapped line boundary without
    // mirroring), which makes opening and closing brackets face the same way.
    const wchar_t mark = rtl ? L'\u200F' : L'\u200E';
    std::wstring wrapped;
    wrapped.reserve(clean.size() + 16);
    for (wchar_t ch : clean) {
        if (isDisplayOpenBracket(ch) || isDisplayCloseBracket(ch)) {
            if (wrapped.empty() || wrapped.back() != mark) {
                wrapped.push_back(mark);
            }
            wrapped.push_back(ch);
            wrapped.push_back(mark);
        } else {
            wrapped.push_back(ch);
        }
    }
    return wrapped;
}

std::wstring normalizeDisplayBrackets(const std::wstring &text, bool rtl) {
    std::wstring out;
    out.reserve(text.size() + 32);
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = start;
        while (end < text.size() && text[end] != L'\n' && text[end] != L'\r') {
            ++end;
        }
        out += normalizeBracketLine(
            text.substr(start, end - start), rtl);
        if (end >= text.size()) break;
        out.push_back(text[end]);
        start = end + 1;
    }
    return out;
}

}

std::wstring sanitizeArabicText(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size() + 32);
    for (wchar_t ch : text) {
        switch (ch) {
        case 0x06D6: out += L"\u0635\u0644\u0649"; break;
        case 0x06D7: out += L"\u0642\u0644\u0649"; break;
        case 0x06D8: out += L"\u0644\u0627\u0632\u0645"; break;
        case 0x06D9: out += L"\u0644\u0627"; break;
        case 0x06DA: out += L"\u062C"; break;
        case 0x06DB: out += L"\u2026"; break;
        case 0x06DC: out += L"\u0633"; break;
        case 0x06E9: out += L"\u0633\u062C\u062F\u0629"; break;
        case 0xFDFA:
            out += L"\u0635\u0644\u0649 \u0627\u0644\u0644\u0647 "
                   L"\u0639\u0644\u064A\u0647 \u0648\u0633\u0644\u0645";
            break;
        case 0xFDFB:
            out += L"\u062C\u0644 \u062C\u0644\u0627\u0644\u0647";
            break;
        case 0x00A0: out.push_back(L' '); break;
        default:
            if ((ch >= 0x06D6 && ch <= 0x06ED)
                || ch == 0x200B || ch == 0x200C || ch == 0x200D
                || ch == 0x200E || ch == 0x200F || ch == 0xFEFF
                || ch == 0x202A || ch == 0x202B || ch == 0x202C
                || ch == 0x00AD) {
                break;
            }
            out.push_back(ch);
            break;
        }
    }
    return normalizeDisplayBrackets(out, true);
}

namespace {

const wchar_t kSalawatRu[] =
    L"\u043C\u0438\u0440 \u0435\u043C\u0443 \u0438 "
    L"\u0431\u043B\u0430\u0433\u043E\u0441\u043B\u043E"
    L"\u0432\u0435\u043D\u0438\u0435 \u0410\u043B\u043B"
    L"\u0430\u0445\u0430";
const wchar_t kSalawatEn[] =
    L"peace and blessings of Allah be upon him";

bool isEnglishLanguage(const std::string &language) {
    std::string lower;
    lower.reserve(language.size());
    for (unsigned char c : language) {
        if (c >= 'A' && c <= 'Z') {
            lower.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            lower.push_back(static_cast<char>(c));
        }
    }
    return lower == "en" || lower == "english"
        || lower.rfind("en-", 0) == 0 || lower.rfind("en_", 0) == 0;
}

bool isOpenBeforeSalawat(wchar_t ch) {
    const std::wstring opens = L"([{\u00AB\u2039\u201E\u201C\"'";
    return opens.find(ch) != std::wstring::npos;
}

bool isNoCommaBeforeSalawat(wchar_t ch) {
    const std::wstring punctuation = L":;\u2014\u2013-.!?\u2026";
    return punctuation.find(ch) != std::wstring::npos;
}

bool isCloseAfterSalawat(wchar_t ch) {
    const std::wstring closes =
        L".,;:!?\u2026)]}\u00BB\u203A\u201D\"'\u2014\u2013-"
        L"([{\u00AB\u2039\u201E\u201C";
    return closes.find(ch) != std::wstring::npos;
}

bool isOpeningAfterSalawat(wchar_t ch) {
    const std::wstring opens = L"([{\u00AB\u2039\u201E\u201C";
    return opens.find(ch) != std::wstring::npos;
}

bool isTightPunctuation(wchar_t ch) {
    const std::wstring tight = L".,;:!?\u2026)]}\u00BB\u203A\u201D\"'";
    return tight.find(ch) != std::wstring::npos;
}

bool isSalawatSpace(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

std::wstring applySalawatPunctuation(const std::wstring &text,
                                    const std::wstring &salawat) {
    const wchar_t token = L'\x01';
    if (text.find(token) == std::wstring::npos) return text;
    std::vector<std::wstring> segments;
    size_t start = 0;
    while (true) {
        const size_t hit = text.find(token, start);
        if (hit == std::wstring::npos) {
            segments.push_back(text.substr(start));
            break;
        }
        segments.push_back(text.substr(start, hit - start));
        start = hit + 1;
    }
    std::wstring out = segments[0];
    for (size_t i = 1; i < segments.size(); ++i) {
        const std::wstring &seg = segments[i];
        size_t leftLen = out.size();
        while (leftLen > 0 && isSalawatSpace(out[leftLen - 1])) --leftLen;
        const std::wstring left = out.substr(0, leftLen);
        const wchar_t prev = left.empty() ? L'\0' : left.back();
        size_t rs = 0;
        while (rs < seg.size() && isSalawatSpace(seg[rs])) ++rs;
        const wchar_t nxt = rs < seg.size() ? seg[rs] : L'\0';
        const bool addLead =
            prev != L'\0' && prev != L','
            && !isOpenBeforeSalawat(prev) && !isNoCommaBeforeSalawat(prev);
        const bool addTrail =
            nxt != L'\0' && nxt != L',' && !isCloseAfterSalawat(nxt);
        if (addLead) {
            out = left + L", ";
        } else if (prev != L'\0' && !isOpenBeforeSalawat(prev)) {
            out = left + L" ";
        } else {
            out = left;
        }
        out += salawat;
        if (addTrail) {
            out.push_back(L',');
            if (!seg.empty() && !isSalawatSpace(seg[0])) out.push_back(L' ');
            out += seg;
        } else if (isTightPunctuation(nxt)) {
            size_t ts = 0;
            while (ts < seg.size() && isSalawatSpace(seg[ts])) ++ts;
            out += seg.substr(ts);
        } else if (isOpeningAfterSalawat(nxt) && !seg.empty()
                   && !isSalawatSpace(seg[0])) {
            out.push_back(L' ');
            out += seg;
        } else {
            out += seg;
        }
    }
    std::wstring normalized;
    normalized.reserve(out.size());
    bool pendingSpace = false;
    for (wchar_t ch : out) {
        if (isSalawatSpace(ch)) {
            if (!normalized.empty()) pendingSpace = true;
            continue;
        }
        if (pendingSpace) {
            normalized.push_back(L' ');
            pendingSpace = false;
        }
        normalized.push_back(ch);
    }
    return normalized;
}

}  // namespace

std::wstring sanitizeTranslationText(const std::wstring &text,
                                     const std::string &language) {
    const bool english = isEnglishLanguage(language);
    const std::wstring salawat = english ? kSalawatEn : kSalawatRu;
    const std::wstring majesty = english
        ? L"Glorious is His Majesty"
        : L"\u0432\u0435\u043B\u0438\u043A \u0415\u0433\u043E "
          L"\u0432\u0435\u043B\u0438\u0447\u0438\u0435";
    std::wstring out;
    out.reserve(text.size() + 32);
    for (wchar_t ch : text) {
        switch (ch) {
        case 0xFDFA: out.push_back(L'\x01'); break;
        case 0xFDFB:
            out += majesty;
            break;
        case 0x00A0: out.push_back(L' '); break;
        default:
            if ((ch >= 0x06D6 && ch <= 0x06ED)
                || ch == 0x200B || ch == 0x200C || ch == 0x200D
                || ch == 0x200E || ch == 0x200F || ch == 0xFEFF
                || ch == 0x202A || ch == 0x202B || ch == 0x202C
                || ch == 0x00AD) {
                break;
            }
            out.push_back(ch);
            break;
        }
    }
    return normalizeDisplayBrackets(applySalawatPunctuation(out, salawat),
                                    false);
}

bool loadRichEditLibrary() {
    if (g_richEditModule && g_richEditClass) return true;
    g_richEditModule = LoadLibraryW(L"Msftedit.dll");
    if (g_richEditModule) {
        g_richEditClass = L"RICHEDIT50W";
        return true;
    }
    g_richEditModule = LoadLibraryW(L"Riched20.dll");
    if (g_richEditModule) {
        g_richEditClass = L"RICHEDIT20W";
        return true;
    }
    return false;
}

const wchar_t *richEditClassName() {
    return g_richEditClass ? g_richEditClass : L"RichEdit20W";
}

const HadithRange *RenderDocument::rangeForHadith(int number) const {
    for (const HadithRange &range : hadiths) {
        if (range.number == number) return &range;
    }
    return nullptr;
}

int RenderDocument::hadithAtPosition(int position) const {
    if (hadiths.empty()) return 0;
    for (const HadithRange &range : hadiths) {
        if (position >= range.start && position < range.end) {
            return range.number;
        }
    }
    if (position >= hadiths.back().end) return hadiths.back().number;
    return hadiths.front().number;
}

void appendArabicText(RenderDocument &doc, const std::wstring &text,
                      const RenderOptions &options) {
    if (options.wrapWidth <= 0 || text.empty()) {
        appendParagraph(doc, text, RunKind::Arabic, ParagraphKind::Arabic);
        return;
    }
    std::vector<std::wstring> words;
    std::wstring word;
    for (wchar_t ch : text) {
        if (ch == L' ') {
            if (!word.empty()) {
                words.push_back(word);
                word.clear();
            }
        } else {
            word.push_back(ch);
        }
    }
    if (!word.empty()) words.push_back(word);
    if (words.empty()) {
        appendParagraph(doc, L"", RunKind::Arabic, ParagraphKind::Arabic);
        return;
    }
    HDC dc = CreateCompatibleDC(nullptr);
    const int dpiY = dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
    const int dpiX = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    const std::wstring face = options.arabicFace.empty()
        ? std::wstring(L"Tahoma") : options.arabicFace;
    HFONT font = CreateFontW(
        -std::max(6, MulDiv(options.arabicSize, dpiY > 0 ? dpiY : 96, 72)),
        0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, face.c_str());
    HGDIOBJ oldFont = dc && font ? SelectObject(dc, font) : nullptr;
    auto measure = [&](const std::wstring &value) -> int {
        if (!dc) return static_cast<int>(value.size()) * 12;
        SIZE sz{};
        GetTextExtentPoint32W(dc, value.c_str(), static_cast<int>(value.size()),
                              &sz);
        return sz.cx;
    };
    const int spaceWidth = measure(L" ");
    const int maxWidth = std::max(
        120, options.wrapWidth
                 - MulDiv(180, dpiX > 0 ? dpiX : 96, 1440) - 28);
    std::vector<std::wstring> lines;
    std::wstring line;
    int lineWidth = 0;
    for (const std::wstring &w : words) {
        const int ww = measure(w);
        if (line.empty()) {
            line = w;
            lineWidth = ww;
        } else if (lineWidth + spaceWidth + ww <= maxWidth) {
            line += L' ';
            line += w;
            lineWidth += spaceWidth + ww;
        } else {
            lines.push_back(line);
            line = w;
            lineWidth = ww;
        }
    }
    if (!line.empty()) lines.push_back(line);
    if (dc) {
        if (oldFont) SelectObject(dc, oldFont);
        DeleteDC(dc);
    }
    if (font) DeleteObject(font);
    for (size_t i = 0; i < lines.size(); ++i) {
        const int start = static_cast<int>(doc.text.size());
        appendText(doc, lines[i], RunKind::Arabic);
        appendBreak(doc);
        ParagraphRange paragraph;
        paragraph.start = start;
        paragraph.end = static_cast<int>(doc.text.size());
        paragraph.kind = (i + 1 < lines.size()) ? ParagraphKind::ArabicWrap
                                                : ParagraphKind::Arabic;
        doc.paragraphs.push_back(paragraph);
    }
}

RenderDocument buildRenderDocument(const Section &section,
                                   const RenderOptions &options) {
    RenderDocument doc;
    const bool showArabic = options.showArabic;
    const bool showTranslation = options.showTranslation;
    const std::string translationLanguage =
        options.translationLanguage.empty() ? std::string("ru")
                                            : options.translationLanguage;

    for (const Hadith &hadith : section.hadiths) {
        const int hadithStart = static_cast<int>(doc.text.size());

        const std::wstring cleanTitle = sanitizeTranslationText(
            wide(hadith.titleFor(translationLanguage)), translationLanguage);
        std::wstring header = tr(L"Хадис ", L"Hadith ")
            + std::to_wstring(hadith.n);
        if (!cleanTitle.empty()) {
            header += L" — " + cleanTitle;
        }
        appendParagraph(doc, header, RunKind::Title, ParagraphKind::Title);

        if (showArabic) {
            if (!hadith.arabicTitle.empty()) {
                const std::wstring titleText =
                    sanitizeArabicText(wide(hadith.arabicTitle));
                if (!titleText.empty()) {
                    appendParagraph(doc, titleText, RunKind::TitleArabic,
                                    ParagraphKind::TitleArabic);
                }
            }
            for (const std::string &paragraph : hadith.arabic) {
                const std::wstring text =
                    sanitizeArabicText(wide(paragraph));
                if (!text.empty()) appendArabicText(doc, text, options);
            }
        }
        if (showTranslation) {
            bool firstRussian = true;
            const std::vector<std::string> &paragraphs =
                hadith.paragraphsFor(translationLanguage);
            for (const std::string &paragraph : paragraphs) {
                const std::wstring text = sanitizeTranslationText(
                    wide(paragraph), translationLanguage);
                if (firstRussian && !cleanTitle.empty()
                    && text == cleanTitle) {
                    firstRussian = false;
                    continue;
                }
                firstRussian = false;
                if (!text.empty()) appendTranslationParagraph(doc, text);
            }
        }

        if (!doc.paragraphs.empty()) doc.paragraphs.back().lastInHadith = true;
        HadithRange range;
        range.number = hadith.n;
        range.start = hadithStart;
        range.end = static_cast<int>(doc.text.size());
        doc.hadiths.push_back(range);
    }
    if (doc.paragraphs.empty()) {
        appendTranslationParagraph(
            doc,
            tr(L"В этом разделе нет хадисов. Выберите другой раздел.",
               L"There are no hadiths in this section. Choose another "
               L"section."));
    }
    return doc;
}

void applyDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                             const RenderOptions &options) {
    if (!richEdit) return;
    SendMessageW(richEdit, WM_SETREDRAW, FALSE, 0);
    const LRESULT oldEventMask =
        SendMessageW(richEdit, EM_SETEVENTMASK, 0, 0);
    SendMessageW(richEdit, EM_SETREADONLY, FALSE, 0);
    SendMessageW(richEdit, EM_SETUNDOLIMIT, 0, 0);
    enableRichEditBackground(richEdit);

    const CHARFORMAT2W base = makeCharFormat(options, RunKind::Translation);
    SendMessageW(richEdit, EM_SETCHARFORMAT, SCF_DEFAULT,
                 reinterpret_cast<LPARAM>(&base));
    SendMessageW(richEdit, WM_SETTEXT, 0,
                 reinterpret_cast<LPARAM>(doc.text.c_str()));

    for (const FormatRun &run : doc.runs) {
        if (run.end <= run.start || runMatchesBase(run.kind)) continue;
        CHARFORMAT2W cf = makeCharFormat(options, run.kind);
        selectRange(richEdit, run.start, run.end);
        SendMessageW(richEdit, EM_SETCHARFORMAT, SCF_SELECTION,
                     reinterpret_cast<LPARAM>(&cf));
    }

    const PARAFORMAT2 baseParagraph = makeParagraphFormat(
        ParagraphKind::Translation, false, options.arabicSize);
    const int totalLength = static_cast<int>(
        SendMessageW(richEdit, WM_GETTEXTLENGTH, 0, 0));
    selectRange(richEdit, 0, totalLength);
    SendMessageW(richEdit, EM_SETPARAFORMAT, 0,
                 reinterpret_cast<LPARAM>(&baseParagraph));

    size_t index = 0;
    while (index < doc.paragraphs.size()) {
        const ParagraphRange &first = doc.paragraphs[index];
        if (first.end <= first.start) {
            ++index;
            continue;
        }
        PARAFORMAT2 pf = makeParagraphFormat(first.kind, first.lastInHadith,
                                             options.arabicSize);
        if (sameParagraphFormat(pf, baseParagraph)) {
            ++index;
            continue;
        }
        size_t last = index;
        int groupEnd = first.end;
        while (last + 1 < doc.paragraphs.size()) {
            const ParagraphRange &next = doc.paragraphs[last + 1];
            if (next.end <= next.start) break;
            const PARAFORMAT2 nextPf = makeParagraphFormat(
                next.kind, next.lastInHadith, options.arabicSize);
            if (!sameParagraphFormat(nextPf, pf)) break;
            ++last;
            groupEnd = next.end;
        }
        selectRange(richEdit, first.start, groupEnd);
        SendMessageW(richEdit, EM_SETPARAFORMAT, 0,
                     reinterpret_cast<LPARAM>(&pf));
        index = last + 1;
    }

    SendMessageW(richEdit, EM_SETREADONLY, TRUE, 0);
    SendMessageW(richEdit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(richEdit, EM_SETMODIFY, FALSE, 0);
    selectRange(richEdit, 0, 0);
    SendMessageW(richEdit, EM_SETEVENTMASK, 0, oldEventMask);
    SendMessageW(richEdit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(richEdit, nullptr, TRUE);
}

void appendRenderDocument(RenderDocument &doc, const RenderDocument &chunk) {
    const int offset = static_cast<int>(doc.text.size());
    doc.text += chunk.text;
    for (const FormatRun &run : chunk.runs) {
        if (run.end <= run.start) continue;
        FormatRun shifted;
        shifted.start = run.start + offset;
        shifted.end = run.end + offset;
        shifted.kind = run.kind;
        if (!doc.runs.empty() && doc.runs.back().kind == shifted.kind
            && doc.runs.back().end == shifted.start) {
            doc.runs.back().end = shifted.end;
        } else {
            doc.runs.push_back(shifted);
        }
    }
    for (const ParagraphRange &paragraph : chunk.paragraphs) {
        ParagraphRange shifted = paragraph;
        shifted.start += offset;
        shifted.end += offset;
        doc.paragraphs.push_back(shifted);
    }
    for (const HadithRange &range : chunk.hadiths) {
        HadithRange shifted = range;
        shifted.start += offset;
        shifted.end += offset;
        doc.hadiths.push_back(shifted);
    }
}

void appendDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                              const RenderOptions &options, int offset) {
    if (!richEdit || doc.text.empty() || offset < 0) return;
    CHARRANGE savedSelection{0, 0};
    SendMessageW(richEdit, EM_EXGETSEL, 0,
                 reinterpret_cast<LPARAM>(&savedSelection));
    const int savedFirstLine = static_cast<int>(
        SendMessageW(richEdit, EM_GETFIRSTVISIBLELINE, 0, 0));

    SendMessageW(richEdit, WM_SETREDRAW, FALSE, 0);
    const LRESULT oldEventMask =
        SendMessageW(richEdit, EM_SETEVENTMASK, 0, 0);
    SendMessageW(richEdit, EM_SETREADONLY, FALSE, 0);
    SendMessageW(richEdit, EM_SETUNDOLIMIT, 0, 0);

    selectRange(richEdit, offset, offset);
    SendMessageW(richEdit, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(doc.text.c_str()));
    const int insertedEnd = offset + static_cast<int>(doc.text.size());

    const CHARFORMAT2W base = makeCharFormat(options, RunKind::Translation);
    selectRange(richEdit, offset, insertedEnd);
    SendMessageW(richEdit, EM_SETCHARFORMAT, SCF_SELECTION,
                 reinterpret_cast<LPARAM>(&base));
    for (const FormatRun &run : doc.runs) {
        if (run.end <= run.start || runMatchesBase(run.kind)) continue;
        CHARFORMAT2W cf = makeCharFormat(options, run.kind);
        selectRange(richEdit, offset + run.start, offset + run.end);
        SendMessageW(richEdit, EM_SETCHARFORMAT, SCF_SELECTION,
                     reinterpret_cast<LPARAM>(&cf));
    }

    const PARAFORMAT2 baseParagraph = makeParagraphFormat(
        ParagraphKind::Translation, false, options.arabicSize);
    selectRange(richEdit, offset, insertedEnd);
    SendMessageW(richEdit, EM_SETPARAFORMAT, 0,
                 reinterpret_cast<LPARAM>(&baseParagraph));
    size_t index = 0;
    while (index < doc.paragraphs.size()) {
        const ParagraphRange &first = doc.paragraphs[index];
        if (first.end <= first.start) {
            ++index;
            continue;
        }
        PARAFORMAT2 pf = makeParagraphFormat(first.kind, first.lastInHadith,
                                              options.arabicSize);
        if (sameParagraphFormat(pf, baseParagraph)) {
            ++index;
            continue;
        }
        size_t last = index;
        int groupEnd = first.end;
        while (last + 1 < doc.paragraphs.size()) {
            const ParagraphRange &next = doc.paragraphs[last + 1];
            if (next.end <= next.start) break;
            const PARAFORMAT2 nextPf = makeParagraphFormat(
                next.kind, next.lastInHadith, options.arabicSize);
            if (!sameParagraphFormat(nextPf, pf)) break;
            ++last;
            groupEnd = next.end;
        }
        selectRange(richEdit, offset + first.start, offset + groupEnd);
        SendMessageW(richEdit, EM_SETPARAFORMAT, 0,
                     reinterpret_cast<LPARAM>(&pf));
        index = last + 1;
    }

    SendMessageW(richEdit, EM_SETREADONLY, TRUE, 0);
    SendMessageW(richEdit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(richEdit, EM_SETMODIFY, FALSE, 0);
    selectRange(richEdit, savedSelection.cpMin, savedSelection.cpMax);
    const int currentFirstLine = static_cast<int>(
        SendMessageW(richEdit, EM_GETFIRSTVISIBLELINE, 0, 0));
    if (currentFirstLine != savedFirstLine) {
        SendMessageW(richEdit, EM_LINESCROLL, 0,
                     savedFirstLine - currentFirstLine);
    }
    SendMessageW(richEdit, EM_SETEVENTMASK, 0, oldEventMask);
    SendMessageW(richEdit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(richEdit, nullptr, TRUE);
}

void scrollToHadith(HWND richEdit, const RenderDocument &doc, int hadith) {
    if (!richEdit) return;
    const HadithRange *range = doc.rangeForHadith(hadith);
    if (!range) return;
    const int lineCount =
        static_cast<int>(SendMessageW(richEdit, EM_GETLINECOUNT, 0, 0));
    if (lineCount <= 1) return;
    const int firstLine = static_cast<int>(
        SendMessageW(richEdit, EM_EXLINEFROMCHAR, 0, range->start));
    const int lastChar = std::max(range->start, range->end - 1);
    const int lastLine = static_cast<int>(
        SendMessageW(richEdit, EM_EXLINEFROMCHAR, 0, lastChar));
    const int midLine = std::max(0, (firstLine + lastLine) / 2);
    const int firstVisible = static_cast<int>(
        SendMessageW(richEdit, EM_GETFIRSTVISIBLELINE, 0, 0));

    int visibleLines = 0;
    SCROLLINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE;
    if (GetScrollInfo(richEdit, SB_VERT, &info) && info.nPage > 0
        && info.nMax > 0) {
        const double averageLineHeight =
            static_cast<double>(info.nMax) / static_cast<double>(lineCount);
        if (averageLineHeight > 0.0) {
            visibleLines =
                static_cast<int>(static_cast<double>(info.nPage)
                                 / averageLineHeight);
        }
    }
    if (visibleLines <= 0) {
        RECT rc{};
        GetClientRect(richEdit, &rc);
        visibleLines = std::max(1, static_cast<int>(rc.bottom - rc.top) / 20);
    }
    int desiredFirst = midLine - std::max(1, visibleLines) / 2;
    desiredFirst = std::clamp(desiredFirst, 0, std::max(0, lineCount - 1));
    const int delta = desiredFirst - firstVisible;
    if (delta != 0) {
        SendMessageW(richEdit, EM_LINESCROLL, 0, delta);
    }
}

void focusHadith(HWND richEdit, const RenderDocument &doc, int hadith) {
    if (!richEdit) return;
    const HadithRange *range = doc.rangeForHadith(hadith);
    if (!range) return;
    selectRange(richEdit, range->start, range->start);
    scrollToHadith(richEdit, doc, hadith);
}

void highlightHadithBlock(HWND richEdit, const RenderDocument &doc, int hadith) {
    if (!richEdit) return;
    const HadithRange *range = doc.rangeForHadith(hadith);
    if (!range) return;
    int blockEnd = range->end;
    while (blockEnd > range->start && doc.text[blockEnd - 1] == L'\r') {
        --blockEnd;
    }
    selectRange(richEdit, range->start, blockEnd);
    scrollToHadith(richEdit, doc, hadith);
}

void highlightQuery(HWND richEdit, const RenderDocument &doc, int hadith,
                    const std::vector<std::wstring> &words) {
    if (!richEdit) return;
    const HadithRange *range = doc.rangeForHadith(hadith);
    if (!range) return;
    const auto ranges =
        findQueryRangesWide(doc.text, range->start, range->end, words);
    SendMessageW(richEdit, WM_SETREDRAW, FALSE, 0);
    if (!ranges.empty()) {
        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_COLOR | CFM_BACKCOLOR;
        cf.dwEffects = 0;
        cf.crTextColor = GetSysColor(COLOR_HIGHLIGHTTEXT);
        cf.crBackColor = GetSysColor(COLOR_HIGHLIGHT);
        for (const auto &match : ranges) {
            selectRange(richEdit, match.first, match.second);
            SendMessageW(richEdit, EM_SETCHARFORMAT, SCF_SELECTION,
                         reinterpret_cast<LPARAM>(&cf));
        }
    }
    selectRange(richEdit, range->start, range->start);
    scrollToHadith(richEdit, doc, hadith);
    SendMessageW(richEdit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(richEdit, nullptr, TRUE);
}
