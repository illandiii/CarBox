// Finds the car list in the game file on disk and tries the exchange on a small stand-in.
#include "item.hpp"
#include <cstdio>
#include <fstream>
#include <string>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

int main(int argc, char** argv)
{
    using item::Result;
    constexpr uint32_t kCar = 0x21832FA0, kOld = 0x6F433A91, kNew = 0x12345678;
    // Three cars. Two of them share an item, as the donor and the added car do.
    std::vector<uint8_t> pool(0x400, 0xA5), records(0x300, 0x5A);
    uint32_t places[3]{0x40, 0x80, 0xC0}, cars[3]{0x11111111, kCar, 0x99999999}, items[3]{kOld, kOld, 0x77};
    auto set = [](uint8_t* p, auto v) { std::memcpy(p, &v, sizeof v); };
    for (int i = 0; i < 3; ++i) {
        uint8_t *entry = pool.data() + places[i], *record = records.data() + i * 0x100;
        set(entry + 0x10, record); entry[0x19] = 1; set(entry + 0x20, cars[i]);
        set(record + 0x14, items[i]);
    }
    uint8_t list[0x30]{};
    set(list + 0x14, 3u); set(list + 0x18, static_cast<const uint8_t*>(reinterpret_cast<uint8_t*>(places)));
    const uint8_t* list_at = nullptr; uint8_t* base = pool.data();
    const item::Shop s{&list_at, &base};
    const auto pool_was = pool; auto want = records;
    check("nothing loaded yet: waits", item::put(s, kCar, kOld, kNew) == Result::absent);
    list_at = list;
    check("a car the shops do not know", item::put(s, 0x5555, kOld, kNew) == Result::absent && records == want);
    check("the car has another item than expected: left alone", item::put(s, kCar, 0x1234, kNew) == Result::other && records == want);
    check("no item given: left alone", item::put(s, kCar, kOld, 0) == Result::absent && records == want);
    set(want.data() + 0x114, kNew);
    check("its own item, and nothing else changes, not the donor either", item::put(s, kCar, kOld, kNew) == Result::done && records == want && pool == pool_was);
    check("asked again", item::put(s, kCar, kOld, kNew) == Result::same && records == want);
    set(want.data() + 0x114, kOld);
    check("and back", item::put(s, kCar, kNew, kOld) == Result::done && records == want);
    pool[0x80 + 0x19] = 0;
    check("an entry that is not in use", item::put(s, kCar, kOld, kNew) == Result::absent && records == want);
    pool[0x80 + 0x19] = 1; set(pool.data() + 0x90, uint64_t{0x10});
    check("a bad address ends it without a crash", item::put(s, kCar, kOld, kNew) == Result::fault);
    set(pool.data() + 0x90, uint64_t{0});
    check("no record", item::put(s, kCar, kOld, kNew) == Result::absent);
    set(list + 0x14, 0xFFFFFFFFu);
    check("an impossible number of cars", item::put(s, kCar, kOld, kNew) == Result::absent);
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
        const auto got = item::recognize(code);
        if (!got) continue;
        found = true;
        auto rva = [&](const void* p) { return static_cast<uint32_t>(static_cast<const uint8_t*>(p) - code.data() + section->VirtualAddress); };
        std::printf("  car list %08X, base %08X\n", rva(got->list), rva(got->base));
        check("the game's own places", rva(got->list) == 0x0A922F20 && rva(got->base) == 0x0AB83EC0);
        auto* at = const_cast<uint8_t*>(item::Shape(item::kNative).only(code));
        at[2] ^= 1;
        check("other code: not recognized", !item::recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
