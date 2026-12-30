#include "core/KeyScan.h"
#include "core/KeyTexts.h"

#include <filesystem>
#include <iostream>
#include <sstream>

using namespace modmenu::keys;

int main(int argc, char** argv) {
    int  failures = 0;
    auto check = [&](bool v, char const* m) {
        if (!v) {
            ++failures;
            std::cerr << "FAIL " << m << '\n';
        }
    };
    // "path=keys;" for every binding found
    auto text = [](std::vector<FoundKey> const& found) {
        std::string out;
        for (auto const& f : found) out += f.path + "=" + describeCombo(f.combo) + ";";
        return out;
    };
    auto expect = [&](char const* source, std::string const& want, char const* m) {
        auto got = text(findInJson(nlohmann::ordered_json::parse(source)));
        if (got != want) std::cerr << "  got  " << got << "\n  want " << want << '\n';
        check(got == want, m);
    };

    expect(R"({"input":{"hotkeys":{"openMenu":"Alt+M","moveLeft":"Ctrl+Left","next":null}}})",
           "input.hotkeys.openMenu=Alt+M;input.hotkeys.moveLeft=Ctrl+" + describeCombo({0x25}) + ";", "LHolo hotkeys");
    expect(R"({"bindings":{"settings":[{"device":"key","code":88},{"device":"key","code":67}],
               "edgeguard":[{"device":"key","code":17},{"device":"key","code":18}],
               "sort":[{"device":"key","code":82}],"pick":[{"device":"mouse","code":4}],"off":null,"none":[]}})",
           "bindings.settings=C+X;bindings.edgeguard=Ctrl+Alt;bindings.sort=R;bindings.pick=MouseSide1;", "Lamium bindings");
    expect(R"({"toggleKey":"F6","open_key":77,"menuKey":"Ctrl+Shift+K"})", "toggleKey=F6;open_key=M;menuKey=Ctrl+Shift+K;",
           "keys at the top level");
    expect(R"({"hotkey":{"key":"M","ctrl":true},"bind":{"key":77,"modifiers":["shift"]}})", "hotkey=Ctrl+M;bind=Shift+M;",
           "key objects");
    expect(R"({"hotkey":["ctrl","M"]})", "hotkey=Ctrl+M;", "a combination as a list");
    expect(R"({"keybinds":[{"action":"zoom","key":"C"}]})", "keybinds.zoom=C;", "a list of bindings");

    expect(R"({"apiKey":"A","side":"LEFT","layout":"END","giveMode":"MOUSE_PICKUP","maxRows":16,"sortKey":"M",
               "key":"M","keyWidth":80,"monkey":"B","bookmarks":[{"key":"M"}],"keyDelay":70})", "", "other values are not keys");
    expect(R"({"hotkey":"","openKey":"NONE","toggleKey":0,"menuKey":true,"dropKey":"minecraft:stone"})", "", "unbound and unknown");
    expect(R"({"openKey":77,"openKeyModifiers":2})", "", "a modifier mask is not guessed");
    expect(R"({"hotkey":{"key":77,"modifiers":2}})", "", "a modifier mask in an object is not guessed");
    expect(R"({"hotkey":{"key":"M","enabled":false}})", "", "a disabled hotkey");

    check(text(findInText("; note\n[hotkeys]\nmenu = F7\nzoom=\"Ctrl+C\"\n[view]\nside=LEFT\ntoggle_key=119\r\n"))
              == "hotkeys.menu=F7;hotkeys.zoom=Ctrl+C;view.toggle_key=F8;",
          "ini and toml");
    check(text(findInGameOptions("gfx_x:1\nkeyboard_type_0_key.mobEffects:90\r\nkeyboard_type_0_key.attack:-99\n"
                                 "keyboard_type_0_key.hotbar.1:49\nkeyboard_type_0_key.copyCoordinates:67\nkeyboard_type_0_key.commandmacro.1:50\nkeyboard_type_0_key.describeBlock:0\n"
                                 "keyboard_type_0_key.menuTabLeft:219\nkeyboard_type_0_key.BEI.show_recipes:82\n"))
              == "mobEffects=Z;attack=MouseLeft;hotbar.1=1;copyCoordinates=Ctrl+Alt+C;commandmacro.1=Alt+2;BEI.show_recipes=R;",
          "options.txt");

    check(parseCombo("LCTRL").empty() || describeCombo(parseCombo("LCTRL")) == "Ctrl", "left modifiers are the same key");
    check(makeCombo({0xA2, 'M'}) == parseCombo("Ctrl+M"), "left Ctrl equals Ctrl");

    auto rows = compare({{"A", "Menu", parseCombo("Alt+M")}, {"A", "Zoom", parseCombo("Z")}, {"A", "Free", parseCombo("F9")},
                         {"A", "Again", parseCombo("F9")}, {"A", "Run", parseCombo("Ctrl+R")},
                         {"B", "Open", parseCombo("Alt+M")}, {"B", "Sort", parseCombo("R")}},
                        {{"", "Effects", parseCombo("Z")}});
    auto& a = rows["A"];
    check(a.size() == 5 && a[0].label == "Menu" && a[0].conflicts.size() == 1 && a[0].conflicts[0].owner == "B"
              && a[0].conflicts[0].label == "Open",
          "same keys in two mods clash, first in the list");
    check(a[1].label == "Run" && a[1].conflicts.size() == 1 && a[1].conflicts[0].partial && a[1].conflicts[0].label == "Sort"
              && rows["B"][1].conflicts.size() == 1 && rows["B"][1].conflicts[0].partial,
          "Ctrl+R and R overlap in both mods, after the same keys");
    check(a[2].label == "Zoom" && a[2].conflicts.empty() && a[2].game == std::vector<std::string>{"Effects"}, "game key is a note");
    check(a[3].conflicts.empty() && a[4].conflicts.empty(), "one mod does not clash with itself");

    auto combos = compare({{"A", "Settings", parseCombo("Z")}, {"A", "Both", makeCombo({'C', 'X'})}, {"A", "Reversed", makeCombo({'X', 'C'})},
                           {"B", "Look", parseCombo("X")}, {"C", "Same", makeCombo({'C', 'X'})}, {"D", "Other", makeCombo({'C', 'V'})},
                           {"E", "Hold", makeCombo({0x11})}, {"F", "Move", parseCombo("Ctrl+F5")}},
                          {{"", "Drop", parseCombo("C")}, {"", "Sneak", makeCombo({0x11})}});
    auto const& both = combos["A"][0];
    check(both.conflicts.size() == 2 && both.conflicts[0].owner == "C" && !both.conflicts[0].partial
              && both.conflicts[1].owner == "B" && both.conflicts[1].partial,
          "C+X: the same combination comes before the overlapping key");
    check(both.game.empty() && both.gameParts == std::vector<std::string>{"Drop"}, "a game key inside a combination");
    check(combos["D"][0].conflicts.empty(), "combinations that only share a key do not clash");
    check(combos["E"][0].conflicts.empty() && combos["F"][0].conflicts.empty() && combos["F"][0].gameParts.empty(),
          "a lone modifier is not an overlap");

    Texts texts;
    texts.addJson(nlohmann::ordered_json::parse(R"({"bei.key.show_recipes":"BEI：查看配方","bei.key.show_recipes.description":"長說明",
                  "hotkey":{"moveLeft":"左移"},"feature.edgeGuard":"邊緣防護","bei.settings.columns":"欄"})"), Lang::Traditional);
    texts.addJson(nlohmann::ordered_json::parse(R"({"bei.key.show_recipes":"BEI: Show Recipes","bei.key.back":"BEI: Back","key.edgeguard":"Guard"})"),
                  Lang::English);
    texts.addJson(nlohmann::ordered_json::parse(R"({"bei.key.back":"返回上一页","hotkey.moveLeft":"左"})"), Lang::Simplified);
    check(texts.find("BEI", "show_recipes", true) == "查看配方" && texts.find("BEI", "show_recipes", false) == "Show Recipes",
          "a translated key without the mod's name in front");
    check(texts.find("X", "moveLeft", true) == "左移" && texts.find("X", "moveLeft", false).empty(), "nested ids, the user's language");
    check(texts.find("BEI", "back", true) == "返回上一页", "other Chinese before English");
    check(texts.find("X", "edgeguard", true) == "邊緣防護" && texts.find("X", "edgeguard", false) == "Guard", "the feature a key switches");
    check(texts.find("X", "columns", true).empty() && texts.find("X", "", true).empty(), "other texts are not key names");
    check(langOf("LHOLO_LANG_ZH_TW") == Lang::Traditional && langOf("en-us") == Lang::English && langOf("ja_JP") == Lang::Other
              && langOf("token") == Lang::Other, "language names");
    Texts broken;
    broken.addTable("MZ");
    broken.addTable(std::string(4096, 'M'));
    check(broken.empty(), "not a DLL");
    // With mod folders: print the names found, to compare with the installed mods.
    for (int i = 1; i + 1 < argc; i += 2) {
        std::filesystem::path folder = argv[i];
        auto name = folder.filename().string();
        auto real = readTexts(folder, folder / (name + ".dll"));
        std::stringstream actions(argv[i + 1]);
        for (std::string a; std::getline(actions, a, ',');)
            std::cout << name << '.' << a << " = " << real.find(name, a, true) << " / " << real.find(name, a, false) << '\n';
    }

    std::cout << "key scan failures=" << failures << '\n';
    return failures ? 1 : 0;
}
