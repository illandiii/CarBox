// Finds the question about buying in the game file on disk, and tries the list of our items.
#include "unlock.hpp"
#include <cstdio>
#include <fstream>
#include <string>
#include <thread>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

int main(int argc, char** argv)
{
    unlock::Ours ours;
    check("empty: nothing is ours", !ours.has(0) && !ours.has(0x4BBA611F));
    check("no item cannot be added", !ours.add(0) && !ours.has(0));
    check("one item", ours.add(0x4BBA611F) && ours.has(0x4BBA611F) && !ours.has(0x31CD4FAF));
    check("twice is once", !ours.add(0x4BBA611F));
    std::thread many[4];
    for (uint32_t t = 0; t < 4; ++t)
        many[t] = std::thread([&, t] { for (uint32_t i = 0; i < 40; ++i) ours.add(0x1000 + (i + t) % 40); });
    for (auto& t : many) t.join();
    bool all = ours.has(0x4BBA611F);
    for (uint32_t i = 0; i < 40; ++i) all = all && ours.has(0x1000 + i);
    check("from several threads", all && !ours.has(0x1028));
    for (uint32_t i = 0; i < unlock::kMost - 41; ++i) ours.add(0x2000 + i);
    check("full: refused, and no other item gets in", !ours.add(0x3000) && !ours.has(0x3000) && !ours.has(0x31CD4FAF));
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary | std::ios::ate);
    const auto size = static_cast<size_t>(f.tellg());
    std::vector<uint8_t> head(4096);
    f.seekg(0); f.read(reinterpret_cast<char*>(head.data()), 4096);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(head.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(head.data())->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    bool found = false;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE) || section->SizeOfRawData < 1u << 20 || section->PointerToRawData + size_t{section->SizeOfRawData} > size)
            continue;
        std::vector<uint8_t> code(section->SizeOfRawData);
        f.seekg(section->PointerToRawData); f.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(code.size()));
        const auto* got = unlock::recognize(code);
        if (!got) continue;
        found = true;
        const auto rva = static_cast<uint32_t>(got - code.data() + section->VirtualAddress);
        std::printf("  question at %08X\n", rva);
        check("the game's own place, the one VISE 0.9.9 names too", rva == 0x02EC3CA0);
        const_cast<uint8_t*>(got)[8] ^= 1;
        check("other code: not recognized", !unlock::recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
