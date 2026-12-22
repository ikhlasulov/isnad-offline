#pragma once

#include <string>

// Application UI language. Russian is the default for backwards compatibility.
void setUiLanguage(const std::string &code);
std::string uiLanguageCode();
bool uiEnglish();

// Returns the Russian or English variant of a user-visible string.
std::wstring tr(const wchar_t *ru, const wchar_t *en);
