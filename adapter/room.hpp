// The game keeps its vehicle models in a store with a fixed number of places: 350, and 327 are its
// own. With 23 added cars it is full. One more, and the game stops itself while it starts.
//
// The number is not in the game's code. It comes from a list of sizes that the game reads from its
// own configuration about two seconds after it was loaded. The store is made nine seconds later. In
// between, the one number in that list is raised, in this process only. Nothing in the game's code
// is changed, and the game makes the larger store by itself.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace room {

// The function that makes the store, in 1.0.2.1: it asks the list for kName and gives the answer to the store.
inline constexpr uint32_t kMake = 0x05ABBD20, kSizes = 0x0ABBEEF0, kStore = 0x0A4B9C40;
inline constexpr unsigned char kCode[] = {
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x05, 0xC3, 0x31, 0x10, 0x05,  // the list
    0x41, 0xB8, 0xE1, 0x84, 0x6D, 0xCC, 0x41, 0xB9, 0x01, 0x00, 0x00, 0x00,        // the name, and 1 if it is not there
    0x48, 0x8B, 0x48, 0x08, 0x8B, 0x50, 0x10, 0xE8};
inline constexpr uint32_t kKeep = 0x05ABBD8C;  // where it puts the store down
inline constexpr unsigned char kKept[] = {0x48, 0x89, 0x3D, 0xAD, 0xDE, 0x9F, 0x04};
inline constexpr uint32_t kName = 0xCC6D84E1, kPlaces = 350;

struct Row { uint32_t name, size; Row* next; };
struct Sizes { const void* kind; Row** rows; uint32_t count; };
struct Store { const void* items; uint32_t each, places; };

enum class Is { waiting, raised, made, small, other };

// The game's own way to look a name up.
inline Row* find(const Sizes* sizes)
{
    if (!sizes || !sizes->rows || !sizes->count || sizes->count > 1u << 16)
        return nullptr;
    auto* row = sizes->rows[kName % sizes->count];
    for (int i = 0; row && i < 64; ++i, row = row->next)
        if (row->name == kName)
            return row;
    return nullptr;
}

// One look. `last` remembers the list: the game builds it twice, and only one that has stayed is written to.
struct Watch {
    const void* rows = nullptr;
    uint32_t count = 0;
    int raised = 0;

    Is look(Sizes* const* sizes, Store* const* store, uint32_t want) noexcept
    {
        __try {
            if (const auto* made = *store) {
                if (!made->places)
                    return Is::waiting;  // being made right now
                return made->places >= want ? Is::made : Is::small;
            }
            const auto* list = *sizes;
            auto* row = find(list);
            if (!row)
                return Is::waiting;
            const bool same = rows == list->rows && count == list->count;
            rows = list->rows;
            count = list->count;
            if (!same)
                return Is::waiting;
            if (row->size >= want)
                return Is::raised;  // by us, or by another mod
            if (row->size != kPlaces)
                return Is::other;
            if (InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(&row->size), static_cast<LONG>(want), kPlaces) == static_cast<LONG>(kPlaces))
                ++raised;
            return Is::raised;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            rows = nullptr;
            return Is::waiting;
        }
    }
};

inline bool known(const uint8_t* image) noexcept
{
    __try {
        return std::memcmp(image + kMake, kCode, sizeof kCode) == 0 && std::memcmp(image + kKeep, kKept, sizeof kKept) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Until the store is there. A player who waits at a message of another mod must not end it.
inline Is raise(const uint8_t* image, uint32_t want, DWORD limit, int& times) noexcept
{
    if (!known(image))
        return Is::other;
    Watch watch;
    auto is = Is::waiting;
    for (const auto start = GetTickCount64(); GetTickCount64() - start < limit; Sleep(4)) {
        is = watch.look(reinterpret_cast<Sizes* const*>(image + kSizes), reinterpret_cast<Store* const*>(image + kStore), want);
        if (is == Is::made || is == Is::small || is == Is::other)
            break;
    }
    times = watch.raised;
    return is;
}

}  // namespace room
