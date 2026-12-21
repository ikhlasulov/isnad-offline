#include "atomic_file.h"

#include <algorithm>
#include <cstdint>
#include <string>

std::wstring systemErrorText(DWORD code) {
    wchar_t *buffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER
        | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = FormatMessageW(
        flags, nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t *>(&buffer), 0, nullptr);
    std::wstring text;
    if (length && buffer) {
        text.assign(buffer, length);
        while (!text.empty()
               && (text.back() == L'\r' || text.back() == L'\n'
                   || text.back() == L' ')) {
            text.pop_back();
        }
    }
    if (buffer) LocalFree(buffer);
    if (text.empty()) {
        text = L"Windows error " + std::to_wstring(code);
    }
    return text;
}

bool ensureDirectory(const std::wstring &path) {
    if (path.empty()) return false;
    DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES) {
        return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    for (size_t pos = 0; pos <= path.size();) {
        size_t next = path.find_first_of(L"\\/", pos);
        std::wstring prefix = next == std::wstring::npos
            ? path : path.substr(0, next);
        if (prefix.size() == 2 && prefix[1] == L':') {
            // Drive root ("C:") cannot be created.
        } else if (!prefix.empty()) {
            if (!CreateDirectoryW(prefix.c_str(), nullptr)) {
                DWORD error = GetLastError();
                if (error != ERROR_ALREADY_EXISTS) {
                    DWORD existing = GetFileAttributesW(prefix.c_str());
                    if (existing == INVALID_FILE_ATTRIBUTES
                        || !(existing & FILE_ATTRIBUTE_DIRECTORY)) {
                        return false;
                    }
                } else if ((GetFileAttributesW(prefix.c_str())
                            & FILE_ATTRIBUTE_DIRECTORY) == 0) {
                    return false;
                }
            }
        }
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
    attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES
        && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool readFileUtf8(const std::wstring &path, std::string &out,
                  size_t maxBytes, std::wstring *error) {
    out.clear();
    if (error) error->clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = systemErrorText(GetLastError());
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0) {
        DWORD code = GetLastError();
        CloseHandle(file);
        if (error) *error = systemErrorText(code ? code : ERROR_READ_FAULT);
        return false;
    }
    if (static_cast<uint64_t>(size.QuadPart) > maxBytes) {
        CloseHandle(file);
        if (error) {
            *error = L"файл слишком большой (" + std::to_wstring(size.QuadPart)
                + L" байт, предел " + std::to_wstring(maxBytes) + L")";
        }
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t offset = 0;
    bool ok = true;
    while (offset < out.size()) {
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(out.size() - offset, 4u * 1024u * 1024u));
        DWORD read = 0;
        if (!ReadFile(file, out.data() + offset, request, &read, nullptr)
            || read == 0) {
            if (error) *error = systemErrorText(GetLastError());
            ok = false;
            break;
        }
        offset += read;
    }
    CloseHandle(file);
    if (!ok) out.clear();
    return ok;
}

bool writeFileAtomicUtf8(const std::wstring &path, const std::string &data,
                         std::wstring *error) {
    if (error) error->clear();
    if (path.empty()) {
        if (error) *error = L"пустой путь";
        return false;
    }
    if (data.size() > static_cast<size_t>(MAXDWORD)) {
        if (error) *error = L"файл больше 4 ГиБ";
        return false;
    }
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos
        && !ensureDirectory(path.substr(0, slash))) {
        if (error) {
            *error = L"не удалось создать каталог "
                + path.substr(0, slash) + L": "
                + systemErrorText(GetLastError());
        }
        return false;
    }
    HANDLE file = INVALID_HANDLE_VALUE;
    std::wstring temp;
    for (int attempt = 0; attempt < 100; ++attempt) {
        temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L"."
            + std::to_wstring(GetTickCount()) + L"." + std::to_wstring(attempt)
            + L".tmp";
        file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE) break;
        if (GetLastError() != ERROR_FILE_EXISTS
            && GetLastError() != ERROR_ALREADY_EXISTS) {
            if (error) *error = systemErrorText(GetLastError());
            return false;
        }
    }
    if (file == INVALID_HANDLE_VALUE) {
        if (error) *error = L"не удалось создать временный файл";
        return false;
    }
    size_t offset = 0;
    bool ok = true;
    while (offset < data.size()) {
        const DWORD chunk = static_cast<DWORD>(
            std::min<size_t>(data.size() - offset, 4u * 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(file, data.data() + offset, chunk, &written, nullptr)
            || written != chunk) {
            if (error) *error = systemErrorText(GetLastError());
            ok = false;
            break;
        }
        offset += written;
    }
    if (ok && !FlushFileBuffers(file)) {
        if (error) *error = systemErrorText(GetLastError());
        ok = false;
    }
    CloseHandle(file);
    if (!ok) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        if (error) *error = systemErrorText(GetLastError());
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

