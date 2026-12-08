#include "ModMenu/NativeProfile.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

namespace {
int checks{}, failures{};
void Check(bool ok, char const* message) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FAIL " << message << '\n';
    }
}

void Image(std::filesystem::path const& path) {
    using namespace menu;
    std::wcout << L"Checking " << path.filename().c_str() << std::endl;
    HANDLE file =
        CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        Check(false, "requested LL60 image readable");
        return;
    }
    LARGE_INTEGER length{};
    if (!GetFileSizeEx(file, &length) || length.QuadPart < 8192) {
        CloseHandle(file);
        Check(false, "LL60 image size");
        return;
    }
    HANDLE map = CreateFileMappingW(file, nullptr, PAGE_WRITECOPY, 0, 0, nullptr);
    auto data = map ? static_cast<std::byte*>(MapViewOfFile(map, FILE_MAP_COPY, 0, 0, 0)) : nullptr;
    CloseHandle(file);
    if (!data) {
        if (map)
            CloseHandle(map);
        Check(false, "LL60 image mapping");
        return;
    }
    // All negative cases modify private pages. Installed files are read-only.
    std::span<std::byte const> bytes(data, static_cast<std::size_t>(length.QuadPart));
    Check(VerifyFile(bytes), "observed complete LL60 image admitted");
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(data);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(data + dos->e_lfanew);
    auto subsystem = nt->OptionalHeader.Subsystem;
    for (WORD sub : {WORD(IMAGE_SUBSYSTEM_WINDOWS_GUI), WORD(IMAGE_SUBSYSTEM_WINDOWS_CUI)}) {
        nt->OptionalHeader.Subsystem = sub;
        Check(VerifyFile(bytes), "reviewed exact GUI/console complete hash admitted");
    }
    nt->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_NATIVE;
    Check(!VerifyFile(bytes), "arbitrary LL60 subsystem refused");
    nt->OptionalHeader.Subsystem = subsystem;
    auto checksum = nt->OptionalHeader.CheckSum;
    nt->OptionalHeader.CheckSum ^= 0x100000;
    Check(VerifyFile(bytes), "loader checksum changes do not change game content identity");
    nt->OptionalHeader.CheckSum = checksum;
    auto sections = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (!sections[i].SizeOfRawData)
            continue;
        auto at = sections[i].PointerToRawData;
        data[at] ^= std::byte{1};
        Check(VerifyFile(bytes) == (i >= 8), "game section changes refused; loader payload is not game identity");
        data[at] ^= std::byte{1};
    }
    auto tail = bytes.size() - 1;
    data[tail] ^= std::byte{1};
    Check(VerifyFile(bytes), "overlay/certificate tail is not game content identity");
    data[tail] ^= std::byte{1};

    auto entry = nt->OptionalHeader.AddressOfEntryPoint;
    nt->OptionalHeader.AddressOfEntryPoint ^= 16;
    Check(!VerifyFile(bytes), "changed original game entrypoint refused");
    nt->OptionalHeader.AddressOfEntryPoint = entry;
    auto imageSize = nt->OptionalHeader.SizeOfImage;
    nt->OptionalHeader.SizeOfImage += 0x1000;
    Check(!VerifyFile(bytes), "unmapped image extent refused");
    nt->OptionalHeader.SizeOfImage = imageSize;
    auto directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION].VirtualAddress ^= 16;
    Check(!VerifyFile(bytes), "redirected game exception directory refused");
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION] = directory;
    auto raw = sections[1].PointerToRawData;
    sections[1].PointerToRawData = sections[0].PointerToRawData;
    Check(!VerifyFile(bytes), "remapped game data refused");
    sections[1].PointerToRawData = raw;

    // Synthetic loader append, not a reconstruction of any reported player EXE.
    // It runs entirely in memory; original game payloads are unchanged.
    std::vector<std::byte> extended(data, data + bytes.size());
    auto extNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(extended.data() + dos->e_lfanew);
    unsigned added = extNt->FileHeader.NumberOfSections < 11 ? 11 - extNt->FileHeader.NumberOfSections : 1;
    auto rawEnd = (extended.size() + 0x1ff) & ~std::size_t(0x1ff);
    extended.resize(rawEnd + added * 0x200);
    extNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(extended.data() + dos->e_lfanew);
    auto extSections = IMAGE_FIRST_SECTION(extNt);
    for (unsigned i = 0; i < added; ++i) {
        IMAGE_SECTION_HEADER extra{};
        std::memcpy(extra.Name, ".testldr", 8);
        extra.Misc.VirtualSize = extra.SizeOfRawData = 0x200;
        extra.VirtualAddress = extNt->OptionalHeader.SizeOfImage;
        extra.PointerToRawData = static_cast<DWORD>(rawEnd + i * 0x200);
        extra.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
        extSections[extNt->FileHeader.NumberOfSections++] = extra;
        extNt->OptionalHeader.SizeOfImage += 0x1000;
    }
    extNt->OptionalHeader.CheckSum = 0x134F0BFD;
    GameBuild selected = GameBuild::Unsupported;
    Check(VerifyFile(extended, &selected) && selected == GameBuild::V60,
          "new bounded loader layout selects verified 60 authority, not header whitelist");
    auto& extra = extSections[extNt->FileHeader.NumberOfSections - 1];
    auto saved = extra;
    extra.VirtualAddress = sections[0].VirtualAddress;
    Check(!VerifyFile(extended), "loader cannot overlap game virtual memory");
    extra = saved;
    extra.PointerToRawData = sections[0].PointerToRawData;
    Check(!VerifyFile(extended), "loader cannot alias game file bytes");
    extra = saved;
    extra.SizeOfRawData = 0xfffffe00;
    Check(!VerifyFile(extended), "loader raw extent overflow refused");
    extra = saved;
    extra.VirtualAddress = 0xfffff000;
    Check(!VerifyFile(extended), "loader virtual overflow refused");
    extra = saved;
    auto import = extNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    extNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = {extra.VirtualAddress, 20};
    Check(VerifyFile(extended), "bounded relocated import directory admitted");
    extNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = 0x1000;
    Check(!VerifyFile(extended), "import directory cannot span unmapped padding");
    extNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = import;
    auto limit = extNt->OptionalHeader.SizeOfHeaders;
    extNt->OptionalHeader.SizeOfHeaders = 0x200;
    selected = GameBuild::V60;
    Check(!VerifyFile(extended, &selected) && selected == GameBuild::Unsupported,
          "failed content admission clears selected build");
    extNt->OptionalHeader.SizeOfHeaders = limit;
    for (unsigned i = 0; i < 8; ++i) {
        auto original = extSections[i];
        extSections[i].Characteristics ^= IMAGE_SCN_MEM_WRITE;
        Check(!VerifyFile(extended), "changed original section protection refused");
        extSections[i] = original;
        extSections[i].VirtualAddress += 0x1000;
        Check(!VerifyFile(extended), "shifted original section RVA refused");
        extSections[i] = original;
        extSections[i].SizeOfRawData -= 0x200;
        Check(!VerifyFile(extended), "truncated original section refused");
        extSections[i] = original;
    }
    auto machine = extNt->FileHeader.Machine;
    extNt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    Check(!VerifyFile(extended), "same section bytes cannot grant authority to wrong machine");
    extNt->FileHeader.Machine = machine;
    extNt->FileHeader.TimeDateStamp ^= 1;
    Check(!VerifyFile(extended), "same sections cannot grant authority to another build timestamp");
    extNt->FileHeader.TimeDateStamp ^= 1;
    extra = saved;
    extra.VirtualAddress = 0x1483B000;
    extNt->OptionalHeader.SizeOfImage = extra.VirtualAddress + 0x1000;
    Check(!VerifyFile(extended), "unbounded loader virtual allocation refused");
    extra = saved;
    extNt->OptionalHeader.SizeOfImage = saved.VirtualAddress + 0x1000;
    Check(VerifyFile(extended), "restored synthetic loader form admitted");

    for (auto const& guard : NativeGuards(GameBuild::V60)) {
        bool found = false;
        for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
            auto const& s = sections[i];
            if (guard.rva < s.VirtualAddress || guard.rva - s.VirtualAddress + 32 > s.SizeOfRawData)
                continue;
            auto entry = bytes.subspan(s.PointerToRawData + guard.rva - s.VirtualAddress, 32);
            Check(MatchEntry(entry, std::as_bytes(std::span(guard.bytes))),
                  "retained exact IDA entry matches LL60 file");
            ProfileDiagnostic diagnostic;
            auto changed = guard.bytes;
            changed[0] ^= 1;
            Check(!VerifyLoadedEntry(guard.rva, std::as_bytes(std::span(changed)), entry, diagnostic) &&
                      diagnostic.failure == ProfileFailure::EntryMismatch && diagnostic.rva == guard.rva,
                  "live entry conflict still refused at every retained guard");
            found = true;
            break;
        }
        Check(found, "retained guard remains mapped at the same RVA");
    }
    std::vector<std::byte> headers(data, data + 8192);
    Check(VerifyLoadedHeaders(bytes, headers, 0x180000000), "LL60 matching loaded headers admitted");
    auto liveNt = reinterpret_cast<IMAGE_NT_HEADERS64*>(headers.data() + dos->e_lfanew);
    liveNt->OptionalHeader.ImageBase = 0x180000000;
    Check(VerifyLoadedHeaders(bytes, headers, 0x180000000), "only ASLR base normalized");
    liveNt->OptionalHeader.CheckSum ^= 1;
    Check(!VerifyLoadedHeaders(bytes, headers, 0x180000000), "LL60 mismatched loaded header refused");
    Check(VerifyFile(bytes), "restored complete LL60 image remains admitted");
    UnmapViewOfFile(data);
    CloseHandle(map);
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    using namespace menu;
    bool singleImage = argc == 3 && std::wstring(argv[1]) == L"--image";
    if (argc != 1 && argc != 2 && !singleImage) {
        std::cerr << "Usage: Native60VariantsTests [LL60-instance-directory | --image PE-file]\n";
        return 2;
    }
    Check(AcceptedIdentity({0x8664, 0x6AD79EE4, 0x13846000, 0x134E6565}), "LL60 PreLoader original identity");
    Check(AcceptedIdentity({0x8664, 0x6AD79EE4, 0x13847000, 0x134DC051}),
          "LL60 PreLoader plus launcher identity");
    Check(!AcceptedIdentity({0x8664, 0x6AD79EE4, 0x13847000, 0x134DC052}), "unknown LL60 identity refused");
    Check(AcceptedIdentity({0x8664, 0x6AD79EE4, 0x13847000, 0x134E7C20}),
          "previous LL60 exact identity retained");
    Check(AcceptedIdentity({0x8664, 0x6AD79EE4, 0x13847000, 0x134E7C21}),
          "reported launcher-before-PreLoader console identity");
    Check(NativeGuards(GameBuild::V60).size() == NativeGuards(GameBuild::V52).size(),
          "complete native guard set retained");
    Check(ResolveNativeRva(GameBuild::V60, 0x416F40) == 0xFD6B0,
          "LL60 retains independently reviewed definition RVA");
    if (argc == 2) {
        auto directory = std::filesystem::path(argv[1]);
        Image(directory / L"Minecraft.Windows.exe.orig");
        Image(directory / L"Minecraft.Windows.exe");
    }
    if (singleImage)
        Image(std::filesystem::path(argv[2]));
    std::cout << checks << " checks / " << failures << " failures\n";
    return failures ? 1 : 0;
}
