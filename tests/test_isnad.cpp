#include "../src/hadith.h"
#include "../src/localize.h"
#include "json.h"
#include "../src/render.h"
#include "../src/search.h"
#include "../src/settings.h"
#include "../src/util.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <string>
#include <vector>

namespace {

int g_failed = 0;
int g_passed = 0;

void check(bool condition, const char *expression, const char *file, int line) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("FAIL %s:%d: %s\n", file, line, expression);
    }
}

#define CHECK(expr) check((expr), #expr, __FILE__, __LINE__)

std::wstring tempPath(const wchar_t *name) {
    wchar_t dir[MAX_PATH * 2];
    DWORD size = GetTempPathW(static_cast<DWORD>(std::size(dir)), dir);
    std::wstring base(dir, size);
    if (!base.empty() && base.back() != L'\\' && base.back() != L'/') {
        base += L"\\";
    }
    base += L"isnad-offline-tests-";
    base += std::to_wstring(GetCurrentProcessId());
    ensureDirectory(base);
    return base + L"\\" + name;
}

void testUtilAndJson() {
    const std::wstring russian = L"Привет, мир! Ёжик и ещё текст.";
    CHECK(wide(utf8(russian)) == russian);
    CHECK(utf8(wide("Проверка UTF-8")) == "Проверка UTF-8");
    CHECK(trimWide(L"  abc \t ") == L"abc");
    CHECK(lowerWide(L"Привет ABC") == L"привет abc");

    const std::wstring path = tempPath(L"util-roundtrip.json");
    const std::string content = "{\"текст\":\"Привет\"}";
    CHECK(writeFileAtomicUtf8(path, content));
    std::string loaded;
    CHECK(readFileUtf8(path, loaded));
    CHECK(loaded == content);
    std::string missing;
    CHECK(!readFileUtf8(tempPath(L"does-not-exist.bin"), missing));
    DeleteFileW(path.c_str());

    Json root = Json::parse(
        "{\"version\":3,\"name\":\"\\u0425\\u0430\\u0434\\u0438\\u0441\","
        "\"list\":[1,2,3],\"ok\":true,\"num\":12.5}");
    CHECK(root.isObject());
    CHECK(root.get("version").asInt() == 3);
    CHECK(root.get("name").asString() == "Хадис");
    CHECK(root.get("list").array().size() == 3);
    CHECK(root.get("ok").asBool());
    CHECK(root.get("num").asDouble() == 12.5);
    const std::string dumped = root.dump(0);
    const Json reparsed = Json::parse(dumped);
    CHECK(reparsed.get("name").asString() == "Хадис");
    std::string error;
    CHECK(Json::parse("{broken", &error).isNull());
    CHECK(!error.empty());
}

void testSettings() {
    AppSettings defaults;
    defaults.clamp();
    CHECK(defaults.showArabic);
    CHECK(defaults.showTranslation);
    CHECK(defaults.arabicSize == 26);
    CHECK(defaults.translationSize == 11);
    CHECK(defaults.openLastPosition);
    CHECK(defaults.language == "ru");
    CHECK(defaults.contentLanguage == "ru");

    AppSettings s;
    s.showArabic = true;
    s.showTranslation = false;
    s.arabicSize = 34;
    s.translationSize = 14;
    s.openLastPosition = false;
    s.lastBook = 4;
    s.lastSection = 12;
    s.lastHadith = 345;
    s.windowSaved = true;
    s.windowX = 40;
    s.windowY = 50;
    s.windowW = 1200;
    s.windowH = 800;
    s.windowMaximized = true;
    s.activeTab = 1;
    s.language = "en";
    s.contentLanguage = "en";

    const Json json = settingsToJson(s);
    AppSettings loaded;
    settingsFromJson(json, loaded);
    CHECK(loaded.showArabic);
    CHECK(!loaded.showTranslation);
    CHECK(loaded.arabicSize == 34);
    CHECK(loaded.translationSize == 14);
    CHECK(!loaded.openLastPosition);
    CHECK(loaded.lastBook == 4 && loaded.lastSection == 12
          && loaded.lastHadith == 345);
    CHECK(loaded.windowSaved && loaded.windowX == 40 && loaded.windowY == 50);
    CHECK(loaded.windowW == 1200 && loaded.windowH == 800);
    CHECK(loaded.windowMaximized);
    CHECK(loaded.activeTab == 1);
    CHECK(loaded.language == "en");
    CHECK(loaded.contentLanguage == "en");

    AppSettings clamped;
    clamped.showArabic = false;
    clamped.showTranslation = false;
    clamped.arabicSize = 500;
    clamped.translationSize = 1;
    clamped.lastBook = 999;
    clamped.lastSection = 0;
    clamped.lastHadith = 0;
    clamped.activeTab = 9;
    clamped.language = "de";
    clamped.contentLanguage = "fr";
    clamped.clamp();
    CHECK(clamped.showArabic);
    CHECK(clamped.arabicSize == 40);
    CHECK(clamped.translationSize == 9);
    CHECK(clamped.lastBook == HadithData::bookCount());
    CHECK(clamped.lastSection == 1);
    CHECK(clamped.lastHadith == 1);
    CHECK(clamped.activeTab == 1);
    CHECK(clamped.language == "ru");
    CHECK(clamped.contentLanguage == "ru");

    const std::wstring path = tempPath(L"settings.json");
    CHECK(s.save(path));
    AppSettings fromDisk;
    CHECK(fromDisk.load(path));
    CHECK(fromDisk.lastBook == 4 && fromDisk.lastSection == 12
          && fromDisk.lastHadith == 345);
    CHECK(fromDisk.showArabic);
    CHECK(!fromDisk.showTranslation);
    CHECK(fromDisk.language == "en");
    CHECK(fromDisk.contentLanguage == "en");
    DeleteFileW(path.c_str());

    const std::wstring langPath = tempPath(L"settings-language.json");
    CHECK(writeFileAtomicUtf8(
        langPath,
        "{\"layout_version\":2,\"language\":\"klingon\","
        "\"content_language\":\"xx\"}"));
    AppSettings langConfig;
    langConfig.language = "en";
    langConfig.contentLanguage = "en";
    CHECK(langConfig.load(langPath));
    CHECK(langConfig.language == "ru");
    CHECK(langConfig.contentLanguage == "ru");
    DeleteFileW(langPath.c_str());

    // Incompatible or damaged configs are recreated with defaults.
    const std::wstring oldPath = tempPath(L"settings-old.json");
    CHECK(writeFileAtomicUtf8(
        oldPath,
        "{\"layout_version\":1,\"last_book\":4,\"last_section\":12,"
        "\"last_hadith\":345,\"show_translation\":false,"
        "\"window_x\":1,\"window_y\":2,\"window_w\":1300,\"window_h\":900}"));
    AppSettings oldConfig;
    oldConfig.lastBook = 2;
    CHECK(!oldConfig.load(oldPath));
    CHECK(oldConfig.lastBook == 1);
    CHECK(oldConfig.lastSection == 1 && oldConfig.lastHadith == 1);
    CHECK(oldConfig.showTranslation);
    CHECK(!oldConfig.windowSaved);
    std::string rewritten;
    CHECK(readFileUtf8(oldPath, rewritten));
    const Json rewrittenJson = Json::parse(rewritten);
    CHECK(rewrittenJson.isObject());
    CHECK(rewrittenJson.get("layout_version").asInt() == 2);
    CHECK(rewrittenJson.get("last_book").asInt() == 1);
    DeleteFileW(oldPath.c_str());

    const std::wstring brokenPath = tempPath(L"settings-broken.json");
    CHECK(writeFileAtomicUtf8(brokenPath, "{broken"));
    AppSettings brokenConfig;
    brokenConfig.lastBook = 4;
    CHECK(!brokenConfig.load(brokenPath));
    CHECK(brokenConfig.lastBook == 1);
    CHECK(readFileUtf8(brokenPath, rewritten));
    CHECK(Json::parse(rewritten).get("layout_version").asInt() == 2);
    DeleteFileW(brokenPath.c_str());
}

void testSanitizers() {
    CHECK(sanitizeArabicText(L"\u06D6") == L"\u0635\u0644\u0649");
    CHECK(sanitizeArabicText(L"\u06E9") == L"\u0633\u062C\u062F\u0629");
    CHECK(sanitizeArabicText(L"\uFD3F").empty());
    CHECK(sanitizeArabicText(L"\uFD3E").empty());
    CHECK(sanitizeArabicText(L"\uFDFA")
          == L"\u0635\u0644\u0649 \u0627\u0644\u0644\u0647 "
             L"\u0639\u0644\u064A\u0647 \u0648\u0633\u0644\u0645");
    CHECK(sanitizeArabicText(L"\uFDFB")
          == L"\u062C\u0644 \u062C\u0644\u0627\u0644\u0647");

    CHECK(sanitizeTranslationText(L"\uFD3F").empty());
    CHECK(sanitizeTranslationText(L"\uFD3E").empty());
    CHECK(sanitizeTranslationText(L"\uFDFA")
          == L"мир ему и благословение Аллаха");
    CHECK(sanitizeTranslationText(L"\uFDFB") == L"велик Его величие");
    CHECK(sanitizeTranslationText(L"a\u06D6b\u06E9c")
          == L"abc");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA сказал")
          == L"Пророк, мир ему и благословение Аллаха, сказал");
    CHECK(sanitizeTranslationText(L"(Пророк \uFDFA)")
          == L"(Пророк, мир ему и благословение Аллаха)");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA.")
          == L"Пророк, мир ему и благословение Аллаха.");
    CHECK(sanitizeTranslationText(L"(\uFDFA)")
          == L"(мир ему и благословение Аллаха)");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA — сказал")
          == L"Пророк, мир ему и благословение Аллаха — сказал");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA : сказал")
          == L"Пророк, мир ему и благословение Аллаха: сказал");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA(сидевший) сказал")
          == L"Пророк, мир ему и благословение Аллаха (сидевший) сказал");
    CHECK(sanitizeTranslationText(L"Пророк \uFDFA , а мы")
          == L"Пророк, мир ему и благословение Аллаха, а мы");
    CHECK(sanitizeTranslationText(L"Сказал: \uFDFA")
          == L"Сказал: мир ему и благословение Аллаха");
    CHECK(sanitizeTranslationText(L"Сказал — \uFDFA")
          == L"Сказал — мир ему и благословение Аллаха");
    CHECK(sanitizeTranslationText(L"Сказал. \uFDFA")
          == L"Сказал. мир ему и благословение Аллаха");

    const std::wstring mixed =
        L"a\u200B\u200E\u00A0b\uFDFA\uFD3Fc\uFDFB\uFD3E";
    const std::wstring arabic = sanitizeArabicText(mixed);
    const std::wstring russian = sanitizeTranslationText(mixed);
    CHECK(arabic.find(L'\u200B') == std::wstring::npos);
    CHECK(arabic.find(L'\u200E') == std::wstring::npos);
    CHECK(arabic.find(L'\uFDFA') == std::wstring::npos);
    CHECK(russian.find(L'\uFDFA') == std::wstring::npos);
    CHECK(russian.find(L"мир ему и благословение Аллаха")
          != std::wstring::npos);
    CHECK(russian.find(L"велик Его величие") != std::wstring::npos);
    CHECK(russian.find(L"\u00A0") == std::wstring::npos);

    // Unbalanced, reversed and malformed brackets are repaired so a lone
    // bracket cannot be reordered unpredictably by RichEdit's bidi engine.
    CHECK(sanitizeTranslationText(L"Текст (без конца")
          == L"Текст без конца");
    CHECK(sanitizeTranslationText(L"Текст без начала)")
          == L"Текст без начала");
    CHECK(sanitizeTranslationText(L"Слово )قَانِتِينَ( означает")
          == L"Слово قَانِتِينَ означает");
    CHECK(sanitizeTranslationText(L"Ссылка [Аят [сура: 186]")
          == L"Ссылка Аят [сура: 186]");
    CHECK(sanitizeTranslationText(L"Слово (قانتين) значит")
          == L"Слово \u200E(\u200Eقانتين\u200E)\u200E значит");
    CHECK(sanitizeArabicText(L"نص (قوس)")
          == L"نص \u200F(\u200Fقوس\u200F)\u200F");
    CHECK(sanitizeArabicText(L"نص (مفتوح") == L"نص مفتوح");
}

void testSearchNormalization() {
    CHECK(normalizeSearchUtf8("Ёлка") == "елка");
    CHECK(normalizeSearchUtf8("ПРИВЕТ") == "привет");
    CHECK(normalizeSearchUtf8("ещё") == "еще");
    CHECK(normalizeSearchUtf8("Hello") == "hello");
    CHECK(normalizeSearchWide(L"ПРИВЕТ Ёж") == L"привет еж");

    // Arabic normalization: diacritics, tatweel, alef/yeh/teh-marbuta
    // variants and Arabic-Indic digits.
    CHECK(normalizeSearchUtf8("الْحَمْدُ") == "الحمد");
    CHECK(normalizeSearchUtf8("أَحْمَد") == "احمد");
    CHECK(normalizeSearchUtf8("إِسْلَام") == "اسلام");
    CHECK(normalizeSearchUtf8("مُحَمَّدٌ") == "محمد");
    CHECK(normalizeSearchUtf8("مـــحمد") == "محمد");
    CHECK(normalizeSearchUtf8("رَحْمَة") == "رحمه");
    CHECK(normalizeSearchUtf8("مُوسَى") == "موسي");
    CHECK(normalizeSearchUtf8("٠١٢٣٤٥٦٧٨٩") == "0123456789");

    const std::vector<std::string> words =
        queryWordsUtf8("  Привет   МИР привет ");
    CHECK(words.size() == 2);
    CHECK(words[0] == "привет" && words[1] == "мир");
    const std::vector<std::string> punct = queryWordsUtf8("Аллах, милость!");
    CHECK(punct.size() == 2);
    CHECK(punct[0] == "аллах" && punct[1] == "милость");
    const std::vector<std::wstring> wwords =
        queryWordsWide(L"  Аллах\tМилостивый аллах ");
    CHECK(wwords.size() == 2);
    CHECK(wwords[0] == L"аллах" && wwords[1] == L"милостивый");

    const std::wstring arabicText = L"الْحَمْدُ لله";
    const std::vector<std::wstring> arabicWords = queryWordsWide(L"الحمد");
    const auto ranges = findQueryRangesWide(
        arabicText, 0, static_cast<int>(arabicText.size()), arabicWords);
    CHECK(ranges.size() == 1);
    if (!ranges.empty()) {
        CHECK(ranges[0].first == 0);
        CHECK(ranges[0].second >= 5);
    }
}

void testLocalization() {
    setUiLanguage("ru");
    CHECK(!uiEnglish());
    CHECK(uiLanguageCode() == "ru");
    CHECK(tr(L"Да", L"Yes") == L"Да");

    setUiLanguage("en");
    CHECK(uiEnglish());
    CHECK(uiLanguageCode() == "en");
    CHECK(tr(L"Да", L"Yes") == L"Yes");

    setUiLanguage("fr");
    CHECK(!uiEnglish());
    CHECK(uiLanguageCode() == "ru");

    setUiLanguage("ru");
    CHECK(tr(L"Да", L"Yes") == L"Да");
}

void testContentTranslations() {
    const std::string multi =
        "{\"number\":1,\"id\":\"x\",\"title\":\"Книга\","
        "\"titles\":{\"en\":\"Book\"},"
        "\"description\":\"Описание\","
        "\"englishDescription\":\"Description\","
        "\"sections\":[{\"number\":1,\"title\":\"Раздел\","
        "\"translations\":{\"en\":{\"title\":\"Section\"}},"
        "\"depth\":0,\"hadiths\":["
        "{\"n\":1,\"title\":\"Заголовок\","
        "\"englishTitle\":\"Title\","
        "\"russian\":[\"Русский текст\"],"
        "\"english\":[\"English text\"],"
        "\"arabic\":[\"نص\"]},"
        "{\"n\":2,\"title\":\"Второй\","
        "\"translations\":{\"english\":{\"title\":\"Second\","
        "\"paragraphs\":[\"Second text\"]}},"
        "\"russian\":[\"Второй текст\"]},"
        "{\"n\":3,\"title\":\"Третий\","
        "\"russian\":[\"Третий текст\"]}]}]}";
    Book parsed;
    std::string error;
    CHECK(HadithData::parseBookJson(multi, parsed, &error));
    CHECK(parsed.titleFor("ru") == "Книга");
    CHECK(parsed.titleFor("en") == "Book");
    CHECK(parsed.titleFor("fr") == "Книга");
    CHECK(parsed.descriptionFor("en") == "Description");
    CHECK(parsed.sections.size() == 1);
    if (!parsed.sections.empty()) {
        const Section &section = parsed.sections[0];
        CHECK(section.titleFor("en") == "Section");
        CHECK(section.titleFor("ru") == "Раздел");
        CHECK(section.hadiths.size() == 3);
        if (section.hadiths.size() == 3) {
            const Hadith &first = section.hadiths[0];
            CHECK(first.titleFor("en") == "Title");
            CHECK(first.titleFor("ru") == "Заголовок");
            CHECK(first.paragraphsFor("en").size() == 1);
            if (!first.paragraphsFor("en").empty()) {
                CHECK(first.paragraphsFor("en")[0] == "English text");
            }
            const Hadith &second = section.hadiths[1];
            CHECK(second.titleFor("en") == "Second");
            CHECK(second.paragraphsFor("en").size() == 1);
            if (!second.paragraphsFor("en").empty()) {
                CHECK(second.paragraphsFor("en")[0] == "Second text");
            }
            const Hadith &third = section.hadiths[2];
            CHECK(third.titleFor("en") == "Третий");
            CHECK(third.paragraphsFor("en").size() == 1);
            if (!third.paragraphsFor("en").empty()) {
                CHECK(third.paragraphsFor("en")[0] == "Третий текст");
            }
        }
        RenderOptions options;
        options.showArabic = false;
        options.showTranslation = true;
        options.translationLanguage = "en";
        const RenderDocument doc = buildRenderDocument(section, options);
        CHECK(doc.text.find(L"Hadith 1") == std::wstring::npos);
        CHECK(doc.text.find(L"Хадис 1 — Title") != std::wstring::npos);
        CHECK(doc.text.find(L"English text") != std::wstring::npos);
        CHECK(doc.text.find(L"Second text") != std::wstring::npos);
        CHECK(doc.text.find(L"Русский текст") == std::wstring::npos);
        CHECK(doc.text.find(L"Третий текст") != std::wstring::npos);

        setUiLanguage("en");
        const RenderDocument enDoc = buildRenderDocument(section, options);
        CHECK(enDoc.text.find(L"Hadith 1 — Title") != std::wstring::npos);
        setUiLanguage("ru");
    }
    CHECK(sanitizeTranslationText(L"\uFDFA", "en")
          == L"peace and blessings of Allah be upon him");
    CHECK(sanitizeTranslationText(L"\uFDFA", "ru")
          == L"мир ему и благословение Аллаха");
}

void testData(const HadithData &data) {
    CHECK(static_cast<int>(data.books().size()) == HadithData::bookCount());
    CHECK(HadithData::bookCount() == 9);
    CHECK(HadithData::searchPackCount() == 2);
    CHECK(!data.sections().empty());
    CHECK(data.bookInfo(1) != nullptr && data.bookInfo(9) != nullptr);
    CHECK(data.bookInfo(0) == nullptr && data.bookInfo(10) == nullptr);

    int totalHadiths = 0;
    int totalSections = 0;
    int problems = 0;
    bool sawEmptySection = false;
    for (int number = 1; number <= HadithData::bookCount(); ++number) {
        const BookInfo *info = data.bookInfo(number);
        CHECK(info != nullptr);
        if (!info) continue;
        CHECK(info->number == number);
        CHECK(!info->title.empty());
        Book book;
        std::string error;
        if (!data.loadBook(number, book, &error)) {
            std::printf("FAIL loadBook(%d): %s\n", number, error.c_str());
            ++g_failed;
            continue;
        }
        CHECK(book.number == number);
        CHECK(static_cast<int>(book.sections.size()) == info->sectionCount);
        totalSections += static_cast<int>(book.sections.size());
        int bookHadiths = 0;
        int lastHadith = 0;
        for (size_t s = 0; s < book.sections.size(); ++s) {
            const Section &section = book.sections[s];
            CHECK(section.number == static_cast<int>(s) + 1);
            CHECK(!section.title.empty());
            const SectionInfo *sectionInfo =
                data.sectionInfo(number, section.number);
            CHECK(sectionInfo != nullptr);
            if (sectionInfo) {
                CHECK(sectionInfo->hadithCount
                      == static_cast<int>(section.hadiths.size()));
                if (section.hadiths.empty()) {
                    CHECK(sectionInfo->firstHadith == 0);
                    CHECK(sectionInfo->lastHadith == 0);
                } else {
                    CHECK(sectionInfo->firstHadith
                          == section.hadiths.front().n);
                    CHECK(sectionInfo->lastHadith
                          == section.hadiths.back().n);
                }
            }
            if (section.hadiths.empty()) sawEmptySection = true;
            for (const Hadith &hadith : section.hadiths) {
                if (hadith.n != lastHadith + 1) ++problems;
                lastHadith = hadith.n;
                if (hadith.russian.empty() && hadith.arabic.empty()) {
                    ++problems;
                }
                for (const std::string &p : hadith.russian) {
                    if (p.empty() || p.find("</") != std::string::npos
                        || p.find("<p") != std::string::npos
                        || p.find("&nbsp;") != std::string::npos) {
                        ++problems;
                    }
                }
                for (const std::string &p : hadith.arabic) {
                    if (p.empty() || p.find("</") != std::string::npos
                        || p.find("<p") != std::string::npos
                        || p.find("&nbsp;") != std::string::npos) {
                        ++problems;
                    }
                }
                ++bookHadiths;
            }
        }
        CHECK(bookHadiths == info->hadithCount);
        totalHadiths += bookHadiths;
    }
    CHECK(problems == 0);
    CHECK(sawEmptySection);
    CHECK(totalHadiths == 15753);
    CHECK(totalSections > 0);
    std::printf("Data: %d books, %d sections, %d hadiths, problems=%d\n",
                HadithData::bookCount(), totalSections, totalHadiths, problems);

    const BookInfo *firstInfo = data.bookInfo(1);
    const BookInfo *secondInfo = data.bookInfo(2);
    CHECK(firstInfo && firstInfo->title.find("Бухари") != std::string::npos);
    CHECK(secondInfo && secondInfo->title.find("Муслим") != std::string::npos);

    Book bukhari;
    CHECK(data.loadBook(1, bukhari));
    CHECK(bukhari.sections.size() == 211);

    // Lazy per-section loading returns exactly the same data as the whole
    // book, and the metadata ranges resolve hadith numbers to sections.
    std::string error;
    Section lazySection;
    CHECK(data.loadSection(1, 2, lazySection, &error));
    CHECK(lazySection.number == 2);
    if (bukhari.sections.size() > 1) {
        CHECK(lazySection.title == bukhari.sections[1].title);
        CHECK(lazySection.arabicTitle == bukhari.sections[1].arabicTitle);
        CHECK(lazySection.hadiths.size()
              == bukhari.sections[1].hadiths.size());
        if (!lazySection.hadiths.empty()
            && !bukhari.sections[1].hadiths.empty()) {
            CHECK(lazySection.hadiths.front().n
                  == bukhari.sections[1].hadiths.front().n);
            CHECK(lazySection.hadiths.front().russian
                  == bukhari.sections[1].hadiths.front().russian);
        }
    }
    CHECK(data.sectionForHadith(1, 1) == 1);
    CHECK(data.sectionForHadith(1, 4) == 2);
    CHECK(data.sectionForHadith(1, 3866) == 211);
    CHECK(data.sectionForHadith(0, 1) == 0);
    CHECK(data.sectionForHadith(10, 1) == 0);
    Section missingSection;
    CHECK(!data.loadSection(1, 0, missingSection, &error));
    CHECK(!data.loadSection(1, 9999, missingSection, &error));
    CHECK(!data.loadSection(0, 1, missingSection, &error));
    CHECK(!data.loadSection(10, 1, missingSection, &error));
    CHECK(!error.empty());

    CHECK(data.sectionChunkCount(1, 3) == 5);
    CHECK(data.sectionChunkCount(1, 0) == 0);
    CHECK(data.sectionChunkCount(1, 9999) == 0);
    Section chunk0, chunk1, chunk2, chunk3, chunk4;
    CHECK(data.loadSectionChunk(1, 3, 0, chunk0, &error));
    CHECK(data.loadSectionChunk(1, 3, 1, chunk1, &error));
    CHECK(data.loadSectionChunk(1, 3, 2, chunk2, &error));
    CHECK(data.loadSectionChunk(1, 3, 3, chunk3, &error));
    CHECK(data.loadSectionChunk(1, 3, 4, chunk4, &error));
    CHECK(chunk0.number == 3 && chunk0.hadiths.size() == 10);
    CHECK(chunk1.number == 3 && chunk1.hadiths.size() == 10);
    CHECK(chunk2.number == 3 && chunk2.hadiths.size() == 10);
    CHECK(chunk3.number == 3 && chunk3.hadiths.size() == 10);
    CHECK(chunk4.number == 3 && chunk4.hadiths.size() == 3);
    if (bukhari.sections.size() > 2) {
        const std::vector<Hadith> &full = bukhari.sections[2].hadiths;
        if (full.size() >= 43 && chunk0.hadiths.size() == 10) {
            CHECK(chunk0.hadiths.front().n == full.front().n);
            CHECK(chunk0.hadiths.back().n == full[9].n);
            CHECK(chunk1.hadiths.front().n == full[10].n);
            CHECK(chunk1.hadiths.back().n == full[19].n);
            CHECK(chunk2.hadiths.front().n == full[20].n);
            CHECK(chunk2.hadiths.back().n == full[29].n);
            CHECK(chunk3.hadiths.front().n == full[30].n);
            CHECK(chunk3.hadiths.back().n == full[39].n);
            CHECK(chunk4.hadiths.front().n == full[40].n);
            CHECK(chunk4.hadiths.back().n == full.back().n);
        }
    }
    Section badChunk;
    CHECK(!data.loadSectionChunk(1, 3, -1, badChunk, &error));
    CHECK(!data.loadSectionChunk(1, 3, 5, badChunk, &error));
    CHECK(!data.loadSectionChunk(1, 9999, 0, badChunk, &error));
    CHECK(!data.loadSectionChunk(0, 1, 0, badChunk, &error));
    bool sawFirst = false;
    for (const Section &section : bukhari.sections) {
        if (section.hadiths.empty()) continue;
        const Hadith &h = section.hadiths.front();
        if (h.n == 1) {
            sawFirst = true;
            CHECK(!h.russian.empty());
            CHECK(!h.arabic.empty());
        }
    }
    CHECK(sawFirst);

    int arbaunNumber = 0;
    for (int number = 1; number <= HadithData::bookCount(); ++number) {
        const BookInfo *info = data.bookInfo(number);
        if (info && info->title.find("Арба") != std::string::npos) {
            arbaunNumber = number;
            break;
        }
    }
    CHECK(arbaunNumber > 0);
    Book arbaun;
    CHECK(data.loadBook(arbaunNumber, arbaun));
    CHECK(arbaun.sections.size() == 1);
    if (!arbaun.sections.empty()) {
        CHECK(arbaun.sections[0].hadiths.size() == 42);
    }

    Book bad;
    CHECK(!data.loadBook(0, bad, &error));
    CHECK(!data.loadBook(10, bad, &error));
    CHECK(!error.empty());

    // Parse a minimal book from JSON and verify empty sections survive.
    const std::string mini =
        "{\"number\":1,\"id\":\"x\",\"title\":\"T\",\"sections\":["
        "{\"number\":1,\"title\":\"A\",\"depth\":0,\"hadiths\":[]},"
        "{\"number\":2,\"title\":\"B\",\"depth\":1,\"hadiths\":["
        "{\"n\":1,\"title\":\"h\",\"russian\":[\"r\"],\"arabic\":[\"a\"]}]}]}";
    Book parsed;
    CHECK(HadithData::parseBookJson(mini, parsed, &error));
    CHECK(parsed.sections.size() == 2);
    CHECK(parsed.sections[0].hadiths.empty());
    CHECK(parsed.sections[1].depth == 1);
    CHECK(parsed.sections[1].hadiths.size() == 1);
}

void testRender() {
    Section section;
    section.number = 1;
    section.title = "Раздел";
    Hadith h;
    h.n = 1;
    h.title = "Заголовок";
    h.arabicTitle = "عنوان";
    h.russian = {"Первый абзац.", "Второй абзац."};
    h.arabic = {"الحمد لله"};
    section.hadiths.push_back(h);
    h.n = 2;
    h.title = "Второй";
    h.arabicTitle.clear();
    h.russian = {"Текст \uFDFA."};
    h.arabic.clear();
    section.hadiths.push_back(h);

    RenderOptions options;
    options.showArabic = true;
    options.showTranslation = true;
    options.translationSize = 11;
    options.arabicSize = 26;
    options.wrapWidth = 0;
    const RenderDocument doc = buildRenderDocument(section, options);
    CHECK(!doc.text.empty());
    CHECK(doc.hadiths.size() == 2);
    CHECK(doc.text.find(L"Хадис 1 — Заголовок") != std::wstring::npos);
    CHECK(doc.text.find(L"عنوان") != std::wstring::npos);
    CHECK(doc.text.find(L"الحمد لله") != std::wstring::npos);
    CHECK(doc.text.find(L"Первый абзац.") != std::wstring::npos);
    CHECK(doc.text.find(L"мир ему и благословение Аллаха")
          != std::wstring::npos);
    CHECK(doc.text.find(L"\n") == std::wstring::npos);
    CHECK(doc.text.find(L"\r\r") == std::wstring::npos);

    bool sawTitle = false, sawTitleArabic = false, sawArabic = false,
         sawTranslation = false;
    for (const FormatRun &run : doc.runs) {
        CHECK(run.end > run.start);
        if (run.kind == RunKind::Title) sawTitle = true;
        if (run.kind == RunKind::TitleArabic) sawTitleArabic = true;
        if (run.kind == RunKind::Arabic) sawArabic = true;
        if (run.kind == RunKind::Translation) sawTranslation = true;
    }
    CHECK(sawTitle && sawTitleArabic && sawArabic && sawTranslation);
    CHECK(!doc.paragraphs.empty());
    CHECK(doc.paragraphs.front().start == 0);
    CHECK(doc.paragraphs.back().end == static_cast<int>(doc.text.size()));
    bool sawLastInHadith = false;
    for (size_t i = 0; i < doc.paragraphs.size(); ++i) {
        const ParagraphRange &p = doc.paragraphs[i];
        CHECK(p.end > p.start);
        CHECK(doc.text[static_cast<size_t>(p.end - 1)] == L'\r');
        if (i > 0) CHECK(p.start == doc.paragraphs[i - 1].end);
        if (p.lastInHadith) sawLastInHadith = true;
    }
    CHECK(sawLastInHadith);

    const HadithRange *first = doc.rangeForHadith(1);
    CHECK(first != nullptr);
    if (first) {
        CHECK(first->start == 0);
        CHECK(first->end > first->start);
        CHECK(doc.hadithAtPosition(first->start) == 1);
        CHECK(doc.hadithAtPosition(first->end - 1) == 1);
        if (doc.hadiths.size() > 1) {
            CHECK(first->end == doc.hadiths[1].start);
            CHECK(doc.hadithAtPosition(first->end) == 2);
        }
    }
    CHECK(doc.rangeForHadith(99) == nullptr);
    CHECK(doc.hadithAtPosition(1000000) == 2);

    RenderOptions arabicOnly = options;
    arabicOnly.showTranslation = false;
    const RenderDocument arabicDoc = buildRenderDocument(section, arabicOnly);
    CHECK(arabicDoc.text.find(L"Первый абзац.") == std::wstring::npos);
    CHECK(arabicDoc.text.find(L"الحمد لله") != std::wstring::npos);
    for (const FormatRun &run : arabicDoc.runs) {
        CHECK(run.kind == RunKind::Title || run.kind == RunKind::TitleArabic
              || run.kind == RunKind::Arabic);
    }

    RenderOptions translationOnly = options;
    translationOnly.showArabic = false;
    const RenderDocument transDoc =
        buildRenderDocument(section, translationOnly);
    CHECK(transDoc.text.find(L"الحمد لله") == std::wstring::npos);
    CHECK(transDoc.text.find(L"Первый абзац.") != std::wstring::npos);
    for (const FormatRun &run : transDoc.runs) {
        CHECK(run.kind == RunKind::Title
              || run.kind == RunKind::Translation);
    }

    Section empty;
    empty.number = 1;
    empty.title = "Пустой";
    const RenderDocument emptyDoc = buildRenderDocument(empty, options);
    CHECK(emptyDoc.hadiths.empty());
    CHECK(emptyDoc.text.find(L"нет хадисов") != std::wstring::npos);

    // Incremental chunk documents concatenate to the same document as one
    // built from the whole section.
    Section partA = section;
    partA.hadiths.assign(section.hadiths.begin(), section.hadiths.begin() + 1);
    Section partB = section;
    partB.hadiths.assign(section.hadiths.begin() + 1, section.hadiths.end());
    RenderDocument combined = buildRenderDocument(partA, options);
    const RenderDocument secondPart = buildRenderDocument(partB, options);
    appendRenderDocument(combined, secondPart);
    CHECK(combined.text == doc.text);
    CHECK(combined.hadiths.size() == doc.hadiths.size());
    CHECK(combined.paragraphs.size() == doc.paragraphs.size());
    for (size_t i = 0;
         i < combined.hadiths.size() && i < doc.hadiths.size(); ++i) {
        CHECK(combined.hadiths[i].number == doc.hadiths[i].number);
        CHECK(combined.hadiths[i].start == doc.hadiths[i].start);
        CHECK(combined.hadiths[i].end == doc.hadiths[i].end);
    }
    CHECK(combined.rangeForHadith(1) != nullptr);
    CHECK(combined.rangeForHadith(2) != nullptr);
    CHECK(combined.rangeForHadith(3) == nullptr);
}

void testSearch(const HadithData &data) {
    SearchEngine engine(&data);
    CHECK(!engine.isLoaded(0));
    CHECK(engine.packText(0).empty());
    CHECK(!engine.isLoaded(-1) && !engine.isLoaded(4));

    std::vector<SearchResult> russian;
    std::string error;
    CHECK(engine.search("Аллах", 0, russian, &error));
    CHECK(!russian.empty());
    CHECK(engine.isLoaded(0));
    CHECK(!engine.isLoaded(1));
    CHECK(!engine.packText(0).empty());
    bool sawSnippet = false;
    for (const SearchResult &r : russian) {
        CHECK(r.languageIndex == 0);
        CHECK(r.languageKey == "ru");
        CHECK(r.book >= 1 && r.book <= HadithData::bookCount());
        CHECK(r.hadith >= 1);
        if (r.snippet.find("\xC2\xAB") != std::string::npos
            && r.snippet.find("\xC2\xBB") != std::string::npos) {
            sawSnippet = true;
        }
    }
    CHECK(sawSnippet);
    CHECK(russian.size() > 1000);

    std::vector<SearchResult> lower;
    CHECK(engine.search("аллах", 0, lower, &error));
    CHECK(lower.size() == russian.size());

    std::vector<SearchResult> conjunction;
    CHECK(engine.search("аллах милость", 0, conjunction, &error));
    CHECK(!conjunction.empty());
    CHECK(conjunction.size() < russian.size());

    std::vector<SearchResult> none;
    CHECK(engine.search("нетакогословакотороготочнонет", 0, none, &error));
    CHECK(none.empty());

    std::vector<SearchResult> empty;
    CHECK(engine.search("   ", 0, empty, &error));
    CHECK(empty.empty());
    CHECK(!engine.search("Аллах", 4, empty, &error));
    CHECK(!error.empty());

    // Arabic query without diacritics must match vocalized source text.
    std::vector<SearchResult> arabic;
    CHECK(engine.search("الحمد", 1, arabic, &error));
    CHECK(!arabic.empty());
    CHECK(engine.isLoaded(1));
    bool sawArabicSnippet = false;
    for (const SearchResult &r : arabic) {
        CHECK(r.languageIndex == 1);
        CHECK(r.languageKey == "ar");
        if (r.snippet.find("\xC2\xAB") != std::string::npos
            && r.snippet.find("\xC2\xBB") != std::string::npos) {
            sawArabicSnippet = true;
        }
    }
    CHECK(sawArabicSnippet);

    std::vector<SearchResult> vocalized;
    CHECK(engine.search("الْحَمْدُ", 1, vocalized, &error));
    CHECK(vocalized.size() == arabic.size());

    std::vector<SearchResult> both;
    CHECK(engine.search("Аллах", -1, both, &error));
    CHECK(both.size() >= russian.size());
    bool seenPack[2] = {false, false};
    for (const SearchResult &r : both) {
        if (r.languageIndex >= 0 && r.languageIndex < 2) {
            seenPack[r.languageIndex] = true;
        }
    }
    CHECK(seenPack[0] || seenPack[1]);
    // Both search packs must fit the memory budget after the sparse
    // checkpoint optimization (~150 MiB max on x86).
    CHECK(engine.cacheMemoryBytes() < 150u * 1024u * 1024u);
    if (engine.cacheMemoryBytes() >= 150u * 1024u * 1024u) {
        std::printf("cache memory bytes: %zu\n", engine.cacheMemoryBytes());
    }

    bool ordered = true;
    for (size_t i = 1; i < both.size(); ++i) {
        const SearchResult &a = both[i - 1];
        const SearchResult &b = both[i];
        if (a.book > b.book
            || (a.book == b.book && a.hadith > b.hadith)
            || (a.book == b.book && a.hadith == b.hadith
                && a.languageIndex > b.languageIndex)) {
            ordered = false;
            break;
        }
    }
    CHECK(ordered);

    engine.clearCache();
    CHECK(!engine.isLoaded(0) && !engine.isLoaded(1));
    CHECK(engine.packText(0).empty());
    CHECK(engine.packText(1).empty());
}

}  // namespace

void testStrictJson() {
    std::string error;
    CHECK(Json::parse("01", &error).isNull());
    CHECK(Json::parse("1.", &error).isNull());
    CHECK(Json::parse("0x10", &error).isNull());
    CHECK(Json::parse("1e999", &error).isNull());
    CHECK(Json::parse("\"\\uD800\"", &error).isNull());
    CHECK(Json::parse("\"\\uDC00\"", &error).isNull());
    Json big = Json::parse("1e20", &error);
    CHECK(big.asInt(7) == 7);
    CHECK(big.asInt64(9) == 9);
    const std::wstring path = [] {
        wchar_t dir[MAX_PATH];
        DWORD n = GetTempPathW(MAX_PATH, dir);
        return std::wstring(dir, n) + L"isnad-strict.tmp";
    }();
    std::wstring writeError;
    CHECK(writeFileAtomicUtf8(path, "data", &writeError));
    std::string round;
    CHECK(readFileUtf8(path, round));
    CHECK(round == "data");
    DeleteFileW(path.c_str());
}

int main() {
    testStrictJson();
    testUtilAndJson();
    testSettings();
    testLocalization();
    testContentTranslations();
    testSanitizers();
    testSearchNormalization();

    HadithData data;
    const bool loaded = data.loadFromResources(GetModuleHandleW(nullptr));
    CHECK(loaded);
    if (loaded) {
        testData(data);
        testRender();
        testSearch(data);
    }

    std::printf("Tests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
