#pragma once

#include <cstdint>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

std::string utf8(const std::wstring &text);
std::wstring wide(const std::string &text);
std::wstring lowerWide(const std::wstring &text);
std::string lowerUtf8(const std::string &text);
std::wstring trimWide(const std::wstring &text);

std::wstring exePath();
std::wstring exeDirectory();
std::wstring getEnvW(const wchar_t *name);
std::wstring dataDirectory();
bool ensureDirectory(const std::wstring &path);

bool readFileUtf8(const std::wstring &path, std::string &out);
bool writeFileAtomicUtf8(const std::wstring &path, const std::string &data);

std::string trim(const std::string &value);
std::string normalizeSpaces(const std::string &value);

// Decode a little-endian integer from four bytes.
uint32_t readLe32(const unsigned char *p);
uint16_t readLe16(const unsigned char *p);

// Convert UTF-8 text to UTF-16 for RichEdit controls.
std::wstring utf8ToWide(const std::string &text);
