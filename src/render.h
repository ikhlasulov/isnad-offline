#pragma once

#include <string>
#include <utility>
#include <vector>

#include "hadith.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

enum class RunKind {
    Title,
    TitleArabic,
    Arabic,
    Translation,
};

enum class ParagraphKind {
    Title,
    TitleArabic,
    Arabic,
    ArabicWrap,
    Translation,
};

struct FormatRun {
    int start = 0;
    int end = 0;
    RunKind kind = RunKind::Translation;
};

struct ParagraphRange {
    int start = 0;
    int end = 0;
    ParagraphKind kind = ParagraphKind::Translation;
    bool lastInHadith = false;
};

struct HadithRange {
    int number = 0;
    int start = 0;
    int end = 0;
};

struct RenderOptions {
    bool showArabic = true;
    bool showTranslation = true;
    int arabicSize = 26;
    int translationSize = 11;
    int wrapWidth = 0;
    std::wstring systemFace = L"Segoe UI";
    std::wstring arabicFace = L"Tahoma";
    // Translation language code; missing translations fall back to Russian.
    std::string translationLanguage = "ru";
};

struct RenderDocument {
    std::wstring text;
    std::vector<FormatRun> runs;
    std::vector<ParagraphRange> paragraphs;
    std::vector<HadithRange> hadiths;

    const HadithRange *rangeForHadith(int number) const;
    int hadithAtPosition(int position) const;
};

// Loads Msftedit.dll (RICHEDIT50W) with fallback to Riched20.dll
// (RichEdit20W). The returned class name stays valid for the process lifetime.
bool loadRichEditLibrary();
const wchar_t *richEditClassName();

// Replaces characters that Tahoma cannot render with readable equivalents.
std::wstring sanitizeArabicText(const std::wstring &text);
std::wstring sanitizeTranslationText(const std::wstring &text,
                                     const std::string &language = "ru");

RenderDocument buildRenderDocument(const Section &section,
                                   const RenderOptions &options);
void applyDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                             const RenderOptions &options);
// Appends a chunk render document (with offsets starting at zero) to an
// already accumulated document and to the existing RichEdit control.
void appendRenderDocument(RenderDocument &doc, const RenderDocument &chunk);
void appendDocumentToRichEdit(HWND richEdit, const RenderDocument &doc,
                              const RenderOptions &options, int offset);

// Centers the hadith block vertically in the visible RichEdit area.
void scrollToHadith(HWND richEdit, const RenderDocument &doc, int hadith);
// Collapses the caret at the start of the hadith and centers it.
void focusHadith(HWND richEdit, const RenderDocument &doc, int hadith);
// Selects the whole hadith block (system highlight colours) and centers it.
void highlightHadithBlock(HWND richEdit, const RenderDocument &doc, int hadith);

std::vector<std::pair<int, int>> findQueryRangesWide(
    const std::wstring &text, int start, int end,
    const std::vector<std::wstring> &words);
// Colours query matches inside the hadith and centers it.
void highlightQuery(HWND richEdit, const RenderDocument &doc, int hadith,
                    const std::vector<std::wstring> &words);
