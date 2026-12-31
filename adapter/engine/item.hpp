// The catalogue item of one car. The game keeps a record for every car that shops know, and
// in it the item that stands for the car: its name and its fees. An added car brings along
// the item of the car it was made from, so services call it by that car's name. This puts
// the car's own item there, once the car's script has made sure that the game knows it.
// It happens in memory only, and only if the record is the expected one.
#pragma once
#include "voice.hpp"

namespace item {

using voice::Bytes;
using voice::follow;
using voice::peek;
using voice::Shape;

struct Shop {
    const uint8_t* const* list{};  // the cars that shops know
    uint8_t* const* base{};        // what the numbers in that list count from
};

// VEHICLE::_GET_ITEM_VARIANT with its own name for itself, its body and the search behind it.
inline constexpr std::string_view kNative = "48 B9 B8 CE 94 64 EB CC 68 3B 48 89 08 EB ??";
inline constexpr std::string_view kBody = "48 8D 3D ?? ?? ?? ?? 48 89 F9 E8 ?? ?? ?? ?? 48 8B 06 8B 08 E8 ?? ?? ?? ?? 48 8B 4E 08 48 98 48 89 01";
inline constexpr std::string_view kSearch =
    "56 57 48 83 EC 28 4C 8B 05 ?? ?? ?? ?? 4D 85 C0 0F 94 C0 85 C9 0F 94 C2 08 C2 B8 FF FF FF FF 74 07 48 83 C4 28 "
    "5F 5E C3 41 80 78 20 01 75 07 41 80 78 21 01 75 ?? 41 8B 50 14 48 85 D2 74 ?? 4D 8B 40 18 4C 8B 0D ?? ?? ?? ?? "
    "48 C1 E2 02 45 31 D2 43 8B 34 10 4D 8D 1C 31 48 85 F6 49 0F 45 F3 39 4E 20";
inline constexpr std::string_view kFound = "4D 85 DB 0F 84 ?? ?? ?? ?? 41 80 7B 19 01 0F 85 ?? ?? ?? ?? 49 8B 43 10 48 8D 74 24 24 48 89 F2 8B 48 14";

inline std::optional<Shop> recognize(Bytes code)
{
    const uint8_t *first = code.data(), *last = first + code.size();
    auto inside = [&](const uint8_t* p) { return p >= first && p + 512 <= last; };
    const auto* native = Shape(kNative).only(code);
    if (!native)
        return {};
    const auto* body = native + 15 + peek<int8_t>(native, 14);
    if (!inside(body) || !Shape(kBody).at(body))
        return {};
    const auto* search = follow(body + 20);
    if (!inside(search) || !Shape(kSearch).at(search) || !Shape(kFound).at(search + 0xB9))
        return {};
    Shop s;
    s.list = reinterpret_cast<const uint8_t* const*>(follow(search + 6, 3));
    s.base = reinterpret_cast<uint8_t* const*>(follow(search + 0x43, 3));
    return s;
}

enum class Result { done, same, absent, other, fault };

inline Result put(const Shop& s, uint32_t car, uint32_t from, uint32_t to) noexcept
{
    __try {
        const auto* list = *s.list;
        auto* base = *s.base;
        if (!list || !base || !car || !from || !to)
            return Result::absent;
        const auto count = peek<uint32_t>(list, 0x14);
        const auto* places = peek<const uint8_t*>(list, 0x18);
        if (!places || count > 100000)
            return Result::absent;
        for (uint32_t i = 0; i < count; ++i) {
            const auto place = peek<uint32_t>(places, size_t{i} * 4);
            if (!place || peek<uint32_t>(base + place, 0x20) != car)
                continue;
            if (base[place + 0x19] != 1)
                return Result::absent;
            auto* record = peek<uint8_t*>(base + place, 0x10);
            if (!record)
                return Result::absent;
            const auto now = peek<uint32_t>(record, 0x14);
            if (now == to)
                return Result::same;
            if (now != from)
                return Result::other;
            InterlockedExchange(reinterpret_cast<volatile LONG*>(record + 0x14), static_cast<LONG>(to));
            return Result::done;
        }
        return Result::absent;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Result::fault;
    }
}

} // namespace item
