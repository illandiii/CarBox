// What a menu shows of an item: its name, its picture and its colours. VISE copies this from another
// item, but one item at a time, with a new copy of the whole list each time, and once more for the
// name. Here it is done for all cars at once (batch.hpp), before VISE looks. VISE then finds the
// entries and leaves them as they are.
// The layout is the one in VISE's native_items.cpp (MIT, github.com/letilav0/VISE), and so is the number
// under which the name is looked up, so both can go on from each other's work.
#pragma once
#include "batch.hpp"
#include "fees.hpp"

namespace shelf {

using fees::Result;

struct Label {
    uint32_t type, pad;
    uint32_t* texts;
    uint16_t count, cap;
    uint32_t gap;
};
struct Entry {
    uint32_t item, pad;
    uint32_t id, pad2; // the item once more
    Label* labels;
    uint16_t labelCount, labelCap;
    uint32_t gap;
    uint8_t* pieces; // plain rows of kPiece bytes
    uint16_t pieceCount, pieceCap;
    uint32_t gap2;
};
struct Tint {
    uint32_t item, what[2];
};
struct Items {
    uint8_t head[0xC8];
    Tint* tints;
    uint16_t tintCount, tintCap;
    uint32_t gap;
    uint8_t between[0x38];
    Entry* entries;
    uint16_t count, cap;
};
static_assert(sizeof(Label) == 0x18 && offsetof(Label, texts) == 8 && offsetof(Label, count) == 0x10);
static_assert(sizeof(Entry) == 0x30 && offsetof(Entry, labels) == 0x10 && offsetof(Entry, pieces) == 0x20 && offsetof(Entry, pieceCount) == 0x28);
static_assert(sizeof(Tint) == 0x0C && offsetof(Items, tints) == 0xC8 && offsetof(Items, tintCount) == 0xD0);
static_assert(offsetof(Items, entries) == 0x110 && offsetof(Items, count) == 0x118 && offsetof(Items, cap) == 0x11A);

inline constexpr size_t kPiece = 0x18;
inline constexpr uint16_t kMostRows = 512;
inline constexpr uint32_t kName = 0x73186832, kOtherName = 0x00DCA6E6; // LABEL_TYPE_LABEL, and one more that holds the name

inline constexpr uint32_t joaat(std::string_view text)
{
    uint32_t h = 0;
    for (const char c : text) {
        h += static_cast<uint8_t>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}
static_assert(joaat("LABEL_TYPE_LABEL") == kName);

// The number VISE would give the item's name. The words for it come from the car's script.
inline uint32_t name(uint32_t item)
{
    char s[] = "vise_item_00000000";
    for (int i = 0; i < 8; ++i)
        s[17 - i] = "0123456789abcdef"[item >> (4 * i) & 15];
    return joaat({s, 18});
}

inline bool isName(const Label& l) { return l.type == kName || l.type == kOtherName; }

// Is what is copied as it is known? It is only read here.
inline bool plain(const Entry& e)
{
    if (e.labelCount > kMostRows || (e.labelCount && !e.labels) || e.pieceCount > kMostRows || (e.pieceCount && !e.pieces))
        return false;
    for (uint16_t i = 0; i < e.labelCount; ++i)
        if (e.labels[i].count > kMostRows || (e.labels[i].count && !e.labels[i].texts))
            return false;
    return true;
}

template <class T> T* made(batch::Alloc alloc, size_t n) { return static_cast<T*>(alloc(16, n * sizeof(T))); }

// Every piece in memory of its own, because the game gives each of them back by itself.
inline Result make(batch::Alloc alloc, const Entry& is, uint32_t item, uint32_t text, Entry& out)
{
    if (!plain(is))
        return Result::odd;
    bool named = false;
    for (uint16_t i = 0; i < is.labelCount; ++i)
        named |= is.labels[i].type == kName;
    if (!named)
        return Result::odd; // a car always has a name
    out = is;
    out.item = item;
    if (is.id == is.item)
        out.id = item;
    out.labels = made<Label>(alloc, is.labelCount);
    if (!out.labels)
        return Result::odd;
    out.labelCap = is.labelCount;
    for (uint16_t i = 0; i < is.labelCount; ++i) {
        Label& to = out.labels[i] = is.labels[i];
        to.count = to.cap = isName(to) ? uint16_t{1} : to.count;
        const auto* texts = is.labels[i].texts;
        to.texts = to.count ? made<uint32_t>(alloc, to.count) : nullptr;
        if (to.count && !to.texts)
            return Result::odd;
        if (isName(to))
            to.texts[0] = text;
        else if (to.count)
            std::memcpy(to.texts, texts, to.count * sizeof(uint32_t));
    }
    out.pieces = is.pieceCount ? made<uint8_t>(alloc, is.pieceCount * kPiece) : nullptr;
    if (is.pieceCount && !out.pieces)
        return Result::odd;
    out.pieceCap = is.pieceCount;
    if (is.pieceCount)
        std::memcpy(out.pieces, is.pieces, is.pieceCount * kPiece);
    return Result::done;
}

// An entry that VISE made has the other car's name until the script gives it one. The four bytes of
// the name are in memory of the entry's own, so they are changed right there.
inline Result rename(const Entry& e, const Entry* is, uint32_t text)
{
    if (!plain(e) || (is && e.labels == is->labels))
        return Result::odd;
    bool named = false;
    for (uint16_t i = 0; i < e.labelCount; ++i) {
        Label& l = e.labels[i];
        if (!isName(l) || !l.count)
            continue;
        for (uint16_t k = 0; k < l.count; ++k)
            if (l.texts[k] != text)
                InterlockedExchange(reinterpret_cast<volatile LONG*>(l.texts + k), static_cast<LONG>(text));
        named |= l.type == kName;
    }
    return named ? Result::same : Result::odd;
}

using fees::Pair;

// Every car that has no entry gets one, all of them in one go. `out` says for each what became of it.
// `room` and `tints` have a place for each car.
inline void put(void* const* items, batch::Alloc alloc, const Pair* cars, uint32_t n, Entry* room, Tint* tints, Result* out) noexcept
{
    for (uint32_t i = 0; i < n; ++i)
        out[i] = Result::absent;
    __try {
        auto* all = items ? static_cast<Items*>(*items) : nullptr;
        if (!all || !all->entries || !all->count || !alloc)
            return;
        const auto still = [&] { return *items == all; };
        uint32_t waiting = 0, coloured = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto [item, from] = cars[i];
            if (!item || !from || item == from)
                continue;
            const auto *donor = batch::find(all->entries, all->count, from), *has = batch::find(all->entries, all->count, item);
            if (has)
                out[i] = rename(*has, donor, name(item));
            else if (donor && !batch::waits(room, waiting, item) && (out[i] = make(alloc, *donor, item, name(item), room[waiting])) == Result::done)
                ++waiting;
        }
        if (!batch::put(alloc, all->entries, all->count, all->cap, room, waiting, still))
            for (uint32_t i = 0; i < n; ++i)
                if (out[i] == Result::done)
                    out[i] = Result::odd;
        if (!all->tints)
            return;
        for (uint32_t i = 0; i < n; ++i) {
            const auto [item, from] = cars[i];
            const auto* donor = batch::find(all->tints, all->tintCount, from);
            if (!donor || (out[i] != Result::done && out[i] != Result::same) || batch::find(all->tints, all->tintCount, item) || batch::waits(tints, coloured, item))
                continue;
            tints[coloured] = *donor;
            tints[coloured++].item = item;
        }
        batch::put(alloc, all->tints, all->tintCount, all->tintCap, tints, coloured, still); // without: the first colour
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        for (uint32_t i = 0; i < n; ++i)
            out[i] = Result::fault;
    }
}

} // namespace shelf
