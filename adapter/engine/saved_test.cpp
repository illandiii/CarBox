// Finds the two places a save's things go through in the game file, and tries the list of cars.
#include "saved.hpp"
#include <cstdio>
#include <fstream>
#include <string>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

static uint32_t seen = 0;
static bool same = false;
static uint64_t loader(void* owner, void*, void*, void* slip)
{
    const auto* s = static_cast<uint64_t*>(slip);
    seen = *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(slip) + 0x38);
    // What the game asks first: two names, both there, not the same, and an owner without a list.
    same = s[0] && s[1] && s[2] && s[3] && (s[0] != s[2] || s[1] != s[3]) && *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(owner) + 0x60) == 0;
    static_cast<uint8_t*>(slip)[0x58] = 7;
    return 0;
}
static uint64_t took_it(void*, void*, void*, void*) { return 1; }
static uint64_t other(void*, void*, void*, void* slip) { static_cast<uint8_t*>(slip)[0x58] = 8; return 0; }
static uint64_t breaks(void*, void*, void*, void*) { return *reinterpret_cast<volatile uint64_t*>(uintptr_t{8}); }

static uint32_t record[16]{0, 0, 0x988431AD, 1, 0, 0, 0, 0, 0, 0, 0xC26DB349};
static uint8_t* look(void* items, uint32_t item) { return items && item != 0x31CD4FAF ? reinterpret_cast<uint8_t*>(record) : nullptr; }

int main(int argc, char** argv)
{
    void *some = record, *none = nullptr;
    const saved::Game g{nullptr, nullptr, &look, &some};
    check("the record says our car", saved::belongs(g, 0x988431AD, 0xA120D7B8) && record[10] == 0xA120D7B8 && record[2] == 0x988431AD && record[11] == 0);
    check("again: nothing to do", saved::belongs(g, 0x988431AD, 0xA120D7B8));
    check("another item's record is left alone", !saved::belongs(g, 0x759CEA07, 0x096C79F9) && record[10] == 0xA120D7B8);
    check("no record, no list, no number", !saved::belongs(g, 0x31CD4FAF, 1) && !saved::belongs({nullptr, nullptr, &look, &none}, 0x988431AD, 1) && !saved::belongs(g, 0x988431AD, 0));
    check("announced and handed back", saved::announce(&loader, 0x988431AD) && seen == 0x988431AD && same);
    check("no item, no loader: nothing happens", !saved::announce(&loader, 0) && !saved::announce(nullptr, 1));
    check("any other answer is no yes", !saved::announce(&took_it, 1) && !saved::announce(&other, 1));
    check("a fault stays here", !saved::announce(&breaks, 1));
    const auto cars = saved::read("; the cars\r\n4BBA611F 6F433A91 6F433A91 21832FA0\r\n\r\n759CEA07 A2B0B1D7 F0ED4BFC 096C79F9\n00000000 A2B0B1D7 F0ED4BFC 096C79F9\n759CEA07 A2B0B1D7 F0ED4BFC\n759CEA0X A2B0B1D7 F0ED4BFC 096C79F9\n988431ad 30261540 6f433a91 a120d7b8");
    check("list of cars", cars.size() == 3 && cars[0].item == 0x4BBA611F && cars[1].from == 0xA2B0B1D7 && cars[1].parts == 0xF0ED4BFC && cars[2].item == 0x988431AD && cars[2].kit == 0xA120D7B8);
    check("empty list", saved::read("").empty() && saved::read("\n\n").empty());
    std::string many;
    for (int i = 0; i < 300; ++i) many += "988431AD 30261540 6F433A91 A120D7B8\n";
    check("not more than 256", saved::read(many).size() == 256);
    const auto five = saved::read("4BBA611F 6F433A91 6F433A91 21832FA0 31CD4FAF\n4BBA611F 6F433A91 6F433A91 21832FA0\n4BBA611F 6F433A91 6F433A91 21832FA0 31CD4FA\n4BBA611F 6F433A91 6F433A91 21832FA0x31CD4FAF\n");
    check("whose card it has", five.size() == 2 && five[0].like == 0x31CD4FAF && five[0].kit == 0x21832FA0 && five[1].like == 0x6F433A91);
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
        const auto got = saved::recognize(code);
        if (!got) continue;
        found = true;
        const auto rva = [&](const void* p) { return static_cast<uint32_t>(static_cast<const uint8_t*>(p) - code.data() + section->VirtualAddress); };
        const auto load = reinterpret_cast<uint8_t*>(got->load);
        std::printf("  save %08X, loader %08X\n", rva(got->restore), rva(load));
        check("the loader is the one VISE listens to", rva(load) == 0x00CEE290);
        check("the save's things", rva(got->restore) == 0x0288B410);
        check("the item's record, and the list it is in", rva(reinterpret_cast<const uint8_t*>(got->look)) == 0x00B1ED80 && rva(got->items) == 0x0ABB75A0);
        // VISE's jump over the first six bytes. They are not part of the shape.
        const uint8_t jump[6]{0xE9, 1, 2, 3, 4, 0x90};
        std::memcpy(load, jump, 6);
        const auto again = saved::recognize(code);
        check("still found once VISE listens there", again && reinterpret_cast<uint8_t*>(again->load) == load);
        const_cast<uint8_t*>(got->restore)[20] ^= 1;
        check("other code: not recognized", !saved::recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
