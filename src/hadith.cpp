#include "hadith.h"

#include "data_ids.h"
#include "json.h"
#include "util.h"

#include "miniz.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <iterator>

namespace {

std::string normalizeLanguageKey(const std::string &key) {
    std::string lower;
    lower.reserve(key.size());
    for (unsigned char c : key) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '-'
            || c == '_') {
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            lower.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            lower.push_back(static_cast<char>(c));
        }
    }
    if (lower == "russian" || lower == "ru" || lower == "rus") return "ru";
    if (lower == "english" || lower == "en" || lower == "eng") return "en";
    if (lower == "arabic" || lower == "ar" || lower == "ara") return "ar";
    return lower;
}

void storeLocalizedString(std::map<std::string, std::string> &out,
                          const std::string &rawKey,
                          const std::string &value) {
    if (value.empty()) return;
    const std::string code = normalizeLanguageKey(rawKey);
    if (code.empty() || code == "ru" || code == "ar") return;
    auto it = out.find(code);
    if (it == out.end() || it->second.empty()) out[code] = value;
}

void parseMetadataTranslations(
    const Json &item, std::map<std::string, std::string> *titles,
    std::map<std::string, std::string> *descriptions) {
    auto addStringField = [&](const char *field, const char *language,
                              std::map<std::string, std::string> *target) {
        if (!target) return;
        const Json &value = item.get(field);
        if (value.isString()) {
            storeLocalizedString(*target, language, value.asString());
        }
    };
    if (titles) {
        addStringField("englishTitle", "en", titles);
        for (const char *field :
             {"titles", "localizedTitles", "titleTranslations"}) {
            const Json &map = item.get(field);
            if (!map.isObject()) continue;
            for (const auto &entry : map.object()) {
                if (entry.second.isString()) {
                    storeLocalizedString(*titles, entry.first,
                                         entry.second.asString());
                }
            }
        }
    }
    if (descriptions) {
        addStringField("englishDescription", "en", descriptions);
        for (const char *field :
             {"descriptions", "localizedDescriptions",
              "descriptionTranslations"}) {
            const Json &map = item.get(field);
            if (!map.isObject()) continue;
            for (const auto &entry : map.object()) {
                if (entry.second.isString()) {
                    storeLocalizedString(*descriptions, entry.first,
                                         entry.second.asString());
                }
            }
        }
    }
    for (const char *field : {"translations", "localizations"}) {
        const Json &all = item.get(field);
        if (!all.isObject()) continue;
        for (const auto &entry : all.object()) {
            const std::string code = normalizeLanguageKey(entry.first);
            if (code.empty() || code == "ru" || code == "ar") continue;
            const Json &value = entry.second;
            if (!value.isObject()) continue;
            if (titles && value.get("title").isString()) {
                storeLocalizedString(*titles, code,
                                     value.get("title").asString());
            }
            if (descriptions && value.get("description").isString()) {
                storeLocalizedString(*descriptions, code,
                                     value.get("description").asString());
            }
        }
    }
}

std::vector<std::string> parseParagraphs(const Json &value);

bool isParagraphStructuralKey(const std::string &key) {
    return key == "n" || key == "title" || key == "arabicTitle"
        || key == "description" || key == "arabic" || key == "russian"
        || key == "translations" || key == "localizations"
        || key == "titles" || key == "localizedTitles"
        || key == "titleTranslations" || key == "descriptions"
        || key == "localizedDescriptions" || key == "descriptionTranslations"
        || key == "englishTitle" || key == "englishDescription";
}

std::vector<std::string> parseParagraphValue(const Json &value) {
    if (value.isArray()) return parseParagraphs(value);
    if (value.isString()) {
        const std::string text = value.asString();
        if (!text.empty()) return {text};
    }
    return {};
}

void parseHadithTranslations(const Json &item, Hadith &hadith) {
    hadith.russian = parseParagraphs(item.get("russian"));
    hadith.translations.clear();
    auto storeParagraphs = [&](const std::string &rawKey,
                               std::vector<std::string> paragraphs) {
        if (paragraphs.empty()) return;
        const std::string code = normalizeLanguageKey(rawKey);
        if (code.empty() || code == "ar") return;
        if (code == "ru") {
            if (hadith.russian.empty()) {
                hadith.russian = std::move(paragraphs);
            }
            return;
        }
        auto it = hadith.translations.find(code);
        if (it == hadith.translations.end() || it->second.empty()) {
            hadith.translations[code] = std::move(paragraphs);
        }
    };
    for (const auto &entry : item.object()) {
        if (isParagraphStructuralKey(entry.first)) continue;
        if (!entry.second.isArray() && !entry.second.isString()) continue;
        storeParagraphs(entry.first, parseParagraphValue(entry.second));
    }
    for (const char *field : {"translations", "localizations"}) {
        const Json &all = item.get(field);
        if (!all.isObject()) continue;
        for (const auto &entry : all.object()) {
            const std::string code = normalizeLanguageKey(entry.first);
            if (code.empty() || code == "ar") continue;
            const Json &value = entry.second;
            if (value.isArray() || value.isString()) {
                storeParagraphs(code, parseParagraphValue(value));
            } else if (value.isObject()) {
                for (const char *paragraphField :
                     {"paragraphs", "text", "body", "russian"}) {
                    const Json &paragraphs = value.get(paragraphField);
                    if (!paragraphs.isArray() && !paragraphs.isString()) {
                        continue;
                    }
                    std::vector<std::string> parsed =
                        parseParagraphValue(paragraphs);
                    if (!parsed.empty()) {
                        storeParagraphs(code, std::move(parsed));
                        break;
                    }
                }
            }
        }
    }
}

bool parseBookInfo(const Json &item, BookInfo &out) {
    if (!item.isObject()) return false;
    out.number = item.get("number").asInt();
    out.id = item.get("id").asString();
    out.title = item.get("title").asString();
    out.arabicTitle = item.get("arabicTitle").asString();
    out.description = item.get("description").asString();
    parseMetadataTranslations(item, &out.localizedTitles,
                              &out.localizedDescriptions);
    out.sectionCount = item.get("sectionCount").asInt();
    out.hadithCount = item.get("hadithCount").asInt();
    return out.number >= 1 && out.number <= HadithData::bookCount()
        && !out.title.empty() && out.hadithCount > 0;
}

bool parseSectionInfo(const Json &item, SectionInfo &out) {
    if (!item.isObject()) return false;
    out.book = item.get("book").asInt();
    out.number = item.get("number").asInt();
    out.title = item.get("title").asString();
    out.arabicTitle = item.get("arabicTitle").asString();
    parseMetadataTranslations(item, &out.localizedTitles, nullptr);
    out.depth = item.get("depth").asInt();
    out.hadithCount = item.get("hadithCount").asInt();
    out.firstHadith = item.get("firstHadith").asInt();
    out.lastHadith = item.get("lastHadith").asInt();
    return out.book >= 1 && out.book <= HadithData::bookCount()
        && out.number >= 1 && !out.title.empty();
}

std::vector<std::string> parseParagraphs(const Json &value) {
    std::vector<std::string> out;
    if (!value.isArray()) return out;
    out.reserve(value.array().size());
    for (const Json &item : value.array()) {
        const std::string text = item.asString();
        if (!text.empty()) out.push_back(text);
    }
    return out;
}

bool parseSection(const Json &sectionJson, Section &section) {
    if (!sectionJson.isObject()) return false;
    section = Section{};
    section.number = sectionJson.get("number").asInt();
    section.title = sectionJson.get("title").asString();
    section.arabicTitle = sectionJson.get("arabicTitle").asString();
    parseMetadataTranslations(sectionJson, &section.localizedTitles, nullptr);
    section.depth = sectionJson.get("depth").asInt();
    if (section.number < 1) return false;
    const Json &hadiths = sectionJson.get("hadiths");
    if (hadiths.isArray()) {
        section.hadiths.reserve(hadiths.array().size());
        for (const Json &hadithJson : hadiths.array()) {
            if (!hadithJson.isObject()) continue;
            Hadith hadith;
            hadith.n = hadithJson.get("n").asInt();
            hadith.title = hadithJson.get("title").asString();
            hadith.arabicTitle = hadithJson.get("arabicTitle").asString();
            hadith.description = hadithJson.get("description").asString();
            parseMetadataTranslations(hadithJson, &hadith.localizedTitles,
                                      &hadith.localizedDescriptions);
            hadith.arabic = parseParagraphs(hadithJson.get("arabic"));
            parseHadithTranslations(hadithJson, hadith);
            if (hadith.n < 1) continue;
            section.hadiths.push_back(std::move(hadith));
        }
    }
    return true;
}

}  // namespace

const std::string &localizedString(
    const std::string &base,
    const std::map<std::string, std::string> &translations,
    const std::string &language) {
    const std::string code = normalizeLanguageKey(language);
    if (!code.empty() && code != "ru" && code != "ar") {
        auto it = translations.find(code);
        if (it != translations.end() && !it->second.empty()) {
            return it->second;
        }
    }
    return base;
}

const std::vector<std::string> &localizedParagraphs(
    const std::vector<std::string> &base,
    const std::map<std::string, std::vector<std::string>> &translations,
    const std::string &language) {
    const std::string code = normalizeLanguageKey(language);
    if (!code.empty() && code != "ru" && code != "ar") {
        auto it = translations.find(code);
        if (it != translations.end() && !it->second.empty()) {
            return it->second;
        }
    }
    return base;
}

const std::string &BookInfo::titleFor(const std::string &language) const {
    return localizedString(title, localizedTitles, language);
}

const std::string &BookInfo::descriptionFor(
    const std::string &language) const {
    return localizedString(description, localizedDescriptions, language);
}

const std::string &SectionInfo::titleFor(const std::string &language) const {
    return localizedString(title, localizedTitles, language);
}

const std::string &Hadith::titleFor(const std::string &language) const {
    return localizedString(title, localizedTitles, language);
}

const std::string &Hadith::descriptionFor(
    const std::string &language) const {
    return localizedString(description, localizedDescriptions, language);
}

const std::vector<std::string> &Hadith::paragraphsFor(
    const std::string &language) const {
    return localizedParagraphs(russian, translations, language);
}

const std::string &Section::titleFor(const std::string &language) const {
    return localizedString(title, localizedTitles, language);
}

const std::string &Book::titleFor(const std::string &language) const {
    return localizedString(title, localizedTitles, language);
}

const std::string &Book::descriptionFor(
    const std::string &language) const {
    return localizedString(description, localizedDescriptions, language);
}

bool loadResourceBytes(HMODULE module, int resourceId, std::vector<unsigned char> &out) {
    if (!module) module = GetModuleHandleW(nullptr);
    HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (!res) return false;
    DWORD size = SizeofResource(module, res);
    if (size == 0) return false;
    HGLOBAL handle = LoadResource(module, res);
    if (!handle) return false;
    const void *data = LockResource(handle);
    if (!data) return false;
    out.assign(static_cast<const unsigned char *>(data),
               static_cast<const unsigned char *>(data) + size);
    return true;
}

bool inflateZlib(const unsigned char *data, size_t size, std::string &out,
                 std::string *error) {
    out.clear();
    if (!data || size == 0) {
        if (error) *error = "empty zlib stream";
        return false;
    }
    mz_stream stream{};
    if (mz_inflateInit(&stream) != MZ_OK) {
        if (error) *error = "mz_inflateInit failed";
        return false;
    }
    stream.next_in = const_cast<unsigned char *>(data);
    stream.avail_in = static_cast<mz_uint>(size);
    unsigned char buffer[32768];
    int status = MZ_OK;
    size_t total = 0;
    do {
        stream.next_out = buffer;
        stream.avail_out = static_cast<mz_uint>(sizeof(buffer));
        status = mz_inflate(&stream, MZ_NO_FLUSH);
        if (status != MZ_OK && status != MZ_STREAM_END) {
            mz_inflateEnd(&stream);
            if (error) *error = "zlib inflate failed";
            return false;
        }
        size_t produced = sizeof(buffer) - stream.avail_out;
        if (total + produced > 160u * 1024u * 1024u) {
            mz_inflateEnd(&stream);
            if (error) *error = "zlib output too large";
            return false;
        }
        out.append(reinterpret_cast<const char *>(buffer), produced);
        total += produced;
    } while (status != MZ_STREAM_END);
    mz_inflateEnd(&stream);
    return true;
}

bool loadZlibResource(HMODULE module, int resourceId, std::string &out,
                      std::string *error) {
    std::vector<unsigned char> packed;
    if (!loadResourceBytes(module, resourceId, packed)) {
        if (error) {
            char buffer[96];
            std::snprintf(buffer, sizeof(buffer),
                          "resource %d not found (module=%p)", resourceId,
                          static_cast<void *>(module ? module : GetModuleHandleW(nullptr)));
            *error = buffer;
        }
        return false;
    }
    return inflateZlib(packed.data(), packed.size(), out, error);
}

bool HadithData::loadMetaFromJson(const std::string &json, std::string *error) {
    m_books.clear();
    m_sections.clear();
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "meta JSON is not an object" : parseError;
        return false;
    }
    for (const Json &item : root.get("books").array()) {
        BookInfo info;
        if (parseBookInfo(item, info)) m_books.push_back(info);
    }
    for (const Json &item : root.get("sections").array()) {
        SectionInfo info;
        if (parseSectionInfo(item, info)) m_sections.push_back(info);
    }
    if (m_books.size() != static_cast<size_t>(bookCount())) {
        if (error) *error = "meta must contain 9 books";
        return false;
    }
    if (m_sections.empty()) {
        if (error) *error = "meta must contain sections";
        return false;
    }
    int totalChunks = 0;
    for (SectionInfo &info : m_sections) {
        int count = info.hadithCount > 0
            ? (info.hadithCount + IDR_DATA_HADITHS_PER_CHUNK - 1)
                / IDR_DATA_HADITHS_PER_CHUNK
            : 1;
        if (count < 1) count = 1;
        info.firstChunk = totalChunks;
        info.chunkCount = count;
        totalChunks += count;
    }
    return true;
}

bool HadithData::loadFromResources(HMODULE module) {
    m_filesMode = false;
    m_module = module ? module : GetModuleHandleW(nullptr);
    std::string json;
    std::string error;
    if (!loadZlibResource(m_module, IDR_DATA_ISNAD_META, json, &error)) {
        return false;
    }
    return loadMetaFromJson(json, &error);
}

bool HadithData::loadFromFiles(const std::wstring &dataDir) {
    m_filesMode = true;
    m_dataDir = dataDir;
    std::string json;
    if (!readFileUtf8(m_dataDir + L"\\books.json", json)) return false;
    return loadMetaFromJson(json, nullptr);
}

const BookInfo *HadithData::bookInfo(int number) const {
    for (const BookInfo &info : m_books) {
        if (info.number == number) return &info;
    }
    return nullptr;
}

const SectionInfo *HadithData::sectionInfo(int book, int number) const {
    for (const SectionInfo &info : m_sections) {
        if (info.book == book && info.number == number) return &info;
    }
    return nullptr;
}

bool HadithData::parseBookJson(const std::string &json, Book &out,
                               std::string *error) {
    out = Book{};
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "book JSON is not an object" : parseError;
        return false;
    }
    out.number = root.get("number").asInt();
    out.id = root.get("id").asString();
    out.title = root.get("title").asString();
    out.arabicTitle = root.get("arabicTitle").asString();
    out.description = root.get("description").asString();
    parseMetadataTranslations(root, &out.localizedTitles,
                              &out.localizedDescriptions);
    const Json &sections = root.get("sections");
    if (!sections.isArray()) {
        if (error) *error = "book sections missing";
        return false;
    }
    out.sections.reserve(sections.array().size());
    for (const Json &sectionJson : sections.array()) {
        Section section;
        if (!parseSection(sectionJson, section)) continue;
        out.sections.push_back(std::move(section));
    }
    if (out.number < 1 || out.number > bookCount() || out.sections.empty()) {
        if (error) *error = "book data is incomplete";
        return false;
    }
    return true;
}

bool HadithData::parseSectionJson(const std::string &json, Section &out,
                                  std::string *error) {
    out = Section{};
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "section JSON is not an object" : parseError;
        return false;
    }
    if (!parseSection(root, out)) {
        if (error) *error = "section data is incomplete";
        return false;
    }
    return true;
}

int HadithData::sectionChunkCount(int book, int number) const {
    const SectionInfo *info = sectionInfo(book, number);
    return info ? info->chunkCount : 0;
}

bool HadithData::loadSectionChunk(int book, int number, int chunkIndex,
                                  Section &out, std::string *error) const {
    if (book < 1 || book > bookCount()) {
        if (error) *error = "book number out of range";
        return false;
    }
    const SectionInfo *info = sectionInfo(book, number);
    if (!info) {
        if (error) *error = "section not found";
        return false;
    }
    if (chunkIndex < 0 || chunkIndex >= info->chunkCount) {
        if (error) *error = "section chunk index out of range";
        return false;
    }
    if (m_filesMode) {
        Section full;
        if (!loadSection(book, number, full, error)) return false;
        const size_t start =
            static_cast<size_t>(chunkIndex) * IDR_DATA_HADITHS_PER_CHUNK;
        const size_t end = std::min(
            full.hadiths.size(),
            start + static_cast<size_t>(IDR_DATA_HADITHS_PER_CHUNK));
        Section slice = full;
        slice.hadiths.clear();
        if (start < end) {
            slice.hadiths.reserve(end - start);
            for (size_t i = start; i < end; ++i) {
                slice.hadiths.push_back(
                    std::move(full.hadiths[i]));
            }
        }
        out = std::move(slice);
        return true;
    }
    const int resourceId = IDR_DATA_CHUNK_BASE + info->firstChunk + chunkIndex;
    std::string json;
    if (!loadZlibResource(m_module, resourceId, json, error)) return false;
    if (!parseSectionJson(json, out, error)) return false;
    if (out.number != number) {
        if (error) *error = "section number mismatch";
        return false;
    }
    return true;
}

bool HadithData::loadSection(int book, int number, Section &out,
                             std::string *error) const {
    if (book < 1 || book > bookCount()) {
        if (error) *error = "book number out of range";
        return false;
    }
    if (number < 1) {
        if (error) *error = "section number out of range";
        return false;
    }
    if (m_filesMode) {
        Book full;
        if (!loadBook(book, full, error)) return false;
        for (Section &section : full.sections) {
            if (section.number == number) {
                out = std::move(section);
                return true;
            }
        }
        if (error) *error = "section not found";
        return false;
    }
    const SectionInfo *info = sectionInfo(book, number);
    if (!info) {
        if (error) *error = "section not found";
        return false;
    }
    out = Section{};
    out.number = number;
    for (int chunkIndex = 0; chunkIndex < info->chunkCount; ++chunkIndex) {
        Section part;
        if (!loadSectionChunk(book, number, chunkIndex, part, error)) {
            return false;
        }
        if (chunkIndex == 0) {
            out.title = part.title;
            out.arabicTitle = part.arabicTitle;
            out.localizedTitles = part.localizedTitles;
            out.depth = part.depth;
        }
        out.hadiths.insert(out.hadiths.end(),
                           std::make_move_iterator(part.hadiths.begin()),
                           std::make_move_iterator(part.hadiths.end()));
    }
    return true;
}

bool HadithData::loadBook(int number, Book &out, std::string *error) const {
    if (number < 1 || number > bookCount()) {
        if (error) *error = "book number out of range";
        return false;
    }
    if (m_filesMode) {
        std::string json;
        wchar_t name[48];
        std::swprintf(name, sizeof(name) / sizeof(name[0]), L"\\books\\%03d.json", number);
        if (!readFileUtf8(m_dataDir + name, json)) {
            if (error) *error = "book file not found";
            return false;
        }
        return parseBookJson(json, out, error);
    }
    const BookInfo *info = bookInfo(number);
    if (!info) {
        if (error) *error = "book metadata not found";
        return false;
    }
    out = Book{};
    out.number = info->number;
    out.id = info->id;
    out.title = info->title;
    out.arabicTitle = info->arabicTitle;
    out.description = info->description;
    out.localizedTitles = info->localizedTitles;
    out.localizedDescriptions = info->localizedDescriptions;
    out.sections.reserve(static_cast<size_t>(std::max(0, info->sectionCount)));
    for (const SectionInfo &sectionInfo : m_sections) {
        if (sectionInfo.book != number) continue;
        Section section;
        if (!loadSection(number, sectionInfo.number, section, error)) {
            return false;
        }
        out.sections.push_back(std::move(section));
    }
    if (out.sections.empty()) {
        if (error) *error = "book data is incomplete";
        return false;
    }
    return true;
}

int HadithData::sectionForHadith(int book, int hadith) const {
    if (book < 1 || book > bookCount() || hadith < 1) return 0;
    bool hasRanges = false;
    for (const SectionInfo &info : m_sections) {
        if (info.book != book) continue;
        if (info.firstHadith > 0) hasRanges = true;
        if (info.hadithCount <= 0 || info.firstHadith <= 0
            || info.lastHadith < info.firstHadith) {
            continue;
        }
        if (hadith >= info.firstHadith && hadith <= info.lastHadith) {
            return info.number;
        }
    }
    if (hasRanges) return 0;
    Book full;
    if (!loadBook(book, full)) return 0;
    for (size_t i = 0; i < full.sections.size(); ++i) {
        const Section &section = full.sections[i];
        if (section.hadiths.empty()) continue;
        if (hadith >= section.hadiths.front().n
            && hadith <= section.hadiths.back().n) {
            return static_cast<int>(i) + 1;
        }
    }
    return 0;
}

bool HadithData::loadSearchPackJson(int index, std::string &out,
                                    std::string *error) const {
    if (index < 0 || index >= searchPackCount()) {
        if (error) *error = "search pack index out of range";
        return false;
    }
    if (m_filesMode) {
        if (error) *error = "search packs are only available from resources";
        return false;
    }
    return loadZlibResource(m_module, IDR_DATA_SEARCH_BASE + index, out, error);
}
