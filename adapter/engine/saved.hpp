// Cars kept in a save. While a save is read, the game looks up the item of each thing in it,
// and leaves out without a word what it does not know. The items of added cars are made by
// their scripts, which only start later, so a registered car was gone after the next start,
// and the money with it. VISE has a list for this (vise_item_preload.txt), but it listens one
// step too late: at the loader, which the game no longer reaches for an item it left out.
// So the items are announced to that loader right before the save's things are gone through.
// The slip that is handed in names a parent that no list has, so the loader puts it back at
// once. All that remains of it is that VISE has seen the item and has made it.
#pragma once
#include "voice.hpp"
#include <atomic>
#include <charconv>

namespace saved {

using voice::Bytes;
using voice::follow;
using voice::Shape;

// Goes through the things of a save: the whole start, down to the read of their number.
inline constexpr std::string_view kRestore =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC F8 00 00 00 8B 51 08 83 FA FF 0F 84 ?? ?? ?? ?? 48 89 CE 48 8B 0D ?? ?? ?? ?? "
    "E8 ?? ?? ?? ?? 48 89 C7 0F B7 86 90 03 00 00 85 C0";
inline constexpr size_t kStart = 12;
// The loader, from its seventh byte on: the first six are VISE's once it listens there.
inline constexpr std::string_view kLoad =
    "41 54 56 57 55 53 48 83 EC 68 49 8B 01 48 89 CF 49 8B 49 08 49 89 D5 4D 89 C6 4C 89 CE 48 85 C0 0F 95 C2 48 85 C9 "
    "41 0F 95 C0 41 20 D0 41 80 F8 01 75 45 4C 8B 46 10 48 8B 56 18 48 31 D1 4C 31 C0 48 09 C8 74 32 4D 85 C0 0F 94 C0 "
    "48 85 D2 0F 94 C1 08 C1 75 22 8B 4F 60 48 8B 57 68 4C 8D 46 10 E8 ?? ?? ?? ?? 48 89 C3 48 85 C0 75 46 48 89 F1 B2 07 "
    "E9 ?? ?? ?? ?? 8B 56 38 48 8B 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 85 C0";
inline constexpr size_t kMoved = 6; // of the loader's start, not part of the shape

using Restore = void (*)(void* things);
using Load = uint64_t (*)(void* owner, void*, void*, void* slip);
using Look = uint8_t* (*)(void* items, uint32_t item); // an item's record, VISE's for an added one

struct Game {
    const uint8_t* restore{};
    Load load{};
    Look look{};
    void* const* items{};
};

inline std::optional<Game> recognize(Bytes code)
{
    const auto *restore = Shape(kRestore).only(code), *load = Shape(kLoad).only(code);
    if (!restore || !load || load < code.data() + kMoved)
        return {};
    // "mov rcx,[items]; call look" at the end of the shape
    const auto *end = load + Shape(kLoad).want.size(), *look = follow(end - 8);
    if (look < code.data() || look >= code.data() + code.size())
        return {};
    return Game{restore, reinterpret_cast<Load>(const_cast<uint8_t*>(load - kMoved)), reinterpret_cast<Look>(const_cast<uint8_t*>(look)),
                reinterpret_cast<void* const*>(follow(end - 15, 3))};
}

struct Slip {
    uint64_t self[2], parent[2]; // two names, not the same, and none of them in any list
    uint8_t none[0x18];
    uint32_t item;
    uint8_t rest[0x44];
};
static_assert(offsetof(Slip, parent) == 0x10 && offsetof(Slip, item) == 0x38 && sizeof(Slip) == 0x80);

// True when the game handed the slip back the way it does for a parent it cannot find.
inline bool announce(Load load, uint32_t item) noexcept
{
    alignas(32) uint8_t nobody[0x100]{}; // an owner without anything
    alignas(32) Slip slip{};
    slip.self[0] = slip.self[1] = 0x43617242'6F780001ull;
    slip.parent[0] = slip.parent[1] = 0x43617242'6F780002ull;
    slip.item = item;
    __try {
        return load && item && load(nobody, nullptr, nullptr, &slip) == 0 && reinterpret_cast<uint8_t*>(&slip)[0x58] == 7;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The record says which car an item is, by the car's number in shops. A copy still says the
// car it was copied from, so Scooter Bros named a parked car after that one. True when the
// record is there and says the right car.
inline constexpr size_t kSelf = 8, kKit = 0x28;
inline bool belongs(const Game& g, uint32_t item, uint32_t kit) noexcept
{
    __try {
        if (!g.look || !g.items || !*g.items || !item || !kit)
            return false;
        auto* record = g.look(*g.items, item);
        if (!record || *reinterpret_cast<uint32_t*>(record + kSelf) != item)
            return false;
        auto& car = *reinterpret_cast<uint32_t*>(record + kKit);
        if (car != kit)
            car = kit;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// One car: its item, whose fees it asks for, whose parts it is bought with, its number in shops, and
// whose card it has in a menu.
struct Car {
    uint32_t item, from, parts, kit, like;
};

// "ITEM FEES PARTS KIT CARD", eight hex digits each, one car to a line. Without the last: as for the
// fees. Anything else is a remark.
inline constexpr size_t kMost = 256;
inline std::vector<Car> read(std::string_view text)
{
    std::vector<Car> cars;
    while (!text.empty() && cars.size() < kMost) {
        const auto end = text.find('\n');
        auto line = text.substr(0, end);
        text = end == text.npos ? std::string_view{} : text.substr(end + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        uint32_t v[5]{};
        const int n = line.size() == 44 ? 5 : 4;
        bool good = line.size() == size_t{35} + (n - 4) * 9;
        for (int i = 1; good && i < n; ++i)
            good = line[i * 9 - 1] == ' ';
        for (int i = 0; good && i < n; ++i) {
            const char* p = line.data() + i * 9;
            good = std::from_chars(p, p + 8, v[i], 16).ptr == p + 8 && v[i];
        }
        if (good)
            cars.push_back({v[0], v[1], v[2], v[3], n == 5 ? v[4] : v[1]});
    }
    return cars;
}

} // namespace saved
