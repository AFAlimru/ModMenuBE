#pragma once

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Finds key bindings in mods' own settings files and compares them. No file access and no game state here.
namespace modmenu::keys {

// The keys of one binding as sorted virtual keys; left/right modifiers count as the same key.
using Combo = std::vector<unsigned>;
inline constexpr unsigned kWheelUp = 0x100, kWheelDown = 0x101; // not virtual keys

struct FoundKey {
    std::string path; // dotted path in the file ("input.hotkeys.openMenu")
    Combo       combo;
};

Combo makeCombo(std::vector<unsigned> keys);
// "Ctrl+M", "LALT+F3", "MouseSide1", ... Empty for unbound or unknown text.
Combo       parseCombo(std::string const& text);
std::string describeCombo(Combo const& combo);
struct KeyName {
    unsigned    vk;
    std::string text;
};
std::vector<KeyName> keyNames(Combo const& combo); // modifiers first

// Values that are named like a binding ("toggleKey", anything under "hotkeys") and read like one. A name or a
// value on its own is not enough, so "apiKey": "abc" and "side": "LEFT" are not taken for keys.
std::vector<FoundKey> findInJson(nlohmann::ordered_json const& root);
// The same for "name = value" files (.ini, .toml, .cfg, .properties), with [section] headers.
std::vector<FoundKey> findInText(std::string_view text);
// Minecraft's options.txt: action ("inventory") and its keys, for keyboard and mouse.
std::vector<FoundKey> findInGameOptions(std::string_view text);

struct Entry {
    std::string owner; // mod name
    std::string label;
    Combo       combo;
};
struct Conflict {
    std::string owner, label; // the other mod's binding
    Combo       combo;
    bool        partial = false; // one combination contains the other: "X" and "C+X"
};
struct Row {
    std::string              label;
    Combo                    combo;
    std::vector<Conflict>    conflicts; // other mods on the same or overlapping keys, the same ones first
    std::vector<std::string> game;      // game actions on the same keys
    std::vector<std::string> gameParts; // game actions on some keys of the combination
};
// Bindings by mod: rows with the same keys as another mod first, then overlapping ones, then those shared with the
// game, then the rest in their given order.
std::map<std::string, std::vector<Row>> compare(std::vector<Entry> const& mods, std::vector<Entry> const& game);

} // namespace modmenu::keys
