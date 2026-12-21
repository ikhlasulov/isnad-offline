#include "util.h"

#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>

std::wstring utf8ToWide(const std::string &text) {
    return wide(text);
}

std::wstring lowerWide(const std::wstring &text) {
    std::wstring out = text;
    for (wchar_t &ch : out) {
        if (ch >= L'A' && ch <= L'Z') {
            ch = static_cast<wchar_t>(ch - L'A' + L'a');
        } else if (ch >= L'А' && ch <= L'Я') {
            ch = static_cast<wchar_t>(ch - L'А' + L'а');
        } else if (ch == L'Ё') {
            ch = L'е';
        } else if (ch == L'ё') {
            ch = L'е';
        } else if (ch >= 0x00c0 && ch <= 0x00de && ch != 0x00d7) {
            ch = static_cast<wchar_t>(ch + 0x20);
        }
    }
    return out;
}

std::string lowerUtf8(const std::string &text) {
    return utf8(lowerWide(wide(text)));
}

std::wstring trimWide(const std::wstring &text) {
    size_t begin = text.find_first_not_of(L" \t\r\n");
    if (begin == std::wstring::npos) return {};
    size_t end = text.find_last_not_of(L" \t\r\n");
    return text.substr(begin, end - begin + 1);
}

std::wstring exePath() {
    wchar_t buffer[MAX_PATH * 4];
    DWORD size = GetModuleFileNameW(nullptr, buffer,
                                    static_cast<DWORD>(std::size(buffer)));
    if (size == 0 || size >= std::size(buffer)) return {};
    return std::wstring(buffer, size);
}

std::wstring exeDirectory() {
    std::wstring path = exePath();
    size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L".";
    return path.substr(0, slash);
}

std::wstring getEnvW(const wchar_t *name) {
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring out(needed, L'\0');
    DWORD written = GetEnvironmentVariableW(name, out.data(), needed);
    if (written == 0) return {};
    out.resize(written);
    return out;
}

std::wstring dataDirectory() {
    std::wstring overridePath = getEnvW(L"ISNAD_OFFLINE_DATA_DIR");
    if (!overridePath.empty()) {
        wchar_t full[MAX_PATH * 4];
        DWORD n = GetFullPathNameW(overridePath.c_str(),
                                   static_cast<DWORD>(std::size(full)), full,
                                   nullptr);
        if (n > 0 && n < std::size(full)) {
            overridePath.assign(full, n);
        }
        ensureDirectory(overridePath);
        return overridePath;
    }
    std::wstring appData = getEnvW(L"APPDATA");
    if (appData.empty()) {
        wchar_t buffer[MAX_PATH * 4];
        if (SUCCEEDED(SHGetFolderPathW(nullptr, 0x001a /*CSIDL_APPDATA*/,
                                       nullptr, 0, buffer))) {
            appData = buffer;
        }
    }
    if (appData.empty()) {
        appData = exeDirectory();
    }
    std::wstring path = appData + L"\\Isnad";
    ensureDirectory(path);
    return path;
}

std::string normalizeSpaces(const std::string &value) {
    std::string out;
    out.reserve(value.size());
    bool space = false;
    for (unsigned char c : value) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!space && !out.empty()) out.push_back(' ');
            space = true;
        } else {
            out.push_back(static_cast<char>(c));
            space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

uint32_t readLe32(const unsigned char *p) {
    return static_cast<uint32_t>(p[0])
        | (static_cast<uint32_t>(p[1]) << 8)
        | (static_cast<uint32_t>(p[2]) << 16)
        | (static_cast<uint32_t>(p[3]) << 24);
}

uint16_t readLe16(const unsigned char *p) {
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
