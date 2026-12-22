#pragma once

#include <string>
#include <vector>

#include "hadith.h"
#include "settings.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

struct DialogHost {
    HINSTANCE instance = nullptr;
    HWND owner = nullptr;
    AppSettings *settings = nullptr;
    const HadithData *data = nullptr;
};

struct GotoRequest {
    int book = 1;
    int hadith = 1;
};

std::vector<std::wstring> bookTitles(const HadithData &data,
                                       const std::string &language = "ru");

bool showGotoDialog(const DialogHost &host, int currentBook, int currentHadith,
                    GotoRequest &out);
bool showSettingsDialog(const DialogHost &host);
void showAboutBooksDialog(const DialogHost &host);
void showAboutDialog(const DialogHost &host);
