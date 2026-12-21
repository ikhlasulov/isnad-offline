#include "util.h"

#include <shlobj.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <iterator>

std::string utf8(const std::wstring &text) {
    if (text.empty()) return {};
    int size = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                   static_cast<int>(text.size()), nullptr, 0,
                                   nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(),
                        static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

std::wstring wide(const std::string &text) {
    if (text.empty()) return {};
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                    static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return {};
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(),
                        static_cast<int>(text.size()), out.data(), size);
    return out;
}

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

bool ensureDirectory(const std::wstring &path) {
    if (path.empty()) return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES
        && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return true;
    }
    for (size_t pos = 0; pos <= path.size();) {
        size_t next = path.find_first_of(L"\\/", pos);
        std::wstring prefix = next == std::wstring::npos
            ? path : path.substr(0, next);
        if (prefix.size() == 2 && prefix[1] == L':') {
            // Drive root ("C:") cannot be created.
        } else if (!prefix.empty()) {
            CreateDirectoryW(prefix.c_str(), nullptr);
        }
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
    attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES
        && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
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

bool readFileUtf8(const std::wstring &path, std::string &out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0
        || size.QuadPart > 64 * 1024 * 1024) {
        CloseHandle(file);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    bool ok = true;
    if (!out.empty()) {
        ok = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &read,
                      nullptr) != 0 && read == out.size();
    }
    CloseHandle(file);
    if (!ok) out.clear();
    return ok;
}

bool writeFileAtomicUtf8(const std::wstring &path, const std::string &data) {
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        ensureDirectory(path.substr(0, slash));
    }
    std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = true;
    if (!data.empty()) {
        ok = WriteFile(file, data.data(), static_cast<DWORD>(data.size()),
                       &written, nullptr) != 0
            && written == data.size();
    }
    if (ok) ok = FlushFileBuffers(file) != 0;
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

std::string trim(const std::string &value) {
    size_t begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    size_t end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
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
