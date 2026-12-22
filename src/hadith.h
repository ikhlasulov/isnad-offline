#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

// Content translation convention:
//   Russian remains the base fallback in the existing `title`,
//   `description`, `russian` and `arabicTitle` fields. Additional interface
//   translations may be supplied in language-keyed maps:
//     "titles": {"en": "..."}, "descriptions": {"en": "..."}
//   or inside "translations": {"en": {"title": "...", "paragraphs": [...]}}
//   as well as the shorthand "english": ["paragraph", ...] / "englishTitle".
//   Language keys such as "en"/"english", "ru"/"russian" are normalized to
//   short codes ("en", "ru"). Missing translations fall back to Russian.
struct BookInfo {
    int number = 0;
    std::string id;
    std::string title;
    std::string arabicTitle;
    std::string description;
    std::map<std::string, std::string> localizedTitles;
    std::map<std::string, std::string> localizedDescriptions;
    int sectionCount = 0;
    int hadithCount = 0;

    const std::string &titleFor(const std::string &language) const;
    const std::string &descriptionFor(const std::string &language) const;
};

struct SectionInfo {
    int book = 0;
    int number = 0;
    std::string title;
    std::string arabicTitle;
    std::map<std::string, std::string> localizedTitles;
    int depth = 0;
    int hadithCount = 0;
    int firstHadith = 0;
    int lastHadith = 0;
    int firstChunk = 0;
    int chunkCount = 0;

    const std::string &titleFor(const std::string &language) const;
};

struct Hadith {
    int n = 0;
    std::string title;
    std::string arabicTitle;
    std::string description;
    std::vector<std::string> arabic;
    std::vector<std::string> russian;
    std::map<std::string, std::string> localizedTitles;
    std::map<std::string, std::string> localizedDescriptions;
    std::map<std::string, std::vector<std::string>> translations;

    const std::string &titleFor(const std::string &language) const;
    const std::string &descriptionFor(const std::string &language) const;
    const std::vector<std::string> &paragraphsFor(
        const std::string &language) const;
};

struct Section {
    int number = 0;
    std::string title;
    std::string arabicTitle;
    std::map<std::string, std::string> localizedTitles;
    int depth = 0;
    std::vector<Hadith> hadiths;

    const std::string &titleFor(const std::string &language) const;
};

struct Book {
    int number = 0;
    std::string id;
    std::string title;
    std::string arabicTitle;
    std::string description;
    std::map<std::string, std::string> localizedTitles;
    std::map<std::string, std::string> localizedDescriptions;
    std::vector<Section> sections;

    const std::string &titleFor(const std::string &language) const;
    const std::string &descriptionFor(const std::string &language) const;
};

const std::string &localizedString(
    const std::string &base,
    const std::map<std::string, std::string> &translations,
    const std::string &language);
const std::vector<std::string> &localizedParagraphs(
    const std::vector<std::string> &base,
    const std::map<std::string, std::vector<std::string>> &translations,
    const std::string &language);

// Resource helpers (also used by SearchEngine).
bool loadResourceBytes(HMODULE module, int resourceId, std::vector<unsigned char> &out);
bool inflateZlib(const unsigned char *data, size_t size, std::string &out,
                 std::string *error = nullptr);
bool loadZlibResource(HMODULE module, int resourceId, std::string &out,
                      std::string *error = nullptr);

class HadithData {
public:
    bool loadFromResources(HMODULE module = nullptr);
    bool loadFromFiles(const std::wstring &dataDir);
    bool loadMetaFromJson(const std::string &json, std::string *error = nullptr);

    bool loadBook(int number, Book &out, std::string *error = nullptr) const;
    // Load only one section of a collection on demand.
    bool loadSection(int book, int number, Section &out,
                     std::string *error = nullptr) const;
    // Lazy chunk API: one section is split into HADITHS_PER_CHUNK chunks.
    int sectionChunkCount(int book, int number) const;
    bool loadSectionChunk(int book, int number, int chunkIndex, Section &out,
                          std::string *error = nullptr) const;
    int sectionForHadith(int book, int hadith) const;
    bool loadSearchPackJson(int index, std::string &out,
                            std::string *error = nullptr) const;

    const std::vector<BookInfo> &books() const { return m_books; }
    const std::vector<SectionInfo> &sections() const { return m_sections; }
    const BookInfo *bookInfo(int number) const;
    const SectionInfo *sectionInfo(int book, int number) const;

    static bool parseBookJson(const std::string &json, Book &out,
                              std::string *error = nullptr);
    static bool parseSectionJson(const std::string &json, Section &out,
                                 std::string *error = nullptr);
    static int bookCount() { return 9; }
    static int searchPackCount() { return 2; }

private:
    bool m_filesMode = false;
    std::wstring m_dataDir;
    HMODULE m_module = nullptr;
    std::vector<BookInfo> m_books;
    std::vector<SectionInfo> m_sections;
};
