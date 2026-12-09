// A private temporary PE, mapped inertly. No game entrypoint/imports execute.
#include "ModMenu/NativeProfile.h"
#include <Windows.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2)
        return 2;
    std::ifstream input(std::filesystem::path(argv[1]), std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(input)), {});
    if (!input || !menu::VerifyFile(std::as_bytes(std::span(bytes))))
        return 2;
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(bytes.data());
    auto offset = dos->e_lfanew;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(bytes.data() + offset);
    auto tableRva = nt->OptionalHeader.SizeOfImage;
    auto raw = (bytes.size() + 0x1ff) & ~std::size_t(0x1ff);
    bytes.resize(raw + 0x200);
    nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(bytes.data() + offset);
    IMAGE_SECTION_HEADER loader{};
    std::memcpy(loader.Name, ".fixture", 8);
    loader.Misc.VirtualSize = loader.SizeOfRawData = 0x200;
    loader.VirtualAddress = tableRva;
    loader.PointerToRawData = static_cast<DWORD>(raw);
    loader.Characteristics = IMAGE_SCN_MEM_READ | IMAGE_SCN_CNT_INITIALIZED_DATA;
    IMAGE_FIRST_SECTION(nt)[nt->FileHeader.NumberOfSections++] = loader;
    nt->OptionalHeader.SizeOfImage += 0x1000;
    nt->OptionalHeader.CheckSum ^= 0x100000;
    auto rva = menu::NativeGuards(menu::GameBuild::V60).front().rva;
    std::uintptr_t preferred = 0x140000000 + rva;
    std::memcpy(bytes.data() + raw, &preferred, sizeof preferred);
    if (!menu::VerifyFile(std::as_bytes(std::span(bytes))))
        return 1;
    wchar_t directory[MAX_PATH]{}, temporary[MAX_PATH]{};
    if (!GetTempPathW(MAX_PATH, directory) || !GetTempFileNameW(directory, L"mmb", 0, temporary))
        return 2;
    // This path was just created for this fixture. Installed EXEs remain read-only.
    bool written{};
    {
        std::ofstream output(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        written = bool(output);
    }
    if (!written) {
        DeleteFileW(temporary);
        return 2;
    }
    auto image = LoadLibraryExW(temporary, nullptr, DONT_RESOLVE_DLL_REFERENCES);
    menu::NativeProfile profile;
    menu::ProfileDiagnostic diagnostic;
    bool initialized = image && profile.Initialize(image, &diagnostic) && profile.Build() == menu::GameBuild::V60;
    bool excludesLoader = false;
    if (initialized) {
        auto table = reinterpret_cast<std::uintptr_t>(image) + tableRva;
        auto fn = reinterpret_cast<std::uintptr_t>(image) + rva;
        DWORD previous{};
        if (VirtualProtect(reinterpret_cast<void*>(table), 8, PAGE_WRITECOPY, &previous)) {
            std::memcpy(reinterpret_cast<void*>(table), &fn, sizeof fn);
            excludesLoader = profile.Entry(fn) && !profile.Virtual(&table, 0);
        }
    }
    profile.Reset();
    if (image)
        FreeLibrary(image);
    bool removed = DeleteFileW(temporary);
    std::cout << "Unknown-checksum inert initialization: " << initialized
              << "; loader vtable excluded: " << excludesLoader << "; fixture removed: " << removed
              << "; diagnostic: " << menu::DescribeProfileDiagnostic(diagnostic) << '\n';
    return initialized && excludesLoader && removed ? 0 : 1;
}
