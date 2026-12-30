#include "core/KeyConflicts.h"

#include "compat/ModMenu/Settings.h"
#include "core/I18n.h"
#include "core/KeyTexts.h"
#include "core/Log.h"
#include "core/ModRegistry.h"
#include "core/Paths.h"
#include "core/Settings.h"
#include "core/Util.h"

#include <Windows.h>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <thread>

namespace modmenu {

namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxFileBytes = 1024 * 1024;
constexpr size_t         kMaxFiles     = 48; // per mod

bool isJson(std::string const& ext) { return ext == ".json" || ext == ".jsonc" || ext == ".json5"; }
bool isText(std::string const& ext) {
    return ext == ".ini" || ext == ".toml" || ext == ".cfg" || ext == ".conf" || ext == ".properties";
}

// Settings live in the mod's folder itself or in config/. Other folders hold data, languages and resources.
std::vector<fs::path> settingsFiles(fs::path const& folder) {
    std::vector<fs::path> out;
    auto take = [&](fs::directory_entry const& e) {
        std::error_code ec;
        if (out.size() >= kMaxFiles || !e.is_regular_file(ec)) return;
        auto name = toLower(pathUtf8(e.path().filename()));
        auto ext  = toLower(pathUtf8(e.path().extension()));
        if (name.rfind("manifest.json", 0) == 0 || name.rfind("modmenu", 0) == 0) return;
        if ((isJson(ext) || isText(ext)) && e.file_size(ec) <= kMaxFileBytes && !ec) out.push_back(e.path());
    };
    std::error_code ec;
    for (auto it = fs::directory_iterator(folder, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) take(*it);
    ec.clear();
    auto options = fs::directory_options::skip_permission_denied;
    for (auto it = fs::recursive_directory_iterator(folder / "config", options, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it.depth() >= 3) it.disable_recursion_pending();
        take(*it);
    }
    return out;
}

// The mod's own translations, read again only when its DLL or a language file changed. Worker thread only.
keys::Texts const& textsOf(ModInfo const& mod) {
    struct Cached {
        std::vector<std::pair<std::uintmax_t, fs::file_time_type>> stamp;
        keys::Texts                                                texts;
    };
    static std::map<std::string, Cached> cache;
    auto dll = mod.entry.empty() ? fs::path{} : mod.folder / fromUtf8(mod.entry);
    decltype(Cached::stamp) stamp;
    auto mark = [&](fs::path const& p) {
        std::error_code ec;
        auto            size = fs::file_size(p, ec);
        auto            time = fs::last_write_time(p, ec);
        if (!ec) stamp.emplace_back(size, time);
    };
    mark(dll);
    std::error_code ec;
    for (auto it = fs::directory_iterator(mod.folder / "lang", ec); !ec && it != fs::directory_iterator(); it.increment(ec)) mark(it->path());
    auto [at, isNew] = cache.try_emplace(mod.name);
    if (isNew || at->second.stamp != stamp) at->second = {std::move(stamp), keys::readTexts(mod.folder, dll)};
    return at->second.texts;
}

// What the mod calls the binding in its own translations, else its id made readable.
std::string nameOf(ModInfo const& mod, std::string const& action) {
    auto text = textsOf(mod).find(mod.name, action, activeLanguage() != "en_US");
    return text.empty() ? humanizeKey(action) : text;
}

// The name the mod's adapter gives the option, else the mod's own name for it.
std::string labelFor(ModInfo const& mod, fs::path const& file, std::string const& path) {
    if (mod.adapter) {
        std::error_code ec;
        if (auto const* f = mod.adapter->fileFor(fs::relative(file, mod.folder, ec)))
            for (auto const& section : f->sections)
                for (auto const& option : section.options)
                    if (option.key == path && !option.label.empty()) return option.label.get();
        if (mod.adapter->open.present && mod.adapter->open.key == path && !mod.adapter->open.label.empty())
            return mod.adapter->open.label.get();
    }
    std::string rest = path, last;
    for (;;) { // "hotkeys.openMenu.key" is named by "openMenu"
        auto dot = rest.rfind('.');
        last     = dot == std::string::npos ? rest : rest.substr(dot + 1);
        bool generic = toLower(last) == "key" || std::all_of(last.begin(), last.end(), [](char c) { return c >= '0' && c <= '9'; });
        if (!generic || dot == std::string::npos) break;
        rest.resize(dot);
    }
    return nameOf(mod, last);
}

void addMod(std::vector<keys::Entry>& out, ModInfo const& mod) {
    std::set<std::pair<std::string, keys::Combo>> seen;
    auto add = [&](std::string label, keys::Combo combo) {
        if (!combo.empty() && seen.emplace(label, combo).second) out.push_back({mod.name, std::move(label), std::move(combo)});
    };
    if (mod.self) { // read from memory: a new key is saved later than it is chosen
        std::vector<unsigned> all{unsigned(settings().hotkey.load())};
        auto                  modifiers = settings().hotkeyModifiers.load();
        if (modifiers & binding::Ctrl) all.push_back(VK_CONTROL);
        if (modifiers & binding::Shift) all.push_back(VK_SHIFT);
        if (modifiers & binding::LeftAlt) all.push_back(VK_MENU);
        if (all[0]) add(tr("settings.hotkey"), keys::makeCombo(std::move(all)));
        return;
    }
    if (mod.legacySettings) { // modmenu.settings.json says which fields are keys
        auto draft = menu::LoadSettings(mod.folder.parent_path(), pathUtf8(mod.folder.filename()));
        if (draft.valid) {
            auto lang = activeLanguage();
            for (auto const& f : draft.fields)
                if (f.type == menu::SettingType::Key || f.type == menu::SettingType::Binding) {
                    auto const& t = lang.rfind("zh", 0) == 0 ? f.labelText.tw : f.labelText.en;
                    add(t.empty() ? f.label : t, keys::parseCombo(menu::SettingKeyCaption(f)));
                }
            return;
        }
    }
    bool openKeyStored = false;
    for (auto const& file : settingsFiles(mod.folder)) {
        std::string text;
        if (!readFile(file, text)) continue;
        std::vector<keys::FoundKey> found;
        if (isJson(toLower(pathUtf8(file.extension())))) {
            auto j = nlohmann::ordered_json::parse(text, nullptr, false, true);
            if (j.is_discarded()) continue;
            found = keys::findInJson(j);
            if (mod.adapter && !mod.adapter->open.key.empty() && resolvePath(j, mod.adapter->open.key)) openKeyStored = true;
        } else {
            found = keys::findInText(text);
        }
        for (auto& k : found) add(labelFor(mod, file, k.path), std::move(k.combo));
    }
    // The mod's menu key while its settings file does not name one.
    if (mod.adapter && mod.adapter->open.present && !openKeyStored && !mod.adapter->open.hotkey.empty())
        add(mod.adapter->open.label.empty() ? tr("keys.open_menu") : mod.adapter->open.label.get(),
            keys::parseCombo(mod.adapter->open.hotkey));
}

// options.txt of the player who last played: in the instance when its data is kept apart, else in AppData.
std::optional<fs::path> gameOptions() {
    auto const            instance = paths::modsDir().parent_path();
    std::vector<fs::path> roots{instance / "Minecraft Bedrock" / "Users"};
    // LeviLauncher leaves the instance's own data in place when isolation is turned off.
    if (std::string text; readFile(instance / ".levilauncher" / "instance.json", text)) {
        auto j = nlohmann::json::parse(text, nullptr, false);
        if (j.is_object() && j.contains("enableIsolation") && j["enableIsolation"] == false) roots.clear();
    }
    wchar_t appData[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH)) roots.push_back(fs::path(appData) / "Minecraft Bedrock" / "Users");
    for (auto const& root : roots) {
        std::optional<fs::path> best;
        fs::file_time_type      bestTime{};
        std::error_code         ec;
        for (auto it = fs::directory_iterator(root, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            if (it->path().filename() == "Shared") continue;
            auto            file = it->path() / "games" / "com.mojang" / "minecraftpe" / "options.txt";
            std::error_code e;
            auto            time = fs::last_write_time(file, e);
            if (!e && (!best || time > bestTime)) {
                best     = file;
                bestTime = time;
            }
        }
        if (best) return best;
    }
    return std::nullopt;
}

std::string gameLabel(std::string const& action) {
    std::string id = "game_key." + action;
    if (action.rfind("hotbar.", 0) == 0) return tr("game_key.hotbar") + std::string(" ") + action.substr(7);
    std::string text = tr(id.c_str());
    return text == id ? humanizeKey(action) : text;
}

} // namespace

KeyConflicts& KeyConflicts::instance() {
    static auto* i = new KeyConflicts; // never destroyed: the worker may outlive static teardown
    return *i;
}

void KeyConflicts::refresh() {
    std::lock_guard lock(mutex_);
    if (running_) {
        again_ = true;
        return;
    }
    running_ = true;
    try {
        std::thread([this] { run(); }).detach();
    } catch (std::exception const& e) {
        running_ = false;
        log::warn("key scan not started: {}", e.what());
    }
}

void KeyConflicts::run() {
    for (;;) {
        std::shared_ptr<Result const> result;
        try {
            std::vector<keys::Entry> mods, game;
            auto const list = ModRegistry::instance().mods();
            for (auto const& mod : *list) {
                if (!mod->enabled) continue;
                try {
                    addMod(mods, *mod);
                } catch (std::exception const& e) {
                    log::warn("could not read the keys of {}: {}", mod->name, e.what());
                }
            }
            std::string text;
            if (auto file = gameOptions(); file && readFile(*file, text))
                for (auto& k : keys::findInGameOptions(text)) {
                    auto dot = k.path.find('.');
                    if (dot == std::string::npos || k.path.rfind("hotbar.", 0) == 0 || k.path.rfind("commandmacro.", 0) == 0) {
                        game.push_back({{}, gameLabel(k.path), std::move(k.combo)});
                        continue;
                    }
                    // "BEI.show_recipes": a key a mod added to the game's own controls. It stays in the file after
                    // the mod is removed.
                    auto prefix = toLower(k.path.substr(0, dot));
                    for (auto const& mod : *list)
                        if (mod->enabled && toLower(mod->name) == prefix)
                            mods.push_back({mod->name, nameOf(*mod, k.path.substr(dot + 1)), std::move(k.combo)});
                }
            result = std::make_shared<Result const>(keys::compare(mods, game));
        } catch (std::exception const& e) {
            log::warn("key scan failed: {}", e.what());
        }
        std::lock_guard lock(mutex_);
        if (result) result_ = std::move(result);
        if (!again_) {
            running_ = false;
            return;
        }
        again_ = false;
    }
}

std::shared_ptr<KeyConflicts::Result const> KeyConflicts::result() const {
    std::lock_guard lock(mutex_);
    return result_;
}

KeyConflicts::Level KeyConflicts::level(std::string const& mod) const {
    auto r = result();
    if (!r) return Level::None;
    auto it = r->find(mod);
    if (it == r->end() || it->second.empty() || it->second.front().conflicts.empty()) return Level::None;
    return it->second.front().conflicts.front().partial ? Level::Overlap : Level::Same; // the worst come first
}

} // namespace modmenu
