// Which sounds a car has is written on a card of the game's sound archive, found by the name
// of the model. An added car's name is not in there, so the game gave every one of them its
// "default_car": the same low hum for all, 5 to 10 dB below the game's own cars and without
// anything above 200 Hz (measured on 30 Dec 2026). The vehicle record has a field for another
// name, audioNameHash, but the game reads it for other kinds of vehicles only. Just before the
// game picks the card, a car whose record names a voice gets that name as "the name to use",
// a word of the sound object that the game looks at first and clears by itself. The search,
// the check of the kind and everything after it stay the game's. A record without such a name,
// and that is every car of the game, is not touched.
#pragma once
#include "voice.hpp"

namespace card {

using voice::Bytes;
using voice::Shape;
using voice::follow;
using voice::peek;

// The pick for cars, with both of its default names in it.
inline constexpr std::string_view kPick =
    "56 48 83 EC 20 48 8B 81 ?? ?? 00 00 48 89 CE 41 B8 B8 A6 EA 5D BA CB 76 75 FB 8A 80 ?? ?? 00 00 8D 48 F9 80 F9 02 "
    "48 89 F1 41 0F 42 D0 3C 02 41 0F 44 D0 E8 ?? ?? ?? ?? 48 85 C0 48 89 86 ?? ?? 00 00 0F 95 C0 48 83 C4 20 5E C3";
inline constexpr size_t kStart = 12; // bytes that VISE compares once more before it changes anything
// What it calls: first the name to use, then the model's own name.
inline constexpr std::string_view kLook =
    "56 57 53 48 83 EC 30 80 3D ?? ?? ?? ?? 01 0F 85 ?? ?? 00 00 8B B9 ?? ?? 00 00 89 D6 48 89 CB 85 FF 0F 85 ?? ?? 00 00 "
    "31 C9 E8 ?? ?? ?? ?? 48 8B 8B ?? ?? 00 00 48 89 C7 48 8D 5C 24 28 48 89 DA 48 8B 41 ?? 48 8B 48 60 E8";
// The same pick for the other kinds of vehicles. This one reads the voice of the record.
inline constexpr std::string_view kOther =
    "56 57 48 83 EC 28 48 8B 81 ?? ?? 00 00 48 89 CE 48 8B 40 ?? 8B B8 ?? ?? 00 00 85 FF 74 ?? 31 C9 E8 ?? ?? ?? ?? "
    "48 89 C1 89 FA 41 B8 C4 00 00 00 E8";

struct Game {
    const uint8_t* pick{};
    uint32_t vehicle{}, record{}, voice{}, use{}; // sound object > vehicle > record > voice, and the name to use
};

inline std::optional<Game> recognize(Bytes code)
{
    const uint8_t *first = code.data(), *last = first + code.size();
    const auto* pick = Shape(kPick).only(code);
    if (!pick)
        return {};
    const auto* look = follow(pick + 51);
    if (look < first || look + 128 > last || !Shape(kLook).at(look))
        return {};
    const auto* other = Shape(kOther).only(code);
    if (!other)
        return {};
    Game g;
    g.pick = pick;
    g.vehicle = peek<uint32_t>(pick, 8);
    g.record = peek<uint8_t>(look, 67);
    g.voice = peek<uint32_t>(other, 22);
    g.use = peek<uint32_t>(look, 22);
    // Three pieces of code, one opinion.
    if (peek<uint32_t>(look, 49) != g.vehicle || peek<uint32_t>(other, 9) != g.vehicle || peek<uint8_t>(other, 19) != g.record)
        return {};
    if (g.vehicle % 8 || g.record % 8 || g.voice % 4 || g.use % 4 || g.voice > 0x1000 || g.use > 0x1000)
        return {};
    return g;
}

// The voice that the record of this sound object's car names, or 0.
inline uint32_t voice_of(const Game& g, const uint8_t* sound)
{
    const auto* vehicle = sound ? peek<const uint8_t*>(sound, g.vehicle) : nullptr;
    const auto* record = vehicle ? peek<const uint8_t*>(vehicle, g.record) : nullptr;
    return record ? peek<uint32_t>(record, g.voice) : 0;
}

// True when the name was written. One that is there already is the game's own wish and stays.
inline bool prepare(const Game& g, uint8_t* sound) noexcept
{
    __try {
        const auto name = voice_of(g, sound);
        if (!name || peek<uint32_t>(sound, g.use))
            return false;
        std::memcpy(sound + g.use, &name, sizeof name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

using Pick = bool(__fastcall*)(uint8_t* sound);

} // namespace card
