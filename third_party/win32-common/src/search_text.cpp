#include "search_text.h"

#include <algorithm>

std::string buildSearchSnippet(std::string_view segment, size_t matchStart,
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


