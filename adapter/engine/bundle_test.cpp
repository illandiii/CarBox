// Finds the search for a car's parts in the game file on disk and copies a list in a stand-in.
#include "bundle.hpp"
#include <cstdio>
#include <fstream>
#include <vector>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }
static int asked = 0, refuse = 0;
static std::vector<std::vector<uint8_t>> given;
static void* __fastcall alloc(uint64_t align, uint64_t size)
{
    if (align != 16 || ++asked == refuse)
        return nullptr;
    given.emplace_back(size + 16, uint8_t{0xEE});
    auto* p = given.back().data();
    return p + (16 - reinterpret_cast<uintptr_t>(p) % 16) % 16;
}
static bool ours(const void* p)
{
    for (const auto& g : given)
        if (p >= g.data() && p < g.data() + g.size())
            return true;
    return false;
}

int main(int argc, char** argv)
{
    using namespace bundle;
    constexpr uint32_t kDonor = 0x6F433A91, kNew = 0x4BBA611F;
    // Three parts of the Phoenix, as the game showed them. The last is the only one with a variant.
    Part parts[3]{{0x00FFC008, 0xFA3098AD, 0, 1, {}}, {0x03E73E03, 0x6168F532, 0, 1, {}}, {0x70A19CB3, 0x23C538BE, 0x37055C7C, 1, {}}};
    Thing car{.item = kDonor, .amount = 1, .most = 1, .count = 3, .cap = 5, .parts = parts}, small{.item = 5, .amount = 1, .most = 1};
    uint32_t kind = 0xE4DF46D5;
    auto row = [&](uint32_t item, Thing* t) { return Row{.item = item, .id = item, .things = t, .count = 1, .cap = 2, .kinds = &kind, .kindCount = 1, .kindCap = 4}; };
    Row rows[3]{row(5, &small), row(kDonor, &car), row(0xFFFFFFF0, &small)};
    Table table{.rows = rows, .count = 3, .cap = 3};
    uint8_t* at = nullptr;
    const fees::Shop s{&at, alloc};
    check("nothing loaded yet: waits", equip(s, kNew, kDonor) == Result::absent && !asked);
    at = reinterpret_cast<uint8_t*>(&table);
    const auto was = std::vector<uint8_t>(reinterpret_cast<uint8_t*>(rows), reinterpret_cast<uint8_t*>(rows + 3));
    check("no such car", equip(s, kNew, 0x12121212) == Result::absent && equip(s, kNew, 0) == Result::absent && equip(s, 0, kDonor) == Result::absent && !asked);
    check("an item with a list of its own is left alone", equip(s, 5, kDonor) == Result::same && !asked);
    check("a list without parts is no car", equip(s, kNew, 5) == Result::odd && !asked && table.count == 3);
    for (int n = 1; n <= 4; ++n) {
        asked = 0; refuse = n;
        check("no memory: the table stays as it is", equip(s, kNew, kDonor) == Result::odd && table.rows == rows && table.count == 3);
    }
    asked = refuse = 0;
    check("copied", equip(s, kNew, kDonor) == Result::done && table.count == 4 && table.cap == 4 && table.rows != rows && ours(table.rows));
    check("the old table is untouched", std::memcmp(was.data(), rows, was.size()) == 0 && car.item == kDonor && car.cap == 5);
    bool sorted = true;
    for (int i = 1; i < table.count; ++i) sorted &= table.rows[i - 1].item < table.rows[i].item;
    check("still sorted, nothing lost", sorted && std::memcmp(&table.rows[2], &rows[1], sizeof(Row)) == 0 && table.rows[0].item == 5 && table.rows[3].item == 0xFFFFFFF0);
    const Row& r = table.rows[1];
    check("the car's own item in it", r.item == kNew && r.id == kNew && r.count == 1 && r.cap == 1 && r.things->item == kNew && r.things->amount == 1 && r.things->most == 1);
    check("with all parts", r.things->count == 3 && r.things->cap == 3 && std::memcmp(r.things->parts, parts, sizeof parts) == 0 && r.kindCount == 1 && r.kindCap == 1 && *r.kinds == kind);
    check("every piece in memory of its own", ours(r.things) && ours(r.things->parts) && ours(r.kinds) && r.things->parts != parts);
    check("asked again", equip(s, kNew, kDonor) == Result::same && table.count == 4);
    check("at both ends", equip(s, 1, kDonor) == Result::done && table.rows[0].item == 1 && equip(s, 0xFFFFFFFF, kDonor) == Result::done && table.rows[table.count - 1].item == 0xFFFFFFFF);
    const auto count = table.count;
    parts[1].more[0] = 0x1234;
    check("a part that points somewhere: left alone", equip(s, 0x33333333, kDonor) == Result::odd && table.count == count);
    parts[1].more[0] = 0; car.count = 99999;
    check("an impossible number: left alone", equip(s, 0x33333333, kDonor) == Result::odd && table.count == count);
    car.count = 3; car.parts = reinterpret_cast<Part*>(uint64_t{0x10});
    check("a bad address ends it without a crash", equip(s, 0x33333333, kDonor) == Result::fault && table.count == count);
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
        if (!recognize(code)) continue;
        found = true;
        const auto* got = Shape(kSearch).only(code);
        const auto rva = static_cast<uint32_t>(got - code.data() + section->VirtualAddress);
        std::printf("  search at %08X\n", rva);
        check("the game's own place", rva == 0x033397F0);
        const_cast<uint8_t*>(got)[48] ^= 1;
        check("other sizes: not recognized", !recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
