#include <Windows.h>
#include "compat/HeldPresses.h"
#include "compat/NativeBridge.h"
#include "ui/Ui.h"
#include "modmenu/ModMenuBinding.h"
#include "workspace/Service.h"
#include "ui/WorkspaceView.h"
#include <iostream>

namespace fixture {
bool foreground = true, native = false;
modmenu::binding::Snapshot physicalKeys{};
modmenu::compat::Observation observed{true, true, 1, 100};
SHORT keyState(int key) {
    return physicalKeys[unsigned(key)] ? SHORT(0x8000) : 0;
}
HWND foregroundWindow() {
    return foreground ? reinterpret_cast<HWND>(1) : nullptr;
}
DWORD windowProcess(HWND, DWORD* pid) {
    *pid = GetCurrentProcessId();
    return 1;
}
} // namespace fixture
#define GetAsyncKeyState fixture::keyState
#define GetForegroundWindow fixture::foregroundWindow
#define GetWindowThreadProcessId fixture::windowProcess
#include "../src/ui/ModMenuScreen.cpp"
#undef GetAsyncKeyState
#undef GetForegroundWindow
#undef GetWindowThreadProcessId
#include "../src/ui/WorkspaceView.cpp"

namespace modmenu::compat {
bool installNativeBridge() {
    return false;
}
bool nativeReady() {
    return fixture::native;
}
Observation nativeObservation() {
    return fixture::observed;
}
std::string gameLanguage() {
    return "en_US";
}
} // namespace modmenu::compat

int main() {
    using namespace modmenu;
    int failures = 0, checks = 0;
    auto check = [&](bool value, char const* message) {
        ++checks;
        if (!value) {
            ++failures;
            std::cerr << "FAIL: " << message << '\n';
        }
    };
    settings().hotkey = VK_F8;
    settings().hotkeyModifiers = 0;
    fixture::physicalKeys[VK_F8] = true;
    check(ui::handleWindowMessage(WM_KEYDOWN, VK_F8, 0) && ui::gPending,
          "cold fallback F8 requests a frame without native admission");
    ui::gRequests = {};
    ui::gPending = false;
    fixture::physicalKeys = {};
    ui::notifyFocusLost();
    fixture::foreground = false;
    ui::pollInputRelease();
    fixture::foreground = true;
    fixture::physicalKeys['K'] = true;
    ui::pollInputRelease();
    check(!ui::gHotkeyArmed, "closed-menu recovery stays gated while any key is held");
    fixture::physicalKeys = {};
    ui::pollInputRelease();
    fixture::physicalKeys[VK_F8] = true;
    check(ui::handleWindowMessage(WM_KEYDOWN, VK_F8, 0) && ui::gPending,
          "first F8 after closed-menu focus recovery opens without needing a prior UI frame");
    ui::gRequests = {};
    ui::gPending = false;
    ui::gFocusLost = false;
    fixture::physicalKeys = {};
    ui::gOpen = true;
    ui::gInputActive = true;
    settings().pauseInputWhileOpen = true;
    check(ui::acceptsUiInput() && ui::blocksGameInput(),
          "fallback overlay remains usable without native extension");
    settings().pauseInputWhileOpen = false;
    check(!ui::blocksGameInput(), "upstream input-blocking preference remains effective");
    settings().pauseInputWhileOpen = true;
    ui::gInputActive = false;
    check(!ui::acceptsUiInput(), "hidden or release-gated UI rejects queued input");
    ui::gInputActive = true;
    fixture::foreground = false;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(),
          "focus loss releases all game and UI input ownership");
    fixture::foreground = true;
    ui::gFocusLost = true;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(),
          "focus notification immediately suspends input before next frame");
    ui::gFocusLost = false;
    fixture::native = true;
    ui::gNativeOpen = true;
    ui::gOriginIdentity = 100;
    ui::gOriginScene = 1;
    check(ui::acceptsUiInput() && ui::blocksGameInput(), "known native origin owns input");
    fixture::observed.identity = 101;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(), "changed native identity rejects queued input");
    fixture::observed.identity = 100;
    fixture::observed.eligible = false;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(), "invalid native scene rejects queued input");
    fixture::observed.eligible = true;
    ui::gOpen = false;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(), "closed menu owns no input");
    compat::Admission admission;
    admission.observe({true, true, 1, 100});
    admission.open();
    admission.observe({true, false, 1, 100});
    check(admission.retained() && !admission.visible(), "temporary focus loss preserves menu origin");
    admission.observe({true, true, 1, 100});
    check(admission.visible(), "return to original scene resumes menu");
    admission.observe({true, true, 1, 101});
    check(!admission.retained(), "different scene identity invalidates retained page");
    compat::ReleaseGate gate;
    binding::Snapshot keys{};
    keys['K'] = true;
    gate.suspend();
    check(!gate.allow(keys), "held key cannot trigger on return");
    keys['K'] = false;
    check(gate.allow(keys), "released inputs allow safe resume");
    ui::gNativeOpen = false;
    // Actual cold-open/frame path with native observation outside main/pause.
    // Keep background catalogue work offline by supplying a fresh local cache.
    auto cache = paths::selfDir() / L"cache";
    std::filesystem::create_directories(cache);
    auto index = cache / L"lip-index.json";
    bool hadIndex = std::filesystem::exists(index);
    std::string previousIndex;
    if (hadIndex) readFile(index, previousIndex);
    writeFileAtomic(index, R"({"mods":[]})");
    LipCatalog::instance().loadBlocking();
    if (hadIndex) writeFileAtomic(index, previousIndex);
    else std::filesystem::remove(index);
    settings().checkUpdatesOnOpen = false;
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    fixture::native = true;
    fixture::foreground = true;
    fixture::observed = {false, false, 0, 0};
    fixture::physicalKeys = {};
    fixture::physicalKeys[VK_F8] = true;
    ui::gRequests = {};
    ui::gPending = false;
    ui::gInputActive = false;
    check(ui::handleWindowMessage(WM_KEYDOWN, VK_F8, 0) && ui::gPending,
          "native-ready non-menu scene accepts the opening hotkey");
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput() && ui::blocksGameInput(),
          "native-ready hotkey cold-open admits UI and input guard in a world scene");
    fixture::physicalKeys = {};
    for (int frame = 0; frame < 3; ++frame) ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(),
          "hotkey-open menu remains open on subsequent non-menu frames");
    fixture::observed = {true, true, 2, 200};
    ui::prepareFrame(900, 760);
    fixture::observed = {false, false, 0, 0};
    ui::prepareFrame(900, 760);
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(),
          "hotkey-open menu survives native scene and identity changes");
    settings().pauseInputWhileOpen = false;
    check(!ui::blocksGameInput(), "world hotkey-open preserves game-input preference");
    settings().pauseInputWhileOpen = true;
    ui::notifyFocusLost();
    fixture::foreground = false;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::acceptsUiInput() && !ui::blocksGameInput(),
          "world hotkey-open retains page but releases ownership on blur");
    fixture::foreground = true;
    fixture::physicalKeys['K'] = true;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::acceptsUiInput(), "world hotkey-open gates held input on refocus");
    fixture::physicalKeys = {};
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(), "world hotkey-open resumes after physical release");
    fixture::physicalKeys[VK_F8] = true;
    ui::handleWindowMessage(WM_KEYDOWN, VK_F8, 0);
    ui::prepareFrame(900, 760);
    check(!ui::gOpen, "world hotkey toggles its open menu closed");
    fixture::physicalKeys = {};
    fixture::observed = {true, true, 1, 100};
    ui::requestNativeOpen(fixture::observed);
    fixture::observed.identity = 101;
    ui::prepareFrame(900, 760);
    check(!ui::gOpen, "stale native-button request is refused after origin changes");
    ui::requestNativeOpen(fixture::observed);
    fixture::observed = {false, true, 0, 0};
    ui::prepareFrame(900, 760);
    check(!ui::gOpen, "native button cannot open in a non-menu scene");
    fixture::observed = {true, true, 1, 100};
    ui::requestNativeOpen(fixture::observed);
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::gNativeOpen && ui::acceptsUiInput(),
          "valid native button opens and captures its own screen origin");
    ui::notifyFocusLost();
    fixture::foreground = false;
    fixture::observed.foreground = false;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::acceptsUiInput(), "native-button menu retains page during temporary blur");
    fixture::foreground = true;
    fixture::observed.foreground = true;
    fixture::physicalKeys[VK_LBUTTON] = true;
    ui::prepareFrame(900, 760);
    check(!ui::acceptsUiInput(), "native-button refocus waits for mouse release");
    fixture::physicalKeys = {};
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(), "native-button menu resumes on its original screen");
    fixture::observed.identity = 101;
    check(!ui::acceptsUiInput() && !ui::blocksGameInput(),
          "native-button origin change immediately releases queued input");
    ui::prepareFrame(900, 760);
    check(!ui::gOpen, "native-button origin change closes only that menu");
    ui::requestOpen();
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::gNativeOpen, "generic API open does not inherit a native-button origin");
    fixture::observed = {false, false, 0, 0};
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(), "generic API menu persists outside native menu scenes");
    fixture::native = false;
    ui::prepareFrame(900, 760);
    fixture::native = true;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::acceptsUiInput(), "generic menu survives native readiness transitions");
    ui::requestClose();
    ui::prepareFrame(900, 760);
    settings().hotkey = 'J';
    settings().hotkeyModifiers = binding::Ctrl;
    fixture::physicalKeys['J'] = true;
    check(!ui::handleWindowMessage(WM_KEYDOWN, 'J', 0), "configured chord still requires its modifier");
    fixture::physicalKeys[VK_LCONTROL] = true;
    check(ui::handleWindowMessage(WM_KEYDOWN, 'J', 0), "configured chord opens outside native menu scenes");
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::gNativeOpen, "configured chord uses generic opening policy");
    fixture::physicalKeys = {};
    ui::requestClose();
    ui::prepareFrame(900, 760);
    ui::requestToggle();
    fixture::observed = {true, true, 1, 100};
    ui::requestNativeOpen(fixture::observed);
    fixture::observed.identity = 101;
    ui::prepareFrame(900, 760);
    check(!ui::gOpen, "last native-button request cannot inherit an earlier generic toggle");
    ui::requestNativeOpen(fixture::observed);
    ui::requestOpen();
    fixture::observed = {false, false, 0, 0};
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ui::gNativeOpen, "later generic open replaces a queued native origin");
    ui::requestClose();
    ui::prepareFrame(900, 760);
    // Exercise the real frame preparation and Workspace lifecycle together.
    fixture::native = true;
    fixture::foreground = true;
    settings().hotkey = VK_F8;
    settings().hotkeyModifiers = 0;
    fixture::physicalKeys[VK_F8] = true;
    check(ui::handleWindowMessage(WM_KEYDOWN, VK_F8, 0), "world hotkey can launch Workspace host");
    ui::prepareFrame(900, 760);
    fixture::physicalKeys = {};
    ui::gState.view = ui::View::Workspace;
    ui::gState.configMod = "FocusFixture";
    auto session = workspace::service().registerProvider(
        R"({"schemaVersion":1,"plugin":{"id":"FocusFixture","entry":"Focus.dll","versions":["1"]},"pages":[{"id":"jobs","label":"Jobs","controls":[{"id":"status","type":"status","label":"Status"}]}]})",
        "FocusFixture", "Focus.dll", "1");
    ModInfo mod;
    mod.name = "FocusFixture";
    mod.loaded = true;
    auto adapter = std::make_shared<Adapter>();
    adapter->workspace = workspace::parseEntry(
        R"({"workspace":{"version":1,"entries":[{"id":"jobs","type":"page","target":"jobs","label":"Jobs"}]}})");
    mod.adapter = adapter;
    check(session && ui::workspaces::open(mod),
          "loaded opt-in workspace opens from a native-ready world hotkey menu");
    ui::prepareFrame(900, 760);
    ui::workspaces::model.page = "jobs";
    ui::workspaces::model.scroll["jobs"] = 24;
    ui::workspaces::model.committed["name"] = "Saved";
    ui::workspaces::model.text["name"] = "Unfinished";
    ui::workspaces::model.editing = "name";
    ui::notifyFocusLost();
    fixture::foreground = false;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::gState.view == ui::View::Workspace && !ui::acceptsUiInput(),
          "real frame retains workspace while unfocused");
    check(ui::workspaces::model.text["name"] == "Saved" && ui::workspaces::model.page == "jobs" &&
              ui::workspaces::model.scroll["jobs"] == 24,
          "real blur cancels unfinished edit and retains page scroll");
    fixture::foreground = true;
    fixture::physicalKeys['K'] = true;
    ui::prepareFrame(900, 760);
    check(!ui::acceptsUiInput(), "real frame gates held input after focus recovery");
    fixture::physicalKeys['K'] = false;
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::gState.view == ui::View::Workspace && ui::acceptsUiInput(),
          "real frame restores original workspace after release");
    fixture::native = true;
    fixture::observed = {true, true, 1, 100};
    ui::prepareFrame(900, 760);
    fixture::observed.identity = 101;
    ui::prepareFrame(900, 760);
    fixture::observed = {false, false, 0, 0};
    ui::prepareFrame(900, 760);
    check(ui::gOpen && ui::gState.view == ui::View::Workspace && ui::acceptsUiInput() &&
              ui::workspaces::model.page == "jobs" && ui::workspaces::model.scroll["jobs"] == 24,
          "hotkey Workspace retains its page across native scene and identity changes");
    ui::requestClose();
    ui::prepareFrame(900, 760);
    fixture::observed = {true, true, 1, 100};
    ui::requestNativeOpen(fixture::observed);
    ui::prepareFrame(900, 760);
    ui::gState.view = ui::View::Workspace;
    ui::gState.configMod = "FocusFixture";
    check(ui::workspaces::open(mod), "native-button menu can launch its provider Workspace");
    ui::prepareFrame(900, 760);
    fixture::observed.identity = 101;
    ui::prepareFrame(900, 760);
    check(!ui::gOpen && ui::gState.view == ui::View::List,
          "native-button Workspace closes when its captured origin changes");
    ui::requestOpen();
    ui::prepareFrame(900, 760);
    ui::gState.view = ui::View::Workspace;
    ui::gState.configMod = "FocusFixture";
    check(ui::workspaces::open(mod), "generic Workspace can reopen after native origin invalidation");
    workspace::service().unregisterProvider(session);
    ui::prepareFrame(900, 760);
    ui::prepareFrame(900, 760);
    check(!ui::gOpen && ui::gState.view == ui::View::List,
          "provider-session removal still closes a generic Workspace");
    ui::requestOpen();
    ui::prepareFrame(900, 760);
    ImGui::GetIO().ClearInputKeys();
    ImGui::GetIO().KeysData[ImGuiKey_Escape - ImGuiKey_NamedKey_BEGIN].Down = true; // its release never arrives
    ui::requestClose("Esc");
    ui::prepareFrame(900, 760);
    check(!ui::gOpen && ImGui::IsKeyDown(ImGuiKey_Escape), "Esc closes the menu while the key is held");
    ui::requestOpen();
    ui::prepareFrame(900, 760);
    check(ui::gOpen && !ImGui::IsKeyDown(ImGuiKey_Escape), "reopening forgets the key that closed the menu");
    compat::HeldPresses held;
    check(held.pass(1, true, false) && held.pass(1, false, true),
          "the release of a press the game saw reaches it while the menu is open");
    check(!held.pass(1, true, true) && !held.pass(1, false, true), "clicks inside the menu stay out of the game");
    check(!held.pass(2, false, true) && held.pass(2, false, false), "other releases follow the menu state");
    ImGui::DestroyContext();
    std::cout << "Production menu input checks: " << checks << ", failures: " << failures << '\n';
    return failures ? 1 : 0;
}
