#include "core/KeyTexts.h"

#include "core/Util.h"

#include <nlohmann/json.hpp>

#include <Windows.h>

#include <algorithm>
#include <cstring>

namespace modmenu::keys {

namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxJson = 2 * 1024 * 1024;
constexpr std::uintmax_t kMaxDll  = 64 * 1024 * 1024;

std::string plain(std::string_view s) { // "show_recipes", "showRecipes" -> "showrecipes"
    std::string out;
    for (char c : s)
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')) out += c;
        else if (c >= 'A' && c <= 'Z') out += char(c - 'A' + 'a');
    return out;
}

bool changedBy(std::wstring const& text, DWORD map) {
    std::wstring out(text.size() * 2 + 1, L'\0');
    int n = LCMapStringEx(L"zh-TW", map, text.c_str(), int(text.size()), out.data(), int(out.size()), nullptr, nullptr, 0);
    return n > 0 && text != std::wstring_view(out.data(), size_t(n));
}

// For tables that do not say which language a text is in.
Lang guess(std::string_view text) {
    if (std::all_of(text.begin(), text.end(), [](char c) { return (unsigned char)c < 0x80; })) return Lang::English;
    auto wide = fromUtf8(text);
    bool han  = false;
    for (wchar_t c : wide) {
        if (c >= 0x3040 && c <= 0x30FF) return Lang::Other; // kana
        han |= c >= 0x4E00 && c <= 0x9FFF;
    }
    if (!han) return Lang::Other;
    return changedBy(wide, LCMAP_SIMPLIFIED_CHINESE) && !changedBy(wide, LCMAP_TRADITIONAL_CHINESE) ? Lang::Traditional
                                                                                                  : Lang::Simplified;
}

bool validUtf8(std::string_view s) {
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0) > 0;
}

void addJsonText(Texts& out, std::string_view text, Lang lang) {
    if (text.size() >= 3 && text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    auto j = nlohmann::ordered_json::parse(text, nullptr, false, true);
    if (j.is_object()) out.addJson(j, lang);
}

BOOL CALLBACK onResource(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR out) {
    try {
        if (IS_INTRESOURCE(name)) return TRUE;
        auto lang = langOf(toUtf8(name));
        if (lang == Lang::Other) return TRUE;
        auto resource = FindResourceW(module, name, type);
        auto size     = resource ? SizeofResource(module, resource) : 0;
        auto data     = size ? LockResource(LoadResource(module, resource)) : nullptr;
        if (data && size <= kMaxJson) addJsonText(*reinterpret_cast<Texts*>(out), {static_cast<char const*>(data), size}, lang);
    } catch (...) {
    }
    return TRUE;
}

} // namespace

Lang langOf(std::string_view name) {
    auto n = toLower(name);
    std::replace(n.begin(), n.end(), '-', '_');
    auto ends = [&](std::string_view tag) {
        return n.size() >= tag.size() && n.compare(n.size() - tag.size(), tag.size(), tag) == 0
            && (n.size() == tag.size() || n[n.size() - tag.size() - 1] == '_' || n[n.size() - tag.size() - 1] == '.');
    };
    if (ends("zh_tw") || ends("zh_hk") || ends("zh_hant")) return Lang::Traditional;
    if (ends("zh_cn") || ends("zh_hans") || ends("zh")) return Lang::Simplified;
    if (ends("en_us") || ends("en_gb") || ends("en")) return Lang::English;
    return Lang::Other;
}

void Texts::add(std::string_view id, std::string_view text, Lang lang) {
    if (lang == Lang::Other || text.empty() || text.size() > 120 || text.find('\n') != text.npos) return;
    std::vector<std::string> parts;
    for (size_t at = 0; at <= id.size();) {
        auto dot = std::min(id.find('.', at), id.size());
        parts.push_back(plain(id.substr(at, dot - at)));
        at = dot + 1;
    }
    if (parts.size() > 2 && (parts.back() == "name" || parts.back() == "title" || parts.back() == "label")) parts.pop_back();
    if (parts.size() < 2 || parts.back().empty()) return;
    auto has = [&](std::initializer_list<char const*> names) {
        return std::any_of(parts.begin(), parts.end() - 1,
                           [&](std::string const& p) { return std::find(names.begin(), names.end(), p) != names.end(); });
    };
    bool key = has({"key", "keys", "hotkey", "hotkeys", "keybind", "keybinds", "keybinding", "keybindings", "keymapping",
                    "binding", "bindings", "shortcut", "shortcuts"});
    if (!key && !has({"feature", "features"})) return;
    all_.push_back({std::move(parts.back()), !key, lang, std::string(text)});
}

void Texts::addJson(nlohmann::ordered_json const& root, Lang lang) {
    auto walk = [&](auto& self, nlohmann::ordered_json const& j, std::string const& prefix, int depth) -> void {
        if (!j.is_object() || depth > 8) return;
        for (auto const& [name, value] : j.items()) {
            if (value.is_string()) add(prefix + name, value.get_ref<std::string const&>(), lang);
            else self(self, value, prefix + name + ".", depth + 1);
        }
    };
    walk(walk, root, {}, 0);
}

void Texts::addTable(std::string_view dll) {
    auto read = [&](size_t at, auto& out) {
        if (at > dll.size() || dll.size() - at < sizeof out) return false;
        std::memcpy(&out, dll.data() + at, sizeof out);
        return true;
    };
    IMAGE_DOS_HEADER   dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!read(0, dos) || dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 || !read(size_t(dos.e_lfanew), nt)
        || nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC)
        return;
    std::vector<IMAGE_SECTION_HEADER> sections;
    size_t at = size_t(dos.e_lfanew) + 24 + nt.FileHeader.SizeOfOptionalHeader;
    for (unsigned i = 0; i < nt.FileHeader.NumberOfSections; ++i, at += sizeof(IMAGE_SECTION_HEADER)) {
        IMAGE_SECTION_HEADER s{};
        if (!read(at, s)) return;
        if (s.PointerToRawData > dll.size() || s.SizeOfRawData > dll.size() - s.PointerToRawData) return;
        if (s.Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA) sections.push_back(s);
    }
    // A string_view in the file: address, then length; the literal it points to ends in a zero.
    auto view = [&](size_t offset, size_t limit) -> std::string_view {
        std::uint64_t pair[2];
        if (!read(offset, pair) || pair[0] < nt.OptionalHeader.ImageBase || !pair[1] || pair[1] > limit) return {};
        auto rva = pair[0] - nt.OptionalHeader.ImageBase;
        for (auto const& s : sections)
            if (rva >= s.VirtualAddress && rva - s.VirtualAddress < s.SizeOfRawData) {
                auto in = rva - s.VirtualAddress;
                if (pair[1] >= s.SizeOfRawData - in) return {};
                auto text = dll.substr(s.PointerToRawData + size_t(in), size_t(pair[1]));
                return text.data()[text.size()] == '\0' && text.find('\0') == text.npos ? text : std::string_view{};
            }
        return {};
    };
    for (auto const& s : sections)
        for (size_t o = (size_t(s.PointerToRawData) + 7) & ~size_t(7), end = size_t(s.PointerToRawData) + s.SizeOfRawData; o + 32 <= end; o += 8) {
            auto id = view(o, 80);
            if (id.find('.') == id.npos || !std::all_of(id.begin(), id.end(), [](char c) {
                    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '_' || c == '-';
                }))
                continue;
            auto text = view(o + 16, 120);
            if (text.empty() || !validUtf8(text)) continue;
            auto lang = guess(text);
            // "feature.zoom", "help.zoom": a list of ids, not a text
            if (lang == Lang::English && text.find(' ') == text.npos && text.find('.') != text.npos) continue;
            add(id, text, lang);
        }
}

std::string Texts::find(std::string_view mod, std::string_view action, bool chinese) const {
    auto        name = plain(action);
    Text const* best = nullptr;
    auto        rank = [&](Text const& t) { return int(t.lang) * 2 + !t.feature; };
    for (auto const& t : all_)
        if (t.action == name && (chinese || t.lang == Lang::English) && (!best || rank(t) > rank(*best))) best = &t;
    if (!best || name.empty()) return {};
    std::string_view text = best->text; // "BEI：查看配方" stands under the mod's name already
    if (toLower(text.substr(0, mod.size())) == toLower(mod)) {
        auto rest = text.substr(mod.size());
        for (std::string_view colon : {":", "：", " - "})
            if (rest.substr(0, colon.size()) == colon) {
                rest.remove_prefix(colon.size());
                while (!rest.empty() && rest[0] == ' ') rest.remove_prefix(1);
                if (!rest.empty()) text = rest;
                break;
            }
    }
    return std::string(text);
}

Texts readTexts(fs::path const& folder, fs::path const& dll) {
    Texts out;
    for (auto const* sub : {"lang", "langs", "language", "languages", "locale", "locales", "i18n", "translations"}) {
        std::error_code ec;
        for (auto it = fs::directory_iterator(folder / sub, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code e;
            auto            lang = langOf(pathUtf8(it->path().stem()));
            std::string     text;
            if (lang == Lang::Other || toLower(pathUtf8(it->path().extension())) != ".json" || !it->is_regular_file(e)
                || it->file_size(e) > kMaxJson || e || !readFile(it->path(), text))
                continue;
            addJsonText(out, text, lang);
        }
    }
    std::error_code ec;
    auto            size = dll.empty() ? 0 : fs::file_size(dll, ec);
    if (ec || !size || size > kMaxDll) return out;
    // As data: no code of the mod runs and its imports are not resolved.
    if (auto module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
        EnumResourceNamesW(module, RT_RCDATA, onResource, reinterpret_cast<LONG_PTR>(&out));
        FreeLibrary(module);
    }
    if (std::string bytes; readFile(dll, bytes)) out.addTable(bytes);
    return out;
}

} // namespace modmenu::keys
