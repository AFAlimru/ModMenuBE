#pragma once

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Names of key bindings from the translations a mod ships itself. They are read from the installed mod while the
// game runs, never copied into ModMenuBE. Windows only.
namespace modmenu::keys {

enum class Lang { Other, English, Simplified, Traditional };

class Texts {
public:
    // {"hotkey.openMenu": "開啟選單"} or the same nested.
    void addJson(nlohmann::ordered_json const& root, Lang lang);
    // A DLL's own table of {id, text} string pairs. The file is only read as data.
    void addTable(std::string_view dll);

    // The text for a binding ("moveLeft") of `mod`: a key's own name first, else the feature it switches. Chinese
    // falls back to the other Chinese before English. Empty when the mod has none.
    std::string find(std::string_view mod, std::string_view action, bool chinese) const;
    bool        empty() const { return all_.empty(); }

private:
    struct Text {
        std::string action; // last part of the id, lower case letters and digits only
        bool        feature;
        Lang        lang;
        std::string text;
    };
    void add(std::string_view id, std::string_view text, Lang lang);
    std::vector<Text> all_;
};

Lang langOf(std::string_view name); // of a file or resource name: "zh_TW", "en-us", "LHOLO_LANG_ZH_TW"

// lang/*.json and the like in the mod's folder, then its DLL: embedded language files and the table above.
Texts readTexts(std::filesystem::path const& folder, std::filesystem::path const& dll);

} // namespace modmenu::keys
