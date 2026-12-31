// Many cars at once into lists like the game's: cards with names, colours, fees, resale and parts.
#include "shelf.hpp"
#include "bundle.hpp"
#include "saved.hpp"
#include <cstdio>
#include <fstream>
#include <vector>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }
static int asked = 0, refuse = 0, large = 0;
static std::vector<std::vector<uint8_t>> given;
static void* __fastcall alloc(uint64_t align, uint64_t size)
{
    if (align != 16 || ++asked == refuse)
        return nullptr;
    large += size > 4096;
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
template <class Row> static bool sorted(const Row* rows, uint32_t n)
{
    for (uint32_t i = 1; i < n; ++i)
        if (batch::key(rows[i - 1]) >= batch::key(rows[i]))
            return false;
    return true;
}

int main(int argc, char** argv)
{
    using namespace shelf;
    constexpr uint32_t kDonor = 0x31CD4FAF, kN = 90;
    check("the number VISE gives a name", name(0x4BBA611F) == joaat("vise_item_4bba611f") && joaat("LABEL_TYPE_LABEL") == 0x73186832);
    uint32_t own[1]{0xAAAA}, second[2]{0xBBBB, 0xCCCC}, kind[2]{7, 8};
    Label labels[3]{{kName, 0, own, 1, 4}, {kOtherName, 0, second, 2, 2}, {0x1234, 0, kind, 2, 2}};
    uint8_t pieces[2 * kPiece];
    for (size_t i = 0; i < sizeof pieces; ++i) pieces[i] = static_cast<uint8_t>(i);
    std::vector<Entry> stock(600);
    std::vector<Tint> tint(300);
    for (uint32_t i = 0; i < stock.size(); ++i) stock[i] = {.item = 100 + i * 0x6D0000, .id = 100 + i * 0x6D0000, .labels = labels, .labelCount = 3, .labelCap = 3};
    for (uint32_t i = 0; i < tint.size(); ++i) tint[i] = {200 + i * 0xD00000, {i, i}};
    auto into = [](auto& list, auto row) { list.insert(list.begin() + batch::place(list.data(), static_cast<uint32_t>(list.size()), row.item), row); };
    into(stock, Entry{.item = kDonor, .id = kDonor, .labels = labels, .labelCount = 3, .labelCap = 5, .pieces = pieces, .pieceCount = 2, .pieceCap = 6});
    into(tint, Tint{kDonor, {0x55, 0x66}});
    const auto was = stock;
    Items items{};
    items.entries = stock.data(); items.count = items.cap = static_cast<uint16_t>(stock.size());
    items.tints = tint.data(); items.tintCount = items.tintCap = static_cast<uint16_t>(tint.size());
    void* at = nullptr;
    std::vector<Pair> cars;
    for (uint32_t i = 0; i < kN; ++i) cars.push_back({0xF0000001u * (i + 1) ^ 0x5A5A5A5A, kDonor});
    std::vector<Entry> room(kN);
    std::vector<Tint> tints(kN);
    std::vector<Result> out(kN);
    auto run = [&] { put(&at, alloc, cars.data(), static_cast<uint32_t>(cars.size()), room.data(), tints.data(), out.data()); };
    auto all = [&](Result r) { for (auto o : out) if (o != r) return false; return true; };
    run();
    check("nothing loaded yet: waits", all(Result::absent) && !asked);
    at = &items;
    for (int n : {1, 2, 5, 6, static_cast<int>(kN) * 5 + 1}) {
        asked = 0; refuse = n; run();
        check("no memory: the list is whole", sorted(items.entries, items.count) && (items.entries == stock.data() || items.count > stock.size()) && out[0] != Result::fault);
        items.entries = stock.data(); items.count = items.cap = static_cast<uint16_t>(stock.size());
        items.tints = tint.data(); items.tintCount = items.tintCap = static_cast<uint16_t>(tint.size());
    }
    asked = refuse = large = 0; given.clear();
    run();
    check("90 cars, one copy of each list", all(Result::done) && large == 2 && items.count == stock.size() + kN && items.cap == items.count && items.tintCount == tint.size() + kN);
    check("sorted", sorted(items.entries, items.count) && sorted(items.tints, items.tintCount));
    bool kept = true, right = true;
    for (const auto& e : was) { const auto* f = batch::find(items.entries, items.count, e.item); kept &= f && !std::memcmp(f, &e, sizeof e); }
    for (const auto& c : cars) {
        const auto* e = batch::find(items.entries, items.count, c.item);
        const auto* t = batch::find(items.tints, items.tintCount, c.item);
        right &= e && t && t->what[0] == 0x55 && t->what[1] == 0x66 && e->id == c.item && e->labelCount == 3 && e->labelCap == 3 && ours(e->labels) && e->pieceCount == 2 && e->pieceCap == 2 &&
                 ours(e->pieces) && !std::memcmp(e->pieces, pieces, sizeof pieces) && e->labels[0].count == 1 && *e->labels[0].texts == name(c.item) && e->labels[1].count == 1 &&
                 *e->labels[1].texts == name(c.item) && e->labels[2].count == 2 && e->labels[2].texts[1] == 8 && ours(e->labels[2].texts) && ours(e->labels[0].texts);
    }
    check("nothing of the game's changed", kept && !std::memcmp(was.data(), stock.data(), was.size() * sizeof(Entry)) && own[0] == 0xAAAA && second[0] == 0xBBBB);
    check("each with its own number, name and pieces", right);
    asked = 0; run();
    check("again: nothing to do, no memory asked", all(Result::same) && !asked);
    auto* mine = const_cast<Entry*>(batch::find(items.entries, items.count, cars[5].item));
    *mine->labels[0].texts = 0x999; run();
    check("a name that is not ours is put right", *mine->labels[0].texts == name(cars[5].item) && !asked && all(Result::same));
    Label* const keep = mine->labels; mine->labels = labels; run();
    check("labels shared with the other car: not written to", out[5] == Result::odd && own[0] == 0xAAAA); mine->labels = keep;
    cars.assign({{1, kDonor}, {0xFFFFFFFF, kDonor}, {1, kDonor}, {2, 0x77}, {0, kDonor}, {kDonor, kDonor}});
    const auto before = items.count; run();
    check("at both ends, and one number once", items.count == before + 2 && items.entries[0].item == 1 && items.entries[items.count - 1].item == 0xFFFFFFFF && sorted(items.entries, items.count) &&
          out[2] == Result::absent && out[3] == Result::absent && out[4] == Result::absent && out[5] == Result::absent);
    labels[0].type = 0x4321; cars.assign({{3, kDonor}}); run();
    check("a card without a name: left alone", out[0] == Result::odd && items.count == before + 2); labels[0].type = kName;
    labels[2].texts = nullptr; run();
    check("a card that is not as known: left alone", out[0] == Result::odd && items.count == before + 2); labels[2].texts = reinterpret_cast<uint32_t*>(uint64_t{0x10}); run();
    check("a bad address ends it without a crash", out[0] == Result::fault && items.count == before + 2); labels[2].texts = kind;

    // Fees and parts.
    fees::Coin coin{1, 47500};
    fees::Fee fee{.id = 9, .coins = &coin, .count = 1, .cap = 1};
    const int functions = 0;
    std::vector<fees::Row> prices(400);
    for (uint32_t i = 0; i < prices.size(); ++i) prices[i] = {.item = 9 + i * 0xA00000, .kind = &functions, .id = 9 + i * 0xA00000, .fees = &fee, .count = 1, .cap = 1};
    bundle::Part part{5, 6, 0, 1, {}};
    bundle::Thing thing{.item = prices[7].item, .amount = 1, .most = 1, .count = 1, .cap = 1, .parts = &part};
    std::vector<bundle::Row> sets(300);
    for (uint32_t i = 0; i < sets.size(); ++i) sets[i] = {.item = 9 + i * 0xA00000, .id = 9 + i * 0xA00000, .things = &thing, .count = 1, .cap = 1};
    alignas(8) uint8_t table[0x100]{};
    auto* costs = reinterpret_cast<fees::Table*>(table);
    auto* parts = reinterpret_cast<bundle::Table*>(table);
    costs->fees = {prices.data(), 400, 400}; costs->resale = {prices.data(), 400, 400}; parts->rows = sets.data(); parts->count = parts->cap = 300;
    uint8_t* there = table;
    const fees::Shop s{&there, alloc, true};
    cars.clear();
    for (uint32_t i = 0; i < kN; ++i) cars.push_back({0xE0000003u * (i + 1) ^ 0x1234567, prices[7].item});
    std::vector<fees::Row> rows(kN);
    std::vector<bundle::Row> partRows(kN);
    large = 0;
    fees::copy(s, cars.data(), kN, &fees::Table::fees, rows.data(), out.data());
    check("fees of 90 cars, one copy", all(Result::done) && large == 1 && costs->fees.count == 490 && costs->resale.count == 400 && sorted(costs->fees.rows, 490));
    fees::copy(s, cars.data(), kN, &fees::Table::resale, rows.data(), out.data());
    check("what shops pay", all(Result::done) && large == 2 && costs->resale.count == 490 && sorted(costs->resale.rows, 490));
    bundle::equip(s, cars.data(), kN, partRows.data(), out.data());
    check("parts of 90 cars, one copy", all(Result::done) && large == 3 && parts->count == 390 && sorted(parts->rows, 390));
    bool same = true;
    for (const auto& c : cars) {
        const auto* f = batch::find(costs->fees.rows, costs->fees.count, c.item);
        const auto* p = batch::find(parts->rows, parts->count, c.item);
        same &= f && p && f->id == c.item && f->fees != &fee && f->fees->coins->amount == 47500 && p->things->item == c.item && p->things->parts->item == 5;
    }
    check("each with its own", same);
    asked = 0;
    fees::copy(s, cars.data(), kN, &fees::Table::fees, rows.data(), out.data());
    const bool once = all(Result::same);
    bundle::equip(s, cars.data(), kN, partRows.data(), out.data());
    check("again: nothing to do", once && all(Result::same) && !asked);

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
        check("the game's list of items, the one VISE works on", reinterpret_cast<const uint8_t*>(got->items) - code.data() + section->VirtualAddress == 0x0ABB75A0);
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
