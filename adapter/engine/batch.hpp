// The game keeps what it knows about items in sorted lists, and a list has no room to spare. A new
// row needs a longer copy of the whole list, and the old one cannot be given back: someone may still
// be reading it. For one car that is nothing. The list of names alone is 1 MB though, and with a copy
// for each car and each list the game ran out of memory at about seventy cars, and stopped.
// So all rows that are missing go into one copy.
#pragma once
#include "voice.hpp"

namespace batch {

inline constexpr uint32_t kMost = 256; // cars

using Alloc = void*(__fastcall*)(uint64_t align, uint64_t size);

template <class Row> uint32_t key(const Row& row)
{
    uint32_t k = 0;
    std::memcpy(&k, &row, sizeof k); // every list is sorted by the number a row starts with
    return k;
}

// The first row that is not below this number.
template <class Row> uint32_t place(const Row* rows, uint32_t count, uint32_t item)
{
    uint32_t low = 0, high = count;
    while (low < high) {
        const auto mid = (low + high) / 2;
        if (key(rows[mid]) < item)
            low = mid + 1;
        else
            high = mid;
    }
    return low;
}

template <class Row> const Row* find(const Row* rows, uint32_t count, uint32_t item)
{
    const auto at = rows ? place(rows, count, item) : count;
    return at < count && key(rows[at]) == item ? rows + at : nullptr;
}

// Is it already among those that wait? Two cars with one number would spoil the list.
template <class Row> bool waits(const Row* more, uint32_t n, uint32_t item)
{
    for (uint32_t i = 0; i < n; ++i)
        if (key(more[i]) == item)
            return true;
    return false;
}

// `more` is sorted here. None of its rows may be in the list yet. `still`: the list is in use as before.
// Called inside the caller's own guard.
template <class Row, class Still>
bool put(Alloc alloc, Row*& rows, uint16_t& count, uint16_t& cap, Row* more, uint32_t n, Still still)
{
    if (!n)
        return true;
    Row* const old = rows;
    const uint32_t had = count;
    if (had + n > 0xFFFF)
        return false;
    for (uint32_t i = 1; i < n; ++i)
        for (uint32_t k = i; k && key(more[k]) < key(more[k - 1]); --k) {
            const Row row = more[k];
            more[k] = more[k - 1];
            more[k - 1] = row;
        }
    auto* list = static_cast<Row*>(alloc(16, size_t{had + n} * sizeof(Row)));
    if (!list)
        return false;
    uint32_t from = 0, to = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const auto at = place(old, had, key(more[i]));
        std::memcpy(list + to, old + from, (at - from) * sizeof(Row));
        to += at - from;
        from = at;
        list[to++] = more[i];
    }
    std::memcpy(list + to, old + from, (had - from) * sizeof(Row));
    // Nobody else changed the list meanwhile. First the longer list, then its length.
    if (!still() || count != had ||
        InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(&rows), list, old) != old)
        return false;
    if (cap >= had)
        InterlockedExchange16(reinterpret_cast<volatile SHORT*>(&cap), static_cast<SHORT>(had + n));
    InterlockedExchange16(reinterpret_cast<volatile SHORT*>(&count), static_cast<SHORT>(had + n));
    return true;
}

} // namespace batch
