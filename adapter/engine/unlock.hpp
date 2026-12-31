// Buying, and registering a car is buying too, ends with a question of its own: is the item
// unlocked? The game answers it from a list of its own items. An added car's item is not in
// there, so the game took no money, said nothing and did not register the car. VISE answers
// the other questions of this kind for added items since 0.9.8, and this one from 0.9.9 on.
// Here it is answered for the items of our cars only. Everything else goes to the game.
#pragma once
#include "voice.hpp"
#include <atomic>

namespace unlock {

using voice::Bytes;
using voice::Shape;

// The whole start of the question, down to the text of its "no".
inline constexpr std::string_view kAsk =
    "41 56 56 57 53 48 81 EC 98 00 00 00 4C 8B 35 ?? ?? ?? ?? 89 CF 48 89 D3 4C 89 C6 89 FA 4C 89 F1 E8 ?? ?? ?? ?? "
    "84 C0 74 7C 44 8A 03 4C 89 F1 89 FA E8 ?? ?? ?? ?? 89 C1 B0 01 84 C9 75 69 4C 8D 74 24 3F C6 44 24 2F 00";
inline constexpr size_t kStart = 12; // bytes that VISE compares once more before it changes anything

inline const uint8_t* recognize(Bytes code)
{
    return Shape(kAsk).only(code);
}

using Ask = bool (*)(uint32_t item, uint8_t* kinds, void* reasons);

inline constexpr size_t kMost = 256; // cars, more than the game's vehicle table can take

// The items of our cars. It only grows, and any thread of the game may read it at any time.
class Ours {
public:
    bool add(uint32_t item) noexcept
    {
        if (!item || has(item))
            return false;
        for (auto& place : items_) {
            uint32_t empty = 0;
            if (place.compare_exchange_strong(empty, item, std::memory_order_acq_rel))
                return true;
            if (empty == item)
                return false;
        }
        return false;
    }
    bool has(uint32_t item) const noexcept
    {
        if (!item)
            return false;
        for (const auto& place : items_) {
            const auto is = place.load(std::memory_order_acquire);
            if (is == item)
                return true;
            if (!is)
                return false;
        }
        return false;
    }

private:
    std::atomic<uint32_t> items_[kMost]{};
};

} // namespace unlock
