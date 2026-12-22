#include "localize.h"

namespace {

bool g_english = false;

}  // namespace

void setUiLanguage(const std::string &code) {
    g_english = code == "en";
}

std::string uiLanguageCode() {
    return g_english ? "en" : "ru";
}

bool uiEnglish() {
    return g_english;
}

std::wstring tr(const wchar_t *ru, const wchar_t *en) {
    return g_english ? std::wstring(en) : std::wstring(ru);
}
