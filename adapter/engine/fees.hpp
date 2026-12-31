// What the game asks for an item: the fees for storing, registering and calling a car. The
// game keeps them in one sorted list. A new item has none, and VISE can only give it a
// single one, while a car has two. This copies all fees of one item to another, with every
// piece in the game's own memory, because the game gives that memory back by itself.
// It is done in memory only, and an item that already has fees is never touched.
// What a shop pays for an item is a second list of the same kind in the same table.
#pragma once
#include "batch.hpp"

namespace fees {

using voice::Bytes;
using voice::follow;
using voice::peek;
using voice::Shape;

struct Shop {
    using Alloc = void*(__fastcall*)(uint64_t align, uint64_t size);
    uint8_t* const* table{};
    Alloc alloc{};
    bool resale{}; // the second list is where it is expected
};

// The search for a fee by its item. It holds every place and size used below.
inline constexpr std::string_view kSearch =
    "56 57 53 85 D2 0F 88 CE 00 00 00 48 8B 05 ?? ?? ?? ?? 44 0F B7 48 38 4D 85 C9 74 63 4C 8B 50 30 4D 89 CB 4D 89 D0 "
    "4C 89 DE 48 D1 EE 48 8D 3C B6 48 89 F3 48 F7 D3 49 8D 7C F8 28 4C 01 DB 39 4F D8 48 0F 43 DE 4C 0F 42 C7 49 89 DB "
    "48 85 DB 7F D5 4F 8D 0C 89 4F 8D 0C CA 4D 39 C8 74 21 41 39 08 75 1C 45 0F B7 48 20 41 39 D1 7E 12 89 D0 48 8D 04 "
    "40 48 C1 E0 04 49 03 40 18 5B 5F 5E C3";
// How many amounts shops have for an item: the same search in the second list.
inline constexpr std::string_view kResale =
    "56 57 48 83 EC 28 89 CE E8 ?? ?? ?? ?? 84 C0 74 0F 89 F1 E8 ?? ?? ?? ?? 89 C1 31 C0 84 C9 75 62 48 8B 0D ?? ?? ?? ?? "
    "31 C0 48 85 C9 74 54 0F B7 51 68 48 85 D2 74 4B 4C 8B 41 60 49 89 D1 4C 89 C1 4D 89 CA 49 D1 EA 4F 8D 1C 92 4C 89 "
    "D7 48 F7 D7 4E 8D 5C D9 28 4C 01 CF 41 39 73 D8 49 0F 43 FA 49 0F 42 CB 49 89 F9 48 85 FF 7F D4 48 8D 14 92 49 8D "
    "14 D0 48 39 D1 74 08 39 31 75 04 0F B7 41 20 48 83 C4 28 5F 5E C3";
// A list that grows asks for new memory. The game has this piece several times over.
inline constexpr std::string_view kGrow =
    "89 F0 B9 08 00 00 00 48 C7 47 08 00 00 00 00 C7 07 00 00 00 00 48 C1 E0 03 48 8D 14 40 E8 ?? ?? ?? ?? 48 89 47 08";
inline constexpr std::string_view kAlloc = "48 89 C8 48 89 D1 48 89 C2 E9 ?? ?? ?? ??";

inline std::optional<Shop> recognize(Bytes code)
{
    const uint8_t *first = code.data(), *last = first + code.size();
    const auto* search = Shape(kSearch).only(code);
    if (!search)
        return {};
    const Shape grow(kGrow), alloc(kAlloc);
    const uint8_t* found = nullptr;
    for (const uint8_t *p = first, *end = last - grow.want.size(); p < end; ++p) {
        p = static_cast<const uint8_t*>(std::memchr(p, grow.want[0], static_cast<size_t>(end - p)));
        if (!p)
            break;
        if (!grow.at(p))
            continue;
        const auto* to = follow(p + 29);
        // All of them have to agree, and on the expected function.
        if (to < first || to + 16 > last || !alloc.at(to) || (found && found != to))
            return {};
        found = to;
    }
    if (!found)
        return {};
    Shop s;
    s.table = reinterpret_cast<uint8_t* const*>(follow(search + 11, 3));
    s.alloc = reinterpret_cast<Shop::Alloc>(const_cast<uint8_t*>(found));
    const auto* second = Shape(kResale).only(code);
    s.resale = second && reinterpret_cast<uint8_t* const*>(follow(second + 32, 3)) == s.table;
    return s;
}

// The list, a row for each item, a fee, and an amount in some currency.
struct Coin {
    uint32_t currency, amount;
};
struct Fee {
    uint32_t id, pad;
    uint64_t more;
    Coin* coins;
    uint16_t count, cap;
    uint32_t gap;
    uint64_t* locks;
    uint16_t lockCount, lockCap;
    uint32_t gap2;
};
struct Row {
    uint32_t item, pad;
    const void* kind; // the game's own functions for such an entry, in its program file
    uint32_t id, pad2; // the item once more
    Fee* fees;
    uint16_t count, cap;
    uint32_t gap;
};
struct List {
    Row* rows;
    uint16_t count, cap;
    uint32_t gap;
};
struct Table {
    uint8_t head[0x30];
    List fees;
    uint8_t between[0x20];
    List resale;
};
static_assert(sizeof(Fee) == 0x30 && offsetof(Fee, coins) == 0x10 && offsetof(Fee, locks) == 0x20 && offsetof(Fee, lockCount) == 0x28);
static_assert(sizeof(Row) == 0x28 && offsetof(Row, fees) == 0x18 && offsetof(Row, count) == 0x20);
static_assert(offsetof(Row, id) == 0x10 && offsetof(Table, fees) == 0x30 && offsetof(Table, resale) == 0x60);

enum class Result { done, same, absent, odd, fault };

inline constexpr uint16_t kMost = 16; // fees of one item, and amounts of one fee

template <class T> T* made(const Shop& s, size_t n)
{
    return static_cast<T*>(s.alloc(16, n * sizeof(T)));
}

struct Pair {
    uint32_t item, from;
};

// The row of an item like another one's, with every piece in memory of its own.
inline Result make(const Shop& s, const Row& is, uint32_t item, uint32_t from, Row& row)
{
    if (!is.fees || !is.count || is.count > kMost || is.id != from || !is.kind)
        return Result::odd;
    for (uint16_t i = 0; i < is.count; ++i) {
        const Fee& f = is.fees[i];
        if (f.count > kMost || f.lockCount > kMost || (f.count && !f.coins) || (f.lockCount && !f.locks))
            return Result::odd;
    }
    row = is;
    row.item = row.id = item;
    row.cap = row.count;
    row.fees = made<Fee>(s, is.count);
    if (!row.fees)
        return Result::odd;
    for (uint16_t i = 0; i < is.count; ++i) {
        const Fee& f = is.fees[i];
        Fee& to = row.fees[i];
        to = f;
        to.cap = f.count;
        to.lockCap = f.lockCount;
        to.coins = f.count ? made<Coin>(s, f.count) : nullptr;
        to.locks = f.lockCount ? made<uint64_t>(s, f.lockCount) : nullptr;
        if ((f.count && !to.coins) || (f.lockCount && !to.locks))
            return Result::odd;
        if (f.count)
            std::memcpy(to.coins, f.coins, f.count * sizeof(Coin));
        if (f.lockCount)
            std::memcpy(to.locks, f.locks, f.lockCount * sizeof(uint64_t));
    }
    return Result::done;
}

// For many items at once: the list is copied a single time (batch.hpp). `room` has a place for each,
// and `out` says what became of it.
inline void copy(const Shop& s, const Pair* items, uint32_t n, List Table::*which, Row* room, Result* out) noexcept
{
    for (uint32_t i = 0; i < n; ++i)
        out[i] = Result::absent;
    __try {
        auto* all = reinterpret_cast<Table*>(*s.table);
        auto* list = all ? &(all->*which) : nullptr;
        if (!list || !list->rows || !list->count)
            return;
        uint32_t waiting = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto [item, from] = items[i];
            if (!item || !from || item == from)
                continue;
            if (batch::find(list->rows, list->count, item))
                out[i] = Result::same;
            else if (const auto* donor = batch::find(list->rows, list->count, from); donor && !batch::waits(room, waiting, item)) {
                out[i] = make(s, *donor, item, from, room[waiting]);
                waiting += out[i] == Result::done;
            }
        }
        if (!batch::put(s.alloc, list->rows, list->count, list->cap, room, waiting, [&] { return reinterpret_cast<Table*>(*s.table) == all; }))
            for (uint32_t i = 0; i < n; ++i)
                if (out[i] == Result::done)
                    out[i] = Result::odd;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        for (uint32_t i = 0; i < n; ++i)
            out[i] = Result::fault;
    }
}

inline Result copy(const Shop& s, uint32_t item, uint32_t from, List Table::*which = &Table::fees) noexcept
{
    const Pair one{item, from};
    Row room;
    Result out;
    copy(s, &one, 1, which, &room, &out);
    return out;
}

} // namespace fees
