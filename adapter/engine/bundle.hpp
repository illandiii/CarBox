// What belongs to a car that is bought: the car itself and the parts it leaves the works
// with, each with its place. Before Pay 'n' Spray registers a car it asks whether there is
// such a list. An added car's item had none, so the button did nothing at all.
// This gives it the list of the car it was built on, with the car's own item in it. It is
// done the way fees.hpp does it: in memory only, every piece in the game's own memory, and
// an item that already has a list is never touched. Both lists lie in the same table.
#pragma once
#include "fees.hpp"

namespace bundle {

using fees::made;
using fees::Result;
using voice::Bytes;
using voice::Shape;

// The search for the list by its item. It holds every place and size used below.
inline constexpr std::string_view kSearch =
    "56 48 85 C9 74 59 44 0F B7 41 20 4D 85 C0 74 4F 48 8B 49 18 4D 89 C1 48 89 C8 4D 89 CA 49 D1 EA 4D 89 D3 4C 89 D6 "
    "49 C1 E3 06 48 F7 D6 4E 8D 5C 18 40 4C 01 CE 41 39 53 C0 49 0F 43 F2 49 0F 42 C3 49 89 F1 48 85 F6 7F D1 41 C1 E0 "
    "06 4C 01 C1 48 39 C8 74 0A 39 10 75 06 48 83 C0 08 EB 02 31 C0 5E C3";

inline bool recognize(Bytes code)
{
    return Shape(kSearch).only(code) != nullptr;
}

struct Part {
    uint32_t item, place, variant, amount; // variant: a name, only one part of each car has it
    uint64_t more[2];
};
struct Thing {
    uint32_t item;
    uint16_t amount, most;
    uint64_t pad;
    uint32_t count, cap;
    Part* parts;
    uint64_t more[2];
};
struct Row {
    uint32_t item, pad;
    uint32_t id, pad2;
    uint64_t more[2];
    Thing* things;
    uint16_t count, cap;
    uint32_t gap;
    uint32_t* kinds;
    uint16_t kindCount, kindCap;
    uint32_t gap2;
};
struct Table {
    uint8_t head[0x18];
    Row* rows;
    uint16_t count, cap;
    uint32_t gap;
};
static_assert(sizeof(Part) == 0x20 && sizeof(Thing) == 0x30 && offsetof(Thing, parts) == 0x18);
static_assert(sizeof(Row) == 0x40 && offsetof(Row, things) == 0x20 && offsetof(Row, kinds) == 0x30);
static_assert(offsetof(Table, rows) == 0x18 && offsetof(Table, count) == 0x20);

inline constexpr uint32_t kMost = 1024; // parts of one car, the largest stock list has fewer than 200

// Only a car's list as it is known: one car, its parts, and nothing that points anywhere else.
inline bool plain(const Row& r, uint32_t item)
{
    if (r.id != item || r.pad || r.pad2 || r.more[0] || r.more[1] || r.count != 1 || !r.things || r.kindCount > 16 || (r.kindCount && !r.kinds))
        return false;
    const Thing& t = *r.things;
    if (t.item != item || t.pad || t.more[0] || t.more[1] || !t.count || t.count > kMost || !t.parts)
        return false;
    for (uint32_t i = 0; i < t.count; ++i)
        if (!t.parts[i].item || t.parts[i].more[0] || t.parts[i].more[1])
            return false;
    return true;
}

inline Result make(const fees::Shop& s, const Row& is, uint32_t item, uint32_t from, Row& row)
{
    if (!plain(is, from))
        return Result::odd;
    row = is;
    row.item = row.id = item;
    row.cap = row.count;
    row.kindCap = row.kindCount;
    row.things = made<Thing>(s, 1);
    row.kinds = is.kindCount ? made<uint32_t>(s, is.kindCount) : nullptr;
    auto* parts = made<Part>(s, is.things->count);
    if (!row.things || (is.kindCount && !row.kinds) || !parts)
        return Result::odd;
    *row.things = *is.things;
    row.things->item = item;
    row.things->cap = is.things->count;
    row.things->parts = parts;
    std::memcpy(parts, is.things->parts, is.things->count * sizeof(Part));
    if (is.kindCount)
        std::memcpy(row.kinds, is.kinds, is.kindCount * sizeof(uint32_t));
    return Result::done;
}

// For many cars at once, as in fees.hpp.
inline void equip(const fees::Shop& s, const fees::Pair* cars, uint32_t n, Row* room, Result* out) noexcept
{
    for (uint32_t i = 0; i < n; ++i)
        out[i] = Result::absent;
    __try {
        auto* table = reinterpret_cast<Table*>(*s.table);
        if (!table || !table->rows || !table->count)
            return;
        uint32_t waiting = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto [item, from] = cars[i];
            if (!item || !from || item == from)
                continue;
            if (batch::find(table->rows, table->count, item))
                out[i] = Result::same;
            else if (const auto* donor = batch::find(table->rows, table->count, from); donor && !batch::waits(room, waiting, item)) {
                out[i] = make(s, *donor, item, from, room[waiting]);
                waiting += out[i] == Result::done;
            }
        }
        if (!batch::put(s.alloc, table->rows, table->count, table->cap, room, waiting, [&] { return reinterpret_cast<Table*>(*s.table) == table; }))
            for (uint32_t i = 0; i < n; ++i)
                if (out[i] == Result::done)
                    out[i] = Result::odd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        for (uint32_t i = 0; i < n; ++i)
            out[i] = Result::fault;
    }
}

inline Result equip(const fees::Shop& s, uint32_t item, uint32_t from) noexcept
{
    const fees::Pair one{item, from};
    Row room;
    Result out;
    equip(s, &one, 1, &room, &out);
    return out;
}

} // namespace bundle
