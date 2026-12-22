#include "settings.h"

#include "hadith.h"
#include "util.h"

#include <algorithm>

namespace {

constexpr int kLayoutVersion = 2;

}  // namespace

void AppSettings::clamp() {
    if (!showArabic && !showTranslation) showArabic = true;
    arabicSize = std::clamp(arabicSize, 18, 40);
    translationSize = std::clamp(translationSize, 9, 16);
    if (language != "en") language = "ru";
    if (contentLanguage != "en") contentLanguage = "ru";
    lastBook = std::clamp(lastBook, 1, HadithData::bookCount());
    lastSection = std::clamp(lastSection, 1, 10000);
    lastHadith = std::clamp(lastHadith, 1, 100000);
    activeTab = std::clamp(activeTab, 0, 1);
    windowW = std::max(720, windowW);
    windowH = std::max(560, windowH);
}

Json settingsToJson(const AppSettings &s) {
    Json root = Json::makeObject();
    root.set("show_arabic", s.showArabic);
    root.set("show_translation", s.showTranslation);
    root.set("arabic_size", s.arabicSize);
    root.set("translation_size", s.translationSize);
    root.set("open_last_position", s.openLastPosition);
    root.set("language", s.language == "en" ? "en" : "ru");
    root.set("content_language",
             s.contentLanguage == "en" ? "en" : "ru");
    root.set("last_book", s.lastBook);
    root.set("last_section", s.lastSection);
    root.set("last_hadith", s.lastHadith);
    root.set("active_tab", s.activeTab);
    if (s.windowSaved) {
        root.set("window_x", s.windowX);
        root.set("window_y", s.windowY);
        root.set("window_w", s.windowW);
        root.set("window_h", s.windowH);
        root.set("window_maximized", s.windowMaximized);
    }
    root.set("layout_version", kLayoutVersion);
    return root;
}

void settingsFromJson(const Json &root, AppSettings &s) {
    if (!root.isObject()) return;
    if (root.get("show_arabic").isBool())
        s.showArabic = root.get("show_arabic").asBool();
    if (root.get("show_translation").isBool())
        s.showTranslation = root.get("show_translation").asBool();
    if (root.get("arabic_size").isNumber())
        s.arabicSize = root.get("arabic_size").asInt();
    if (root.get("translation_size").isNumber())
        s.translationSize = root.get("translation_size").asInt();
    if (root.get("open_last_position").isBool())
        s.openLastPosition = root.get("open_last_position").asBool();
    if (root.get("language").isString())
        s.language = root.get("language").asString() == "en" ? "en" : "ru";
    if (root.get("content_language").isString())
        s.contentLanguage =
            root.get("content_language").asString() == "en" ? "en" : "ru";
    if (root.get("last_book").isNumber())
        s.lastBook = root.get("last_book").asInt();
    if (root.get("last_section").isNumber())
        s.lastSection = root.get("last_section").asInt();
    if (root.get("last_hadith").isNumber())
        s.lastHadith = root.get("last_hadith").asInt();
    if (root.get("active_tab").isNumber())
        s.activeTab = root.get("active_tab").asInt();
    if (root.get("window_x").isNumber() && root.get("window_y").isNumber()
        && root.get("window_w").isNumber()
        && root.get("window_h").isNumber()) {
        s.windowSaved = true;
        s.windowX = root.get("window_x").asInt();
        s.windowY = root.get("window_y").asInt();
        s.windowW = root.get("window_w").asInt();
        s.windowH = root.get("window_h").asInt();
        if (root.get("window_maximized").isBool())
            s.windowMaximized = root.get("window_maximized").asBool();
    }
    s.clamp();
}

bool AppSettings::load(const std::wstring &path) {
    std::string text;
    if (!readFileUtf8(path, text)) return false;
    std::string error;
    Json root = Json::parse(text, &error);
    bool compatible = root.isObject();
    if (compatible) {
        const Json &layout = root.get("layout_version");
        compatible = layout.isNumber() && layout.asInt() == kLayoutVersion;
    }
    if (!compatible) {
        // Recreate an incompatible or damaged config with safe defaults.
        *this = AppSettings{};
        clamp();
        save(path);
        return false;
    }
    settingsFromJson(root, *this);
    clamp();
    return true;
}

bool AppSettings::save(const std::wstring &path, std::wstring *error) const {
    return writeFileAtomicUtf8(path, settingsToJson(*this).dump(2), error);
}
