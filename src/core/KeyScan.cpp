#include "core/KeyScan.h"

#include "core/ModOpener.h"
#include "core/Util.h"
#include "modmenu/ModMenuBinding.h"

#include <Windows.h>

#include <algorithm>
#include <charconv>
#include <initializer_list>

namespace modmenu::keys {

namespace {

using json = nlohmann::ordered_json;

unsigned normalize(unsigned vk) {
    switch (vk) {
    case VK_LSHIFT: case VK_RSHIFT: return VK_SHIFT;
    case VK_LCONTROL: case VK_RCONTROL: return VK_CONTROL;
    case VK_LMENU: case VK_RMENU: return VK_MENU;
    case VK_RWIN: return VK_LWIN;
    default: return vk;
    }
}

bool isModifier(unsigned vk) { return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LWIN; }

bool any(std::string const& word, std::initializer_list<char const*> list) {
    return std::any_of(list.begin(), list.end(), [&](char const* w) { return word == w; });
}

// "openMenuKey" / "open_menu-key" -> open, menu, key
std::vector<std::string> words(std::string_view name) {
    std::vector<std::string> out;
    std::string              word;
    auto flush = [&] {
        if (!word.empty()) out.push_back(toLower(word));
        word.clear();
    };
    bool lower = false;
    for (char c : name) {
        bool upper = c >= 'A' && c <= 'Z';
        if (c == '_' || c == '-' || c == '.' || c == ' ') {
            flush();
            lower = false;
            continue;
        }
        if (upper && lower) flush();
        word += c;
        lower = !upper;
    }
    flush();
    return out;
}

// How much a name says "this is a key binding".
enum class Hint {
    None,
    Plain,  // just "key"/"code": also the usual name of an identifier
    Weak,   // "toggleKey"
    Strong, // "hotkey", "keybinds"
};

Hint hintOf(std::vector<std::string> const& w) {
    for (size_t i = 0; i < w.size(); ++i) {
        if (any(w[i], {"hotkey", "hotkeys", "keybind", "keybinds", "keybinding", "keybindings", "bind", "binds",
                       "binding", "bindings", "shortcut", "shortcuts", "keycode", "keycodes", "keymap"}))
            return Hint::Strong;
        if (i + 1 < w.size()
            && ((w[i] == "hot" && any(w[i + 1], {"key", "keys"}))
                || (w[i] == "key" && any(w[i + 1], {"bind", "binds", "binding", "bindings", "code", "codes", "map"}))))
            return Hint::Strong;
    }
    if (w.size() == 1 && any(w[0], {"key", "code", "vk"})) return Hint::Plain;
    if (!w.empty() && (any(w.back(), {"key", "keys", "vk"}) || w.front() == "key")) return Hint::Weak;
    return Hint::None;
}

// Names that describe a binding, or (outside a group of bindings) are keys of another kind.
bool excluded(std::vector<std::string> const& w, bool inBindings) {
    return std::any_of(w.begin(), w.end(), [&](std::string const& s) {
        if (any(s, {"modifier", "modifiers", "mods", "type", "device", "behavior", "behaviour", "label", "title",
                    "action", "description", "comment", "version", "delay", "ms", "seconds", "cooldown", "interval", "count",
                    "color", "colour"}))
            return true;
        return !inBindings
            && any(s, {"api", "secret", "token", "license", "public", "private", "encryption", "primary", "sort",
                       "name", "id", "mode", "enabled", "enable", "size", "min", "max", "lang", "language"});
    });
}

struct Scan {
    std::vector<FoundKey> found;

    void add(std::string const& path, Combo combo) {
        if (!combo.empty() && found.size() < 256) found.push_back({path, std::move(combo)});
    }

    // One value as keys. `numbers`: whether a bare number may be a virtual key here.
    static Combo value(json const& v, bool numbers) {
        if (v.is_string()) return parseCombo(v.get<std::string>());
        if (numbers && v.is_number_integer()) {
            auto n = v.get<long long>();
            bool mouse = n == VK_MBUTTON || n == VK_XBUTTON1 || n == VK_XBUTTON2;
            if (n > 0 && n < 255 && (mouse || binding::Allowed(unsigned(n)))) return makeCombo({unsigned(n)});
        }
        return {};
    }

    // {"device": "key", "code": 88}: how Lamium stores each key of a combination.
    static Combo deviceKey(json const& o) {
        auto device = o.find("device");
        auto code   = o.find("code");
        if (device == o.end() || code == o.end() || !device->is_string() || !code->is_number_integer()) return {};
        auto d = toLower(device->get<std::string>());
        auto n = code->get<long long>();
        if ((d == "key" || d == "keyboard") && n > 0 && n < 256) return makeCombo({unsigned(n)});
        if (d == "mouse" && n >= 1 && n <= 5) {
            constexpr unsigned buttons[] = {VK_LBUTTON, VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
            return makeCombo({buttons[n - 1]});
        }
        if (d == "wheel" && (n == 1 || n == -1)) return makeCombo({n > 0 ? kWheelUp : kWheelDown});
        return {};
    }

    // {"key": "M", "ctrl": true} or {"key": 77, "modifiers": ["ctrl"]}. Returns true when `o` is one binding.
    bool chordObject(json const& o, std::string const& path) {
        if (auto combo = deviceKey(o); !combo.empty()) {
            add(path, std::move(combo));
            return true;
        }
        json const* key = nullptr;
        for (auto const& [k, v] : o.items())
            if (any(toLower(k), {"key", "vk", "keycode", "key_code", "code"}) && (v.is_string() || v.is_number_integer()))
                key = &v;
        if (!key) return false;
        for (auto const& [k, v] : o.items())
            if (any(toLower(k), {"enabled", "enable"}) && v.is_boolean() && !v.get<bool>()) return true;
        Combo combo = value(*key, true);
        if (combo.empty()) return true;
        std::vector<unsigned> all(combo.begin(), combo.end());
        auto modifier = [&](std::string const& name) {
            if (any(name, {"ctrl", "control"})) all.push_back(VK_CONTROL);
            else if (name == "shift") all.push_back(VK_SHIFT);
            else if (name == "alt") all.push_back(VK_MENU);
            else if (any(name, {"win", "meta", "super"})) all.push_back(VK_LWIN);
            else return false;
            return true;
        };
        for (auto const& [k, v] : o.items()) {
            if (v.is_boolean() && v.get<bool>()) modifier(toLower(k));
            if (any(toLower(k), {"modifiers", "modifier", "mods"})) {
                // A bit mask means something else in every mod: better no answer than a wrong one.
                if (v.is_number() && v.get<double>() != 0) return true;
                if (v.is_string() && !v.get<std::string>().empty() && !modifier(toLower(v.get<std::string>()))) return true;
                if (v.is_array())
                    for (auto const& m : v)
                        if (!m.is_string() || !modifier(toLower(m.get<std::string>()))) return true;
            }
        }
        add(path, makeCombo(std::move(all)));
        return true;
    }

    void array(json const& a, std::string const& path, bool numbers) {
        std::vector<unsigned> all;
        size_t                plain = 0;
        bool                  devices = true;
        for (auto const& v : a) {
            Combo combo = v.is_object() ? deviceKey(v) : value(v, numbers);
            devices &= v.is_object();
            if (combo.empty() && v.is_string()) { // a lone modifier is only a key inside a combination
                auto m = toLower(v.get<std::string>());
                if (any(m, {"ctrl", "control"})) combo = {VK_CONTROL};
                else if (m == "shift") combo = {VK_SHIFT};
                else if (m == "alt") combo = {VK_MENU};
            }
            if (combo.empty()) return;
            for (auto k : combo) plain += !isModifier(k);
            all.insert(all.end(), combo.begin(), combo.end());
        }
        // ["F8", "F9"] may be two alternatives; only the device form is known to be pressed together.
        if (devices || plain <= 1) add(path, makeCombo(std::move(all)));
    }

    void walk(json const& node, std::string const& path, bool inBindings, int depth) {
        if (depth > 12) return;
        if (node.is_array()) {
            size_t i = 0;
            for (auto const& v : node) {
                std::string p = path + "." + std::to_string(i++);
                if (!v.is_object()) continue;
                if (inBindings) {
                    // [{"action": "zoom", "key": "C"}]: named by its action
                    for (auto const* n : {"action", "id", "name"})
                        if (auto it = v.find(n); it != v.end() && it->is_string() && !it->get_ref<std::string const&>().empty()) {
                            p = path + "." + it->get<std::string>();
                            break;
                        }
                    if (chordObject(v, p)) continue;
                }
                walk(v, p, inBindings, depth + 1);
            }
            return;
        }
        if (!node.is_object()) return;
        for (auto const& [name, v] : node.items()) {
            auto        w    = words(name);
            auto        hint = hintOf(w);
            std::string p    = path.empty() ? name : path + "." + name;
            bool        here = inBindings || hint == Hint::Strong;
            if (v.is_object()) {
                if (here || hint == Hint::Weak)
                    if (chordObject(v, p)) continue;
                walk(v, p, here || (w.size() == 1 && w[0] == "keys"), depth + 1);
                continue;
            }
            if (v.is_array()) {
                if (here || hint == Hint::Weak) {
                    auto before = found.size();
                    array(v, p, true);
                    if (found.size() != before) continue;
                }
                walk(v, p, here, depth + 1);
                continue;
            }
            if (excluded(w, inBindings)) continue;
            if (!here && hint != Hint::Weak) continue;
            // "fooKeyModifiers" beside "fooKey": a mask only that mod can read.
            bool masked = false;
            for (auto const& [other, m] : node.items())
                if (other.size() > name.size() && other.rfind(name, 0) == 0 && m.is_number() && m.get<double>() != 0
                    && toLower(other).find("mod", name.size()) != std::string::npos)
                    masked = true;
            // A number is only a key where the name ends in it: "toggleKey": 119, not "keyWidth": 80.
            bool numbers = here || any(w.back(), {"key", "vk"});
            if (!masked) add(p, value(v, numbers));
        }
    }
};

std::string_view trimmed(std::string_view v) {
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t' || v.back() == '\r')) v.remove_suffix(1);
    return v;
}

template <class F>
void eachLine(std::string_view text, F&& f) {
    while (!text.empty()) {
        auto end = text.find('\n');
        f(trimmed(text.substr(0, end)));
        if (end == std::string_view::npos) break;
        text.remove_prefix(end + 1);
    }
}

std::optional<int> number(std::string_view v) {
    int  n   = 0;
    auto res = std::from_chars(v.data(), v.data() + v.size(), n);
    if (v.empty() || res.ec != std::errc() || res.ptr != v.data() + v.size()) return std::nullopt;
    return n;
}

} // namespace

Combo makeCombo(std::vector<unsigned> keys) {
    for (auto& k : keys) k = normalize(k);
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
}

Combo parseCombo(std::string const& text) {
    if (text.empty() || text.size() > 48) return {};
    if (auto c = parseChord(text)) {
        std::vector<unsigned> all{c->vk};
        if (c->ctrl) all.push_back(VK_CONTROL);
        if (c->alt) all.push_back(VK_MENU);
        if (c->shift) all.push_back(VK_SHIFT);
        if (c->win) all.push_back(VK_LWIN);
        return makeCombo(std::move(all));
    }
    if (auto b = binding::ParseInput(text); b && b->key) {
        std::vector<unsigned> all{b->key};
        if (b->modifiers & binding::Ctrl) all.push_back(VK_CONTROL);
        if (b->modifiers & binding::Shift) all.push_back(VK_SHIFT);
        if (b->modifiers & binding::LeftAlt) all.push_back(VK_MENU);
        return makeCombo(std::move(all));
    }
    return {};
}

std::string describeCombo(Combo const& combo) {
    std::string out;
    for (auto const& key : keyNames(combo)) out += (out.empty() ? "" : "+") + key.text;
    return out;
}

std::vector<KeyName> keyNames(Combo const& combo) {
    std::vector<KeyName> out;
    for (auto [vk, name] : {std::pair{unsigned(VK_CONTROL), "Ctrl"}, {unsigned(VK_MENU), "Alt"},
                            {unsigned(VK_SHIFT), "Shift"}, {unsigned(VK_LWIN), "Win"}})
        if (std::find(combo.begin(), combo.end(), vk) != combo.end()) out.push_back({vk, name});
    for (auto vk : combo) {
        if (isModifier(vk)) continue;
        auto put = [&](std::string name) { out.push_back({vk, std::move(name)}); };
        if (vk == VK_LBUTTON) put("MouseLeft");
        else if (vk == VK_RBUTTON) put("MouseRight");
        else if (vk == kWheelUp) put("WheelUp");
        else if (vk == kWheelDown) put("WheelDown");
        else put(describeChord(Chord{.vk = vk}));
    }
    return out;
}

std::vector<FoundKey> findInJson(json const& root) {
    Scan scan;
    scan.walk(root, {}, false, 0);
    return std::move(scan.found);
}

std::vector<FoundKey> findInText(std::string_view text) {
    Scan        scan;
    std::string section;
    bool        sectionBindings = false;
    eachLine(text, [&](std::string_view line) {
        if (line.empty() || line[0] == '#' || line[0] == ';' || line.starts_with("//")) return;
        if (line.front() == '[' && line.back() == ']') {
            section         = std::string(trimmed(line.substr(1, line.size() - 2)));
            auto w          = words(section);
            sectionBindings = hintOf(w) == Hint::Strong || (!w.empty() && w.back() == "keys");
            return;
        }
        auto eq = line.find('=');
        if (eq == std::string_view::npos || eq == 0) return;
        std::string name(trimmed(line.substr(0, eq)));
        auto        v = trimmed(line.substr(eq + 1));
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
            v = v.substr(1, v.size() - 2);
        auto w    = words(name);
        auto hint = hintOf(w);
        if (w.empty() || excluded(w, sectionBindings)) return;
        bool here = sectionBindings || hint == Hint::Strong;
        if (!here && hint != Hint::Weak) return;
        // A single digit is the key; a longer number is a key code.
        auto n     = v.size() > 1 ? number(v) : std::nullopt;
        auto combo = n ? Scan::value(json(*n), here || any(w.back(), {"key", "vk"})) : parseCombo(std::string(v));
        scan.add(section.empty() ? name : section + "." + name, std::move(combo));
    });
    return std::move(scan.found);
}

std::vector<FoundKey> findInGameOptions(std::string_view text) {
    std::vector<FoundKey> out;
    constexpr std::string_view prefix = "keyboard_type_0_key.";
    eachLine(text, [&](std::string_view line) {
        if (!line.starts_with(prefix)) return;
        line.remove_prefix(prefix.size());
        auto colon = line.rfind(':');
        if (colon == std::string_view::npos) return;
        std::string action(line.substr(0, colon));
        if (action.starts_with("menu")) return; // only used inside menus
        auto values = line.substr(colon + 1);
        while (!values.empty()) { // an action can have several keys
            auto comma = values.find(',');
            if (auto n = number(trimmed(values.substr(0, comma)))) {
                unsigned vk = 0;
                if (*n > 0 && *n < 255) vk = unsigned(*n);
                else if (*n == -99) vk = VK_LBUTTON;
                else if (*n == -98) vk = VK_RBUTTON;
                else if (*n == -97) vk = VK_MBUTTON;
                std::vector<unsigned> all{vk};
                // The file names only the last key of these: Ctrl+Alt+C, Alt+1.
                bool copy = action == "copyCoordinates" || action == "copyFacingCoordinates";
                if (copy) all.push_back(VK_CONTROL);
                if (copy || action.starts_with("commandmacro.")) all.push_back(VK_MENU);
                if (vk) out.push_back({action, makeCombo(std::move(all))});
            }
            if (comma == std::string_view::npos) break;
            values.remove_prefix(comma + 1);
        }
    });
    return out;
}

std::map<std::string, std::vector<Row>> compare(std::vector<Entry> const& mods, std::vector<Entry> const& game) {
    // Pressing the longer combination presses the shorter one too. A lone Ctrl, Alt or Shift is part of nearly
    // every combination and says nothing.
    auto inside = [](Combo const& part, Combo const& whole) {
        return part.size() < whole.size() && !(part.size() == 1 && isModifier(part[0]))
            && std::includes(whole.begin(), whole.end(), part.begin(), part.end());
    };
    std::map<std::string, std::vector<Row>> out;
    for (auto const& e : mods) {
        Row row{e.label, e.combo, {}, {}, {}};
        for (auto const& other : mods) {
            if (other.owner == e.owner) continue;
            bool same = other.combo == e.combo;
            if (same || inside(other.combo, e.combo) || inside(e.combo, other.combo))
                row.conflicts.push_back({other.owner, other.label, other.combo, !same});
        }
        std::stable_partition(row.conflicts.begin(), row.conflicts.end(), [](Conflict const& c) { return !c.partial; });
        for (auto const& g : game) {
            if (g.combo == e.combo) row.game.push_back(g.label);
            else if (inside(g.combo, e.combo)) row.gameParts.push_back(g.label);
        }
        out[e.owner].push_back(std::move(row));
    }
    auto rank = [](Row const& r) { 
        if (!r.conflicts.empty()) return r.conflicts.front().partial ? 1 : 0;
        return !r.game.empty() || !r.gameParts.empty() ? 2 : 3;
    };
    for (auto& [owner, rows] : out)
        std::stable_sort(rows.begin(), rows.end(), [&](Row const& a, Row const& b) { return rank(a) < rank(b); });
    return out;
}

} // namespace modmenu::keys
