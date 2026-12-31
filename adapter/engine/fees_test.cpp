// Finds the list of fees in the game file on disk and copies fees in a small stand-in.
#include "fees.hpp"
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

static bool equalShops(const fees::Table& t, const fees::Row* rows) { return t.resale.rows == rows && t.resale.count == 1; }

int main(int argc, char** argv)
{
    using namespace fees;
    constexpr uint32_t kDonor = 0x6F433A91, kNew = 0x4BBA611F, kCash = 0x7C407083;
    // The two fees of the Phoenix, as the game showed them, and one with a condition.
    Coin store{kCash, 47500}, call{kCash, 11900}, two[2]{{kCash, 5}, {0x99, 6}};
    uint64_t lock = 0x1234567890;
    Fee both[2]{{.id = 0xC96FEC6B, .pad = 1, .more = 2, .coins = &store, .count = 1, .cap = 4}, {.id = 0xF84593A4, .coins = &call, .count = 1, .cap = 1}};
    Fee odd[1]{{.id = 7, .coins = two, .count = 2, .cap = 2, .locks = &lock, .lockCount = 1, .lockCap = 3}};
    const int kind = 0;
    Row rows[4]{{.item = 5, .kind = &kind, .id = 5, .fees = odd, .count = 1, .cap = 1}, {.item = 0x11111111, .kind = &kind, .id = 0x11111111, .fees = both, .count = 1, .cap = 1},
                {.item = kDonor, .kind = &kind, .id = kDonor, .fees = both, .count = 2, .cap = 2}, {.item = 0xFFFFFFF0}};
    Row shop[1]{{.item = kDonor, .kind = &kind, .id = kDonor, .fees = both, .count = 1, .cap = 1}};
    Table whole{.fees = {rows, 4, 4}, .resale = {shop, 1, 1}};
    List& table = whole.fees;
    uint8_t* at = nullptr;
    const Shop s{&at, alloc};
    check("nothing loaded yet: waits", copy(s, kNew, kDonor) == Result::absent && !asked);
    at = reinterpret_cast<uint8_t*>(&whole);
    const auto was = std::vector<uint8_t>(reinterpret_cast<uint8_t*>(rows), reinterpret_cast<uint8_t*>(rows + 4));
    check("a donor without fees", copy(s, kNew, 0x12121212) == Result::absent && copy(s, kNew, 0) == Result::absent && copy(s, 0, kDonor) == Result::absent && table.count == 4 && !asked);
    check("an item with fees of its own is left alone", copy(s, 5, kDonor) == Result::same && !asked);
    for (int n = 1; n <= 4; ++n) {
        asked = 0;
        refuse = n;
        check("no memory: the list stays as it is", copy(s, kNew, kDonor) == Result::odd && table.rows == rows && table.count == 4);
    }
    asked = refuse = 0;
    check("copied", copy(s, kNew, kDonor) == Result::done && table.count == 5 && table.cap == 5 && table.rows != rows && ours(table.rows));
    check("the old list is untouched", std::memcmp(was.data(), rows, was.size()) == 0);
    bool sorted = true;
    for (int i = 1; i < table.count; ++i) sorted &= table.rows[i - 1].item < table.rows[i].item;
    check("still sorted, nothing lost", sorted && table.rows[0].item == 5 && table.rows[1].item == 0x11111111 && table.rows[4].item == 0xFFFFFFF0 && std::memcmp(&table.rows[3], &rows[2], sizeof(Row)) == 0);
    const Row& r = table.rows[2];
    check("both fees with their amounts", r.item == kNew && r.count == 2 && r.cap == 2 && r.kind == &kind && r.id == kNew && r.fees[0].id == 0xC96FEC6B && r.fees[0].more == 2 && r.fees[0].coins->amount == 47500 &&
          r.fees[1].id == 0xF84593A4 && r.fees[1].coins->amount == 11900 && r.fees[1].coins->currency == kCash);
    check("every piece in memory of its own", ours(r.fees) && ours(r.fees[0].coins) && ours(r.fees[1].coins) && r.fees[0].coins != &store && r.fees[0].cap == 1 && !r.fees[0].locks);
    check("asked again", copy(s, kNew, kDonor) == Result::same && table.count == 5);
    check("conditions come along", copy(s, 0x22222222, 5) == Result::done && table.rows[2].item == 0x22222222 && table.rows[2].fees->count == 2 && table.rows[2].fees->coins[1].amount == 6 &&
          table.rows[2].fees->lockCount == 1 && table.rows[2].fees->lockCap == 1 && *table.rows[2].fees->locks == lock && table.rows[2].fees->locks != &lock);
    check("what shops pay is a list of its own", equalShops(whole, shop));
    check("and is copied the same way", copy(s, kNew, kDonor, &Table::resale) == Result::done && whole.resale.count == 2 && whole.resale.rows[0].item == kNew && whole.resale.rows[0].id == kNew &&
          whole.resale.rows[0].kind == &kind && ours(whole.resale.rows[0].fees) && whole.resale.rows[0].fees->coins->amount == 47500 && whole.resale.rows[1].item == kDonor && table.count == 6);
    check("only once", copy(s, kNew, kDonor, &Table::resale) == Result::same && whole.resale.count == 2);
    check("at both ends", copy(s, 1, kDonor) == Result::done && table.rows[0].item == 1 && copy(s, 0xFFFFFFFF, kDonor) == Result::done && table.rows[table.count - 1].item == 0xFFFFFFFF && table.count == 8);
    table.rows[0].id = 77;
    check("a row that names another item: left alone", copy(s, 0x33333333, 1) == Result::odd && table.count == 8);
    odd[0].count = 9999;
    check("an impossible number: left alone", copy(s, 0x33333333, 5) == Result::odd && table.count == 8);
    odd[0].count = 2;
    odd[0].coins = reinterpret_cast<Coin*>(uint64_t{0x10});
    check("a bad address ends it without a crash", copy(s, 0x33333333, 5) == Result::fault && table.count == 8);
    if (argc < 2) return 2;
    // The game file, laid out as Windows loads it. Its code is only read, never run.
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
        const auto got = recognize(code);
        if (!got) continue;
        found = true;
        auto rva = [&](const void* p) { return static_cast<uint32_t>(static_cast<const uint8_t*>(p) - code.data() + section->VirtualAddress); };
        std::printf("  fees %08X, memory %08X\n", rva(got->table), rva(reinterpret_cast<const void*>(got->alloc)));
        check("the second list lies in the same table", got->resale);
        check("the game's own places", rva(got->table) == 0x0ABB9AA8 && rva(reinterpret_cast<const void*>(got->alloc)) == 0x04D9C140);
        auto* body = const_cast<uint8_t*>(voice::Shape(kSearch).only(code));
        body[0x20] ^= 1;
        check("other code: not recognized", !recognize(code));
        body[0x20] ^= 1;
        code[0x4D9C140 - section->VirtualAddress] ^= 1;
        check("other memory function: not recognized", !recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
