#pragma once

#include <cstddef>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

std::wstring systemErrorText(DWORD code);
bool ensureDirectory(const std::wstring &path);
bool readFileUtf8(const std::wstring &path, std::string &out,
                  size_t maxBytes = 64u * 1024u * 1024u,
                  std::wstring *error = nullptr);
bool writeFileAtomicUtf8(const std::wstring &path, const std::string &data,
                         std::wstring *error = nullptr);
