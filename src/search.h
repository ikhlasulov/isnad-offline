#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "hadith.h"

struct SearchResult {
    int book = 0;
    int section = 0;
    int hadith = 0;
    int languageIndex = 0;
    std::string languageKey;
    std::string snippet;
};

// Lowercase Russian/Latin text and equate ё with е. The transformation keeps
// the UTF-8 byte length unchanged so offsets remain valid in the original text.
std::string normalizeSearchUtf8(const std::string &text);
std::vector<std::string> queryWordsUtf8(const std::string &query);
std::wstring normalizeSearchWide(const std::wstring &text);
std::vector<std::wstring> queryWordsWide(const std::wstring &query);

class SearchEngine {
public:
    explicit SearchEngine(const HadithData *data);

    void setData(const HadithData *data);
    void clearCache();
    bool isLoaded(int index) const;
    bool loadPack(int index, std::string *error = nullptr,
                  const std::atomic<bool> *cancel = nullptr);

    // languageIndex: 0 = Russian, 1 = Arabic, -1 = both.
    bool search(const std::string &query, int languageIndex,
                std::vector<SearchResult> &out, std::string *error = nullptr,
                const std::atomic<bool> *cancel = nullptr,
                const std::function<void(int, int)> &progress = {});

    const std::string &packText(int index) const;
    size_t cacheMemoryBytes() const;

private:
    struct Record {
        int book = 0;
        int section = 0;
        int hadith = 0;
        size_t offset = 0;
        size_t length = 0;
    };
    struct Group {
        int book = 0;
        int section = 0;
        int hadith = 0;
        size_t offset = 0;
        size_t length = 0;
        size_t normOffset = 0;
        size_t normEnd = 0;
        size_t firstRecord = 0;
        size_t recordCount = 0;
    };
    struct Pack {
        bool loaded = false;
        std::string key;
        std::string text;
        std::string normalized;
        // Sparse norm-byte -> source-byte checkpoints (one per ~64 bytes).
        std::vector<std::pair<uint32_t, uint32_t>> checkpoints;
        std::vector<Record> records;
        std::vector<Group> groups;
    };

    const HadithData *m_data = nullptr;
    Pack m_packs[2];
};
