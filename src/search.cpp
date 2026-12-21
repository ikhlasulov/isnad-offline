#include "search.h"

#include "json.h"
#include "render.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

namespace {

const char *const kLanguageKeys[] = {"ru", "ar"};

bool decodeUtf8(const std::string &text, size_t pos, uint32_t &cp, size_t &len) {
    if (pos >= text.size()) return false;
    const unsigned char c = static_cast<unsigned char>(text[pos]);
    if (c < 0x80) {
        cp = c;
        len = 1;
        return true;
    }
    if ((c & 0xE0) == 0xC0 && pos + 1 < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[pos + 1]);
        if ((c1 & 0xC0) == 0x80) {
            cp = ((c & 0x1Fu) << 6) | (c1 & 0x3Fu);
            len = 2;
            return true;
        }
    } else if ((c & 0xF0) == 0xE0 && pos + 2 < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(text[pos + 2]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80) {
            cp = ((c & 0x0Fu) << 12) | ((c1 & 0x3Fu) << 6) | (c2 & 0x3Fu);
            len = 3;
            return true;
        }
    } else if ((c & 0xF8) == 0xF0 && pos + 3 < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[pos + 1]);
        const unsigned char c2 = static_cast<unsigned char>(text[pos + 2]);
        const unsigned char c3 = static_cast<unsigned char>(text[pos + 3]);
        if ((c1 & 0xC0) == 0x80 && (c2 & 0xC0) == 0x80
            && (c3 & 0xC0) == 0x80) {
            cp = ((c & 0x07u) << 18) | ((c1 & 0x3Fu) << 12)
                | ((c2 & 0x3Fu) << 6) | (c3 & 0x3Fu);
            len = 4;
            return true;
        }
    }
    cp = c;
    len = 1;
    return false;
}

void appendUtf8(std::string &out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool isArabicIgnorable(uint32_t cp) {
    if (cp == 0x0640) return true;  // tatweel
    if (cp >= 0x0610 && cp <= 0x061A) return true;
    if (cp >= 0x064B && cp <= 0x065F) return true;
    if (cp == 0x0670) return true;
    if (cp >= 0x06D6 && cp <= 0x06ED) return true;
    if (cp >= 0x08D3 && cp <= 0x08FF) return true;
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x200E
        || cp == 0x200F || cp == 0xFEFF || cp == 0x00AD) {
        return true;
    }
    return false;
}

uint32_t normalizeArabicCodepoint(uint32_t cp) {
    switch (cp) {
    case 0x0622:  // alef with madda
    case 0x0623:  // alef with hamza above
    case 0x0625:  // alef with hamza below
    case 0x0671:  // alef wasla
        return 0x0627;  // alef
    case 0x0649:  // alef maksura
    case 0x0626:  // yeh with hamza above
        return 0x064A;  // yeh
    case 0x0629:  // teh marbuta
        return 0x0647;  // heh
    case 0x0624:  // waw with hamza above
        return 0x0648;  // waw
    default:
        if (cp >= 0x0660 && cp <= 0x0669) return 0x0030 + (cp - 0x0660);
        if (cp >= 0x06F0 && cp <= 0x06F9) return 0x0030 + (cp - 0x06F0);
        return cp;
    }
}

bool normalizeCodepoint(uint32_t cp, uint32_t &mapped) {
    if (cp < 0x80) {
        if (cp >= 'A' && cp <= 'Z') {
            mapped = cp + ('a' - 'A');
            return true;
        }
        mapped = cp;
        return true;
    }
    if (cp >= 0x0410 && cp <= 0x042F) {
        mapped = cp + 0x20;
        return true;
    }
    if (cp == 0x0401 || cp == 0x0451) {
        mapped = 0x0435;
        return true;
    }
    if (cp >= 0x00C0 && cp <= 0x00DE && cp != 0x00D7) {
        mapped = cp + 0x20;
        return true;
    }
    if (isArabicIgnorable(cp)) return false;
    mapped = normalizeArabicCodepoint(cp);
    return true;
}

struct NormalizedUtf8 {
    std::string text;
    // For each byte boundary of text (size text.size()+1): offset in source.
    std::vector<size_t> boundaries;
};

NormalizedUtf8 normalizeSearchUtf8Mapped(const std::string &text) {
    NormalizedUtf8 result;
    result.text.reserve(text.size());
    result.boundaries.reserve(text.size() + 1);
    size_t i = 0;
    while (i < text.size()) {
        const size_t start = i;
        uint32_t cp = 0;
        size_t len = 0;
        const bool valid = decodeUtf8(text, i, cp, len);
        if (!valid) {
            ++i;
        } else {
            i += len;
        }
        uint32_t mapped = cp;
        if (!normalizeCodepoint(cp, mapped)) continue;
        const size_t outStart = result.text.size();
        if (valid && mapped == cp) {
            result.text.append(text, start, len);
        } else if (mapped == cp) {
            result.text.push_back(static_cast<char>(cp));
        } else {
            appendUtf8(result.text, mapped);
        }
        result.boundaries.resize(result.text.size(), start);
        (void)outStart;
    }
    result.boundaries.push_back(text.size());
    return result;
}

bool normalizeWideChar(wchar_t ch, wchar_t &mapped) {
    uint32_t cp = static_cast<uint32_t>(static_cast<uint16_t>(ch));
    uint32_t out = 0;
    if (!normalizeCodepoint(cp, out)) return false;
    mapped = static_cast<wchar_t>(out);
    return true;
}

std::string buildSnippet(std::string_view segment, size_t matchStart,
                         size_t matchEnd) {
    if (matchStart > matchEnd) std::swap(matchStart, matchEnd);
    if (matchEnd > segment.size()) matchEnd = segment.size();

    // Walk back at most 40 characters (UTF-8 code points), landing on a
    // character boundary.
    size_t prefixStart = matchStart;
    int backChars = 0;
    while (prefixStart > 0 && backChars < 40) {
        size_t prev = prefixStart - 1;
        while (prev > 0
               && (static_cast<unsigned char>(segment[prev]) & 0xC0) == 0x80) {
            --prev;
        }
        prefixStart = prev;
        ++backChars;
    }
    size_t suffixEnd = matchEnd;
    int forwardChars = 0;
    while (suffixEnd < segment.size() && forwardChars < 40) {
        size_t next = suffixEnd + 1;
        while (next < segment.size()
               && (static_cast<unsigned char>(segment[next]) & 0xC0) == 0x80) {
            ++next;
        }
        suffixEnd = next;
        ++forwardChars;
    }

    auto collapse = [](std::string_view part) {
        std::string out;
        out.reserve(part.size());
        bool pendingSpace = false;
        for (size_t i = 0; i < part.size(); ++i) {
            unsigned char c = static_cast<unsigned char>(part[i]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                if (!out.empty()) pendingSpace = true;
                continue;
            }
            if (c == 0xC2 && i + 1 < part.size()
                && static_cast<unsigned char>(part[i + 1]) == 0xA0) {
                if (!out.empty()) pendingSpace = true;
                ++i;
                continue;
            }
            if (pendingSpace) {
                out.push_back(' ');
                pendingSpace = false;
            }
            out.push_back(static_cast<char>(c));
        }
        return out;
    };

    std::string prefix = collapse(segment.substr(prefixStart,
                                                 matchStart - prefixStart));
    std::string match = collapse(segment.substr(matchStart,
                                                matchEnd - matchStart));
    std::string suffix = collapse(segment.substr(matchEnd,
                                                 suffixEnd - matchEnd));

    // Trim a single leading space left by collapse() at fragment boundaries.
    auto trimLeft = [](std::string &s) {
        size_t pos = s.find_first_not_of(' ');
        if (pos == std::string::npos) s.clear();
        else if (pos > 0) s.erase(0, pos);
    };
    auto trimRight = [](std::string &s) {
        size_t pos = s.find_last_not_of(' ');
        if (pos == std::string::npos) s.clear();
        else s.erase(pos + 1);
    };
    trimRight(prefix);
    trimLeft(suffix);

    auto isSpaceAt = [&segment](size_t pos) -> bool {
        if (pos >= segment.size()) return false;
        const unsigned char c = static_cast<unsigned char>(segment[pos]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') return true;
        return c == 0xC2 && pos + 1 < segment.size()
            && static_cast<unsigned char>(segment[pos + 1]) == 0xA0;
    };
    bool spaceBefore = false;
    if (matchStart >= 2
        && static_cast<unsigned char>(segment[matchStart - 2]) == 0xC2
        && static_cast<unsigned char>(segment[matchStart - 1]) == 0xA0) {
        spaceBefore = true;
    } else if (matchStart > 0) {
        spaceBefore = isSpaceAt(matchStart - 1);
    }
    const bool spaceAfter = isSpaceAt(matchEnd);

    std::string out;
    if (prefixStart > 0) out += "\xE2\x80\xA6";  // …
    out += prefix;
    if (!prefix.empty() && spaceBefore) out.push_back(' ');
    out += "\xC2\xAB";  // «
    out += match;
    out += "\xC2\xBB";  // »
    if (!suffix.empty()) {
        if (spaceAfter) out.push_back(' ');
        out += suffix;
    }
    if (suffixEnd < segment.size()) out += "\xE2\x80\xA6";
    return out;
}

}  // namespace

std::string normalizeSearchUtf8(const std::string &text) {
    return normalizeSearchUtf8Mapped(text).text;
}

std::wstring normalizeSearchWide(const std::wstring &text) {
    std::wstring out;
    out.reserve(text.size());
    for (wchar_t ch : text) {
        wchar_t mapped = 0;
        if (!normalizeWideChar(ch, mapped)) continue;
        out.push_back(mapped);
    }
    return out;
}

std::vector<std::string> queryWordsUtf8(const std::string &query) {
    std::vector<std::string> words;
    std::string current;
    auto flush = [&]() {
        if (current.empty()) return;
        std::string word = normalizeSearchUtf8(current);
        if (!word.empty()
            && std::find(words.begin(), words.end(), word) == words.end()) {
            words.push_back(std::move(word));
        }
        current.clear();
    };
    size_t i = 0;
    while (i < query.size()) {
        unsigned char c = static_cast<unsigned char>(query[i]);
        if (c <= ' ') {
            flush();
            ++i;
            continue;
        }
        if (c == 0xC2 && i + 1 < query.size()
            && static_cast<unsigned char>(query[i + 1]) == 0xA0) {
            flush();
            i += 2;
            continue;
        }
        current.push_back(query[i]);
        ++i;
    }
    flush();
    return words;
}

std::vector<std::wstring> queryWordsWide(const std::wstring &query) {
    std::vector<std::wstring> words;
    std::wstring current;
    auto flush = [&]() {
        if (current.empty()) return;
        std::wstring word = normalizeSearchWide(current);
        if (!word.empty()
            && std::find(words.begin(), words.end(), word) == words.end()) {
            words.push_back(std::move(word));
        }
        current.clear();
    };
    for (wchar_t ch : query) {
        if (ch <= L' ' || ch == 0x00A0) {
            flush();
        } else {
            current.push_back(ch);
        }
    }
    flush();
    return words;
}

std::vector<std::pair<int, int>> findQueryRangesWide(
    const std::wstring &text, int start, int end,
    const std::vector<std::wstring> &words) {
    std::vector<std::pair<int, int>> ranges;
    if (words.empty() || end <= start) return ranges;
    start = std::max(0, start);
    end = std::min(end, static_cast<int>(text.size()));
    if (end <= start) return ranges;

    std::wstring normalized;
    normalized.reserve(static_cast<size_t>(end - start));
    std::vector<int> origin;
    origin.reserve(static_cast<size_t>(end - start));
    for (int i = start; i < end; ++i) {
        wchar_t mapped = 0;
        if (!normalizeWideChar(text[static_cast<size_t>(i)], mapped)) continue;
        normalized.push_back(mapped);
        origin.push_back(i);
    }

    auto isIgnorableAt = [&text, end](int pos) {
        if (pos < 0 || pos >= end) return false;
        wchar_t mapped = 0;
        // A character is ignorable when it maps to nothing.
        return !normalizeWideChar(text[static_cast<size_t>(pos)], mapped);
    };

    for (const std::wstring &word : words) {
        if (word.empty()) continue;
        size_t pos = 0;
        while (pos < normalized.size()) {
            const size_t found = normalized.find(word, pos);
            if (found == std::wstring::npos) break;
            const size_t last = found + word.size() - 1;
            if (last >= origin.size()) break;
            int origStart = origin[found];
            int origEnd = origin[last] + 1;
            while (origEnd < end && isIgnorableAt(origEnd)) ++origEnd;
            if (origEnd > origStart) ranges.emplace_back(origStart, origEnd);
            pos = found + std::max<size_t>(1, word.size());
        }
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<std::pair<int, int>> merged;
    for (const auto &range : ranges) {
        if (!merged.empty() && range.first <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, range.second);
        } else {
            merged.push_back(range);
        }
    }
    return merged;
}

SearchEngine::SearchEngine(const HadithData *data) : m_data(data) {}

void SearchEngine::setData(const HadithData *data) {
    if (m_data == data) return;
    m_data = data;
    clearCache();
}

void SearchEngine::clearCache() {
    for (Pack &pack : m_packs) pack = Pack{};
}

bool SearchEngine::isLoaded(int index) const {
    return index >= 0 && index < 2 && m_packs[index].loaded;
}

const std::string &SearchEngine::packText(int index) const {
    static const std::string empty;
    if (index < 0 || index >= 2) return empty;
    return m_packs[index].text;
}

bool SearchEngine::loadPack(int index, std::string *error) {
    if (index < 0 || index >= 2) {
        if (error) *error = "search pack index out of range";
        return false;
    }
    Pack &pack = m_packs[index];
    if (pack.loaded) return true;
    if (!m_data) {
        if (error) *error = "no hadith data";
        return false;
    }
    std::string json;
    if (!m_data->loadSearchPackJson(index, json, error)) return false;
    std::string parseError;
    Json root = Json::parse(json, &parseError);
    if (!root.isObject()) {
        if (error) *error = parseError.empty() ? "search pack is not an object" : parseError;
        return false;
    }
    Pack fresh;
    fresh.key = root.get("key").asString();
    if (fresh.key.empty()) fresh.key = kLanguageKeys[index];
    fresh.text = root.get("text").asString();
    const Json &records = root.get("records");
    if (!records.isArray()) {
        if (error) *error = "search pack records missing";
        return false;
    }
    fresh.records.reserve(records.array().size());
    for (const Json &item : records.array()) {
        if (!item.isObject()) continue;
        Record rec;
        rec.book = item.get("book").asInt();
        rec.section = item.get("section").asInt();
        rec.hadith = item.get("hadith").asInt();
        rec.offset = static_cast<size_t>(std::max(0, item.get("offset").asInt()));
        rec.length = static_cast<size_t>(std::max(0, item.get("length").asInt()));
        if (rec.book < 1 || rec.book > HadithData::bookCount()
            || rec.hadith < 1) {
            continue;
        }
        if (rec.offset > fresh.text.size()
            || rec.length > fresh.text.size() - rec.offset) {
            continue;
        }
        fresh.records.push_back(rec);
    }
    NormalizedUtf8 normalized = normalizeSearchUtf8Mapped(fresh.text);
    fresh.normalized = std::move(normalized.text);
    fresh.boundaries = std::move(normalized.boundaries);

    for (size_t i = 0; i < fresh.records.size();) {
        const Record &first = fresh.records[i];
        size_t j = i + 1;
        while (j < fresh.records.size()
               && fresh.records[j].book == first.book
               && fresh.records[j].hadith == first.hadith
               && fresh.records[j].offset
                   == fresh.records[j - 1].offset
                       + fresh.records[j - 1].length) {
            ++j;
        }
        Group group;
        group.book = first.book;
        group.section = first.section;
        group.hadith = first.hadith;
        group.offset = first.offset;
        group.length = (fresh.records[j - 1].offset
                        + fresh.records[j - 1].length) - first.offset;
        group.firstRecord = i;
        group.recordCount = j - i;
        const size_t groupEnd = group.offset + group.length;
        group.normOffset = static_cast<size_t>(
            std::lower_bound(fresh.boundaries.begin(),
                             fresh.boundaries.end(), group.offset)
            - fresh.boundaries.begin());
        group.normEnd = static_cast<size_t>(
            std::lower_bound(fresh.boundaries.begin(),
                             fresh.boundaries.end(), groupEnd)
            - fresh.boundaries.begin());
        if (group.normEnd > fresh.normalized.size()) {
            group.normEnd = fresh.normalized.size();
        }
        if (group.normOffset > group.normEnd) group.normOffset = group.normEnd;
        fresh.groups.push_back(group);
        i = j;
    }
    fresh.loaded = true;
    pack = std::move(fresh);
    return true;
}

bool SearchEngine::search(const std::string &query, int languageIndex,
                          std::vector<SearchResult> &out, std::string *error) {
    out.clear();
    if (languageIndex < -1 || languageIndex > 1) {
        if (error) *error = "language index out of range";
        return false;
    }
    const std::vector<std::string> words = queryWordsUtf8(query);
    if (words.empty()) return true;

    int firstPack = languageIndex < 0 ? 0 : languageIndex;
    int lastPack = languageIndex < 0 ? 1 : languageIndex;
    for (int index = firstPack; index <= lastPack; ++index) {
        if (!loadPack(index, error)) return false;
        const Pack &pack = m_packs[index];
        const std::string &norm = pack.normalized;
        for (const Group &group : pack.groups) {
            if (group.normEnd <= group.normOffset) continue;
            bool allFound = true;
            size_t earliestPos = std::string::npos;
            size_t earliestLen = 0;
            const std::string_view groupView(norm.data() + group.normOffset,
                                             group.normEnd - group.normOffset);
            for (const std::string &word : words) {
                const size_t pos = groupView.find(word);
                if (pos == std::string_view::npos) {
                    allFound = false;
                    break;
                }
                const size_t absolute = group.normOffset + pos;
                if (absolute < earliestPos) {
                    earliestPos = absolute;
                    earliestLen = word.size();
                }
            }
            if (!allFound || earliestPos == std::string::npos) continue;
            if (earliestPos >= pack.boundaries.size()) continue;
            const size_t normEndPos = earliestPos + earliestLen;
            const size_t matchEnd = normEndPos < pack.boundaries.size()
                ? pack.boundaries[normEndPos]
                : pack.text.size();
            const size_t matchStart = pack.boundaries[earliestPos];

            size_t recordIndex = group.firstRecord;
            for (size_t r = group.firstRecord;
                 r < group.firstRecord + group.recordCount; ++r) {
                const Record &rec = pack.records[r];
                if (matchStart >= rec.offset
                    && matchStart < rec.offset + rec.length) {
                    recordIndex = r;
                    break;
                }
            }
            const Record &rec = pack.records[recordIndex];
            size_t relStart = matchStart >= rec.offset
                ? matchStart - rec.offset : 0;
            if (relStart > rec.length) relStart = rec.length;
            size_t relEnd = matchEnd >= rec.offset
                ? matchEnd - rec.offset : relStart;
            relEnd = std::clamp(relEnd, relStart, rec.length);
            const std::string_view segment(pack.text.data() + rec.offset,
                                           rec.length);

            SearchResult result;
            result.book = group.book;
            result.section = group.section;
            result.hadith = group.hadith;
            result.languageIndex = index;
            result.languageKey = pack.key;
            result.snippet = buildSnippet(segment, relStart, relEnd);
            out.push_back(std::move(result));
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const SearchResult &a, const SearchResult &b) {
                         if (a.book != b.book) return a.book < b.book;
                         if (a.hadith != b.hadith) return a.hadith < b.hadith;
                         return a.languageIndex < b.languageIndex;
                     });
    return true;
}
