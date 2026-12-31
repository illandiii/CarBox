// Finds the pick of a car's sounds in the game file on disk, and tries the name on made-up cars.
#include "card.hpp"
#include <cstdio>
#include <fstream>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

int main(int argc, char** argv)
{
    card::Game g{nullptr, 0xB0, 0x20, 0x244, 0x62C};
    std::vector<uint8_t> sound(0x800, 0), vehicle(0x200, 0), record(0x400, 0);
    const auto put = [](std::vector<uint8_t>& in, size_t at, auto v) { std::memcpy(in.data() + at, &v, sizeof v); };
    const auto use = [&] { return voice::peek<uint32_t>(sound.data(), 0x62C); };
    check("no sound object", !card::prepare(g, nullptr));
    check("no vehicle yet", !card::prepare(g, sound.data()) && !use());
    put(sound, 0xB0, vehicle.data());
    check("no record yet", !card::prepare(g, sound.data()) && !use());
    put(vehicle, 0x20, record.data());
    const auto before = sound;
    check("a car of the game: untouched", !card::prepare(g, sound.data()) && sound == before);
    put(record, 0x244, 0x1044926Fu);
    check("ours: its voice is the name to use", card::prepare(g, sound.data()) && use() == 0x1044926F);
    auto after = before;
    put(after, 0x62C, 0x1044926Fu);
    check("and nothing else is written", sound == after);
    put(sound, 0x62C, 0x3E3D1F59u);
    check("a name the game wants stays", !card::prepare(g, sound.data()) && use() == 0x3E3D1F59);
    put(sound, 0xB0, uint64_t{0x10});
    put(sound, 0x62C, 0u);
    check("a pointer that leads nowhere: no harm", !card::prepare(g, sound.data()) && !use());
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
        const auto got = card::recognize(code);
        if (!got) continue;
        found = true;
        const auto rva = static_cast<uint32_t>(got->pick - code.data() + section->VirtualAddress);
        std::printf("  pick at %08X, vehicle +%X, record +%X, voice +%X, name to use +%X\n", rva, got->vehicle, got->record, got->voice, got->use);
        check("the place read in the running game", rva == 0x00DEF290 && got->vehicle == 0xB0 && got->record == 0x20 && got->voice == 0x244 && got->use == 0x62C);
        const_cast<uint8_t*>(got->pick)[13] ^= 1;
        check("other code: not recognized", !card::recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
