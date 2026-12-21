#pragma once

#include <string>

#include "json.h"

struct AppSettings {
    bool showArabic = true;
    bool showTranslation = true;
    int arabicSize = 26;
    int translationSize = 11;
    bool openLastPosition = true;

    int lastBook = 1;
    int lastSection = 1;
    int lastHadith = 1;

    // Window placement and UI state persisted between runs.
    bool windowSaved = false;
    int windowX = 0;
    int windowY = 0;
    int windowW = 1040;
    int windowH = 700;
    bool windowMaximized = false;
    int activeTab = 0;

    bool load(const std::wstring &path);
    bool save(const std::wstring &path, std::wstring *error = nullptr) const;
    void clamp();
};

Json settingsToJson(const AppSettings &settings);
void settingsFromJson(const Json &root, AppSettings &settings);
