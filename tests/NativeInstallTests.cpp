// Real MinHook on an inert exact game mapping, never executing any game code.
// The native loader/reader originals are replaced with fixture callbacks. An
// engine definition event is interleaved at the earliest hook activation.
#include <Windows.h>
#include <MinHook.h>
#include <string>
#include <iostream>
#include <fstream>
#include "core/Paths.h"
namespace fixture {
HMODULE image{};
std::string captured;
int events{}, creates{};
std::wstring failureMode;
bool applyFailed{};
HMODULE WINAPI module(LPCWSTR name) {
    return name ? ::GetModuleHandleW(name) : image;
}
void load(void*, void const*);
unsigned char parse(void*, char const*, std::size_t, void*, char);
void definitionEvent();
bool patched(unsigned rva) {
    return reinterpret_cast<unsigned char*>(image)[rva] == 0xE9;
}
MH_STATUS WINAPI create(LPVOID target, LPVOID detour, LPVOID* original) {
    ++creates;
    auto status = ::MH_CreateHook(target, detour, original);
    if (status == MH_OK) {
        auto rva = reinterpret_cast<std::uintptr_t>(target) - reinterpret_cast<std::uintptr_t>(image);
        if (rva == 0x416F40)
            *original = reinterpret_cast<void*>(load);
        if (rva == 0xE033870)
            *original = reinterpret_cast<void*>(parse);
    }
    return status;
}
MH_STATUS WINAPI enable(LPVOID target) {
    auto status = ::MH_EnableHook(target);
    if (status == MH_OK && target == reinterpret_cast<unsigned char*>(image) + 0x416F40)
        definitionEvent();
    return status;
}
MH_STATUS WINAPI queue(LPVOID target) {
    if (failureMode == L"queue-fail" && target == reinterpret_cast<unsigned char*>(image) + 0xE033870)
        return MH_ERROR_MEMORY_ALLOC;
    return ::MH_QueueEnableHook(target);
}
MH_STATUS WINAPI apply() {
    if (!applyFailed && (failureMode == L"apply-fail" || failureMode == L"partial-apply")) {
        applyFailed = true;
        if (failureMode == L"partial-apply") {
            ::MH_EnableHook(reinterpret_cast<unsigned char*>(image) + 0x416F40);
            ::MH_EnableHook(reinterpret_cast<unsigned char*>(image) + 0xE033870);
        }
        return MH_ERROR_MEMORY_PROTECT;
    }
    auto status = ::MH_ApplyQueued();
    if (status == MH_OK && patched(0x416F40))
        definitionEvent();
    return status;
}
} // namespace fixture
#define GetModuleHandleW fixture::module
#define MH_CreateHook fixture::create
#define MH_EnableHook fixture::enable
#define MH_QueueEnableHook fixture::queue
#define MH_ApplyQueued fixture::apply
#include "../src/compat/NativeBridge.cpp"
#undef GetModuleHandleW
#undef MH_CreateHook
#undef MH_EnableHook
#undef MH_QueueEnableHook
#undef MH_ApplyQueued

namespace modmenu::ui {
bool isOpen() {
    return false;
}
bool blocksGameInput() {
    return false;
}
void requestNativeOpen(modmenu::compat::Observation) {}
} // namespace modmenu::ui
namespace fixture {
std::string const source =
    R"({"namespace":"start","main_button@common.button":{},"stacked_row":{"type":"panel"},"main_buttons_panel":{"controls":[{"stacked_rows":{"type":"stack_panel","controls":[{"play@start.play_button_stack":{}},{"settings@start.stacked_row":{"keep":7}}]}}]},"unknown":{"retain":true}})";
unsigned char parse(void*, char const* bytes, std::size_t length, void*, char) {
    captured.assign(bytes, length);
    return 1;
}
void load(void*, void const*) {
    using namespace modmenu::compat;
    ++events;
    // This is the real production parse path, with the exact audited caller.
    // Calling a mapped native original or executing the mapped EXE is forbidden.
    if (patched(0xE033870))
        ParseDefinition(profile->Address(0x416FC0), nullptr, source.data(), source.size(), nullptr, 0);
    else
        parse(nullptr, source.data(), source.size(), nullptr, 0);
}
void definitionEvent() {
    using namespace modmenu::compat;
    alignas(8) std::array<std::byte, 48> callback{}, record{};
    auto table = profile->Address(0xE75C408);
    char const* path = "ui/start_screen.json";
    std::size_t length = 20, capacity = 31;
    std::memcpy(callback.data(), &table, 8);
    std::memcpy(callback.data() + 8, &path, 8);
    std::memcpy(callback.data() + 24, &length, 8);
    std::memcpy(callback.data() + 32, &capacity, 8);
    void* values[]{record.data(), record.data() + record.size(), record.data() + record.size()};
    DefinitionLoadHook(callback.data(), values);
}
// Another mod hooked the menu event handler before us, the way LeviLamina does it:
// a five byte jump to a relay near the game, which jumps on to the mod's DLL.
// Runs on any supported game image. No game code is executed.
unsigned foreignController(void*, void const*) {
    return 77;
}
int foreignHook(std::wstring const& mode) {
    using namespace modmenu::compat;
    int checks{}, failures{};
    auto check = [&](bool value, char const* message) {
        ++checks;
        if (!value) {
            ++failures;
            std::cerr << "FAIL: " << message << '\n';
        }
    };
    NativeProfile probe;
    if (!probe.Initialize(image))
        return 2;
    auto target = reinterpret_cast<unsigned char*>(
        probe.Address(mode == L"foreign-hook-elsewhere" ? 0x4819B70 : kMenuEventEntry));
    unsigned char* relay{};
    for (auto near_ = reinterpret_cast<std::uintptr_t>(image) - 0x10000; !relay && near_ > 0x10000 &&
         reinterpret_cast<std::uintptr_t>(image) - near_ < 0x40000000; near_ -= 0x10000)
        relay = static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(near_ & ~std::uintptr_t(0xFFFF)),
                                                         4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!relay)
        return 2;
    void* destination = reinterpret_cast<void*>(foreignController);
    if (mode == L"foreign-hook-unowned") { // code that belongs to no DLL
        relay[64] = 0xC3;
        destination = relay + 64;
    }
    unsigned char const jump[]{0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(relay, jump, 6);
    std::memcpy(relay + 6, &destination, 8);
    DWORD protection{};
    VirtualProtect(target, 64, PAGE_EXECUTE_WRITECOPY, &protection);
    auto delta = static_cast<std::int32_t>(relay - (target + 5));
    target[0] = 0xE9;
    std::memcpy(target + 1, &delta, 4);
    if (mode == L"foreign-hook-changed-body")
        target[12] ^= 1;
    VirtualProtect(target, 64, protection, &protection);
    bool installed = installNativeBridge();
    if (mode == L"foreign-hook") {
        check(installed && nativeReady(), "the bridge installs next to another mod's menu event hook");
        check(reinterpret_cast<unsigned (*)(void*, void const*)>(target)(nullptr, nullptr) == 77,
              "an event that is not ours still reaches the other mod");
    } else {
        check(!installed && !nativeReady() && creates == 0, "a changed game function still keeps the bridge off");
    }
    std::cout << "Foreign hook: " << checks << " checks / " << failures << " failures\n";
    std::cout.flush();
    TerminateProcess(GetCurrentProcess(), failures ? 1 : 0); // hooks stay in the mapped image
    return 0;
}
} // namespace fixture
int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring(argv[1]) == L"--refused-image") {
        fixture::image = GetModuleHandleW(nullptr); // test host, never an accepted game
        modmenu::log::init();
        bool installed = modmenu::compat::installNativeBridge();
        std::ifstream log(modmenu::paths::selfDir() / L"logs/latest.log");
        std::string text((std::istreambuf_iterator<char>(log)), {});
        bool ok = !installed && !modmenu::compat::nativeReady() && fixture::creates == 0 &&
                  text.find("WARN [ModMenuBE] Local bridge inactive: disk-identity") != std::string::npos &&
                  text.find("ERROR [ModMenuBE] Local bridge inactive") == std::string::npos;
        std::cout << "Optional refusal remains inactive without hooks and logs WARN: " << ok << '\n';
        return ok ? 0 : 1;
    }
    if (argc < 2 || argc > 3) {
        std::cout << "Inert native installation skipped; pass exact 26.52 game EXE (foreign-hook*: any supported one) and optional scenario.\n";
        return 0;
    }
    fixture::image = LoadLibraryExW(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!fixture::image)
        return 2;
    fixture::failureMode = argc == 3 ? argv[2] : L"baseline";
    if (fixture::failureMode.starts_with(L"foreign-hook"))
        return fixture::foreignHook(fixture::failureMode);
    auto installed = modmenu::compat::installNativeBridge();
    int failures{}, checks{};
    auto check = [&](bool value, char const* message) {
        ++checks;
        if (!value) {
            ++failures;
            std::cerr << "FAIL: " << message << '\n';
        }
    };
    if (fixture::failureMode == L"baseline") {
        check(installed && modmenu::compat::nativeReady(),
              "real native group installs on the exact inert image");
        check(fixture::events == 1, "one engine load event runs at the earliest activation boundary");
        check(fixture::captured.find("mmb_button@start.main_button") != std::string::npos,
              "first engine definition is transformed without a half-enabled loader/reader pair");
        check(fixture::captured.find("\"retain\":true") != std::string::npos,
              "native parse event retains unrelated definition fields");
    } else {
        check(!installed && !modmenu::compat::nativeReady(),
              "group preparation/application failure stays inactive");
        for (auto rva : {0x416F40, 0xE033870, 0x662FBE0, 0x48560A0, 0x48560B0, 0x4819AF0})
            check(!fixture::patched(rva), "failed group leaves no active native hook or queued enable");
        check(MH_ApplyQueued() == MH_OK, "no queued native activation is left behind after failure");
        check(!fixture::patched(0x416F40) && !fixture::patched(0xE033870),
              "a later apply cannot resurrect a failed definition hook pair");
    }
    modmenu::compat::ready = false;
    for (auto rva : {0x416F40, 0xE033870, 0x662FBE0, 0x48560A0, 0x48560B0, 0x4819AF0}) {
        auto target = reinterpret_cast<unsigned char*>(fixture::image) + rva;
        MH_DisableHook(target);
        MH_RemoveHook(target);
    }
    MH_Uninitialize();
    FreeLibrary(fixture::image);
    std::cout << "Inert native install: " << checks << " checks / " << failures << " failures\n";
    return failures ? 1 : 0;
}
