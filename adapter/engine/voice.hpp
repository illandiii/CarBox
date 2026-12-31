// The engine voice of one car: how loud it is, its backfire, and no turbo valve.
// The game knows an event for the backfire and has no script function that sends it. Every
// car also has a volume of its own that the game adds to its engine, in decibels, normally
// zero, and that it moves back towards zero a little on every frame. Nothing here has a
// fixed address. The code is recognized by its shape, and if any piece looks different
// nothing is touched.
// The volume written here is always the same number, kLouder. It is never worked out from
// the number that is there: 2.2.0 and 2.2.1 did that and it went up without end. And a car
// whose number is outside kLeast..kLouder has it for a reason of the game's own: left alone.
// The Thrax, whose voice the car borrows, has four turbos, and each time the driver lifts off
// the game plays its valve letting the pressure out. The Cadillac has no turbo. The game keeps
// the time of the last such sound and waits 750 ms from there, so that time is set far ahead.
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace voice {

using Bytes = std::span<const uint8_t>;

// "48 8B ?? 10": a byte or anything.
struct Shape {
    std::vector<int> want;
    explicit Shape(std::string_view text)
    {
        auto digit = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
        for (size_t i = 0; i + 1 < text.size(); i += 3)
            want.push_back(text[i] == '?' ? -1 : digit(text[i]) * 16 + digit(text[i + 1]));
    }
    bool at(const uint8_t* p) const
    {
        for (size_t i = 0; i < want.size(); ++i)
            if (want[i] >= 0 && p[i] != want[i])
                return false;
        return true;
    }
    // The only match, or nothing: a shape found twice is no proof of anything.
    const uint8_t* only(Bytes code) const
    {
        const uint8_t* found = nullptr;
        if (code.size() < want.size())
            return nullptr;
        const uint8_t *p = code.data(), *end = p + code.size() - want.size() + 1;
        // Look for the pair of fixed bytes at the front first. The rest is rarely needed.
        while (p < end && (p = static_cast<const uint8_t*>(std::memchr(p, want[0], static_cast<size_t>(end - p))))) {
            if (at(p)) {
                if (found)
                    return nullptr;
                found = p;
            }
            ++p;
        }
        return found;
    }
};

template <class T> T peek(const void* p, size_t offset = 0)
{
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(p) + offset, sizeof v);
    return v;
}

// Where a near call or jump at p leads. "tail" is the size of its opcode.
inline const uint8_t* follow(const uint8_t* p, size_t opcode = 1)
{
    return p + opcode + 4 + peek<int32_t>(p, opcode);
}

struct Game {
    using Lock = void(__fastcall*)(void*);
    using Find = uint8_t*(__fastcall*)(const void* handle);
    using ById = void*(__fastcall*)(uint32_t);
    using Part = uint8_t*(__fastcall*)(void*);
    using Event = void(__fastcall*)(uint8_t* vehicle, uint32_t name);
    void* lock{};
    Lock enter{}, leave{};
    Find vehicle{};
    ById sounds{};
    Part engine{};
    Event event{};
    uint32_t id{}, part{}, volume{};
    // For tests only: where a car keeps its sound parts, and the search among them by name.
    using Among = uint8_t*(__fastcall*)(void* parts, uint32_t name);
    Among among{};
    uint32_t holder{};
    // Where a turbo keeps the time of its last valve sound, and the game's clock for it.
    uint32_t valve{};
    const uint32_t* clock{};
};

// The constant is the game's own name for AUDIO::_PLAY_VEHICLE_AUDIO_EVENT.
inline constexpr std::string_view kNative = "48 B9 C2 5D 7E 3B 91 6E 47 0E 48 89 08 EB ??";
inline constexpr std::string_view kNativeBody =
    "48 8D 3D ?? ?? ?? ?? 48 89 F9 E8 ?? ?? ?? ?? 48 8B 06 48 8D 4C 24 20 C5 F8 10 00 44 8B 40 18 8B 50 10 "
    "C5 F8 29 01 E8 ?? ?? ?? ?? 48 89 F9 48 83 C4 38 5F 5E E9 ?? ?? ?? ??";
inline constexpr std::string_view kFind = "48 8D 4C 24 28 44 89 C6 89 D7 E8 ?? ?? ?? ??";
inline constexpr std::string_view kEvent =
    "56 48 83 EC 20 48 85 C9 74 ?? 8B 89 ?? ?? 00 00 89 D6 E8 ?? ?? ?? ?? 48 89 C1 E8 ?? ?? ?? ?? 48 85 C0 74 ?? "
    "48 8B 48 ?? 89 F2 45 31 C0 48 83 C4 20 5E E9";
inline constexpr std::string_view kVolume =
    "48 8B 47 48 48 8B 40 10 8B 48 ?? 4C 8B B0 ?? ?? 00 00 E8 ?? ?? ?? ?? 48 8B 47 40 48 8D BE ?? ?? 00 00 48 89 F9 "
    "C5 FA 58 B0 ?? ?? 00 00";

// Lifted off, no valve sound playing, one is known, and 750 ms went by since the last.
inline constexpr std::string_view kValve =
    "41 8B 4F 34 E8 ?? ?? ?? ?? 3D 16 CF 8F E3 74 ?? 85 C0 74 ?? B8 EE 02 00 00 03 86 ?? ?? 00 00 39 05 ?? ?? ?? ?? 76 ??";

inline const Shape kParts("48 8B 01 FF 90 ?? ?? 00 00 48 89 C1 BA ?? ?? ?? ?? 48 83 C4 28 E9 ?? ?? ?? ??");

inline std::optional<Game> recognize(Bytes code, const char*& missing)
{
    const uint8_t *first = code.data(), *last = first + code.size();
    auto inside = [&](const uint8_t* p) { return p >= first && p + 256 <= last; };
    Game g;
    const auto* native = Shape(kNative).only(code);
    missing = "native";
    if (!native)
        return {};
    const auto* body = native + 15 + peek<int8_t>(native, 14);
    missing = "native body";
    if (!inside(body) || !Shape(kNativeBody).at(body))
        return {};
    g.lock = const_cast<uint8_t*>(follow(body, 3));
    const auto *enter = follow(body + 10), *play = follow(body + 38), *leave = follow(body + 52);
    missing = "native calls";
    if (!inside(enter) || !inside(play) || !inside(leave))
        return {};
    const Shape look(kFind);
    const uint8_t* find = nullptr;
    for (size_t i = 0; i < 64 && !find; ++i)
        if (look.at(play + i))
            find = follow(play + i + 10);
    missing = "vehicle lookup";
    if (!find || !inside(find))
        return {};
    const auto* event = Shape(kEvent).only(code);
    missing = "engine event";
    if (!event)
        return {};
    const auto *sounds = follow(event + 18), *engine = follow(event + 26);
    if (!inside(sounds) || !inside(engine))
        return {};
    g.enter = reinterpret_cast<Game::Lock>(const_cast<uint8_t*>(enter));
    g.leave = reinterpret_cast<Game::Lock>(const_cast<uint8_t*>(leave));
    g.vehicle = reinterpret_cast<Game::Find>(const_cast<uint8_t*>(find));
    g.sounds = reinterpret_cast<Game::ById>(const_cast<uint8_t*>(sounds));
    g.engine = reinterpret_cast<Game::Part>(const_cast<uint8_t*>(engine));
    g.event = reinterpret_cast<Game::Event>(const_cast<uint8_t*>(event));
    g.id = peek<uint32_t>(event, 12);
    g.part = peek<uint8_t>(event, 39);
    missing = "offsets";
    if (g.id > 0x1000 || g.id % 4 || g.part % 8)
        return {};
    // Without this piece the backfires still work, the engine just keeps the game's volume.
    if (const auto* volume = Shape(kVolume).only(code))
        if (const auto at = peek<uint32_t>(volume, 41); at <= 0x2000 && at % 4 == 0)
            g.volume = at;
    if (kParts.at(engine + 16))
        if (const auto* among = follow(engine + 37); inside(among)) {
            g.holder = peek<uint32_t>(engine, 21);
            g.among = reinterpret_cast<Game::Among>(const_cast<uint8_t*>(among));
        }
    // Without this one the valve stays, and everything else works.
    if (const auto* valve = Shape(kValve).only(code); valve && g.among)
        if (const auto at = peek<uint32_t>(valve, 27); at <= 0x1000 && at % 4 == 0) {
            g.valve = at;
            g.clock = reinterpret_cast<const uint32_t*>(follow(valve + 31, 2));
        }
    missing = nullptr;
    return g;
}

inline constexpr uint32_t kBackfire = 0x5F6B9093; // joaat of the game's own event

inline constexpr uint32_t kTurbo = 0x63CB9F3E;       // joaat("turbo"), one of the parts below
inline constexpr uint32_t kFarAhead = 0x7FFFFFFF;    // 24 days after the game was started

inline constexpr float kLouder = 3.f;  // decibels, the only value ever written besides zero
inline constexpr float kLeast = -1.f;  // below this the game is turning the car down itself

// The kinds of sound part a car can have, from the game's own list of what a fitted piece can bring.
inline constexpr uint32_t kKinds[] = {0x1324C9DA, 0x6285318F, 0x745D93DC, 0x7D6B4CD6, 0xAC411D57, 0x02D898A9, 0x6E24E5B7,
                                      0xC51EB951, 0xE6DE018F, 0x8BFC556C, 0x975AC445, 0x63CB9F3E, 0x0BEE388D, 0x3E34681F,
                                      0x69376AC6, 0x49BF041C, 0x431375E1, 0xA91AA87D, 0xC84F9B2D, 0x02C719AD, 0x172FEB5A};
// One part: its first words, and what lies behind those that point somewhere.
struct Seen {
    uint32_t name{};
    uint64_t word[40]{};
    uint32_t behind[40][4]{};
    bool points[40]{};
};
// What the pieces fitted to the car have brought along: the piece, and a few words for each sound.
struct Brought {
    uint32_t piece{}, word[6]{};
};
struct Parts {
    Seen seen[std::size(kKinds)];
    Brought brought[96];
    size_t parts{}, sounds{};
};

inline bool readable(const void* p, size_t n)
{
    const auto a = reinterpret_cast<uintptr_t>(p);
    if (a < 0x10000 || a > 0x7FFFFFFF0000 || a % 4)
        return false;
    MEMORY_BASIC_INFORMATION m{};
    if (!VirtualQuery(p, &m, sizeof m) || m.State != MEM_COMMIT || (m.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return a + n <= reinterpret_cast<uintptr_t>(m.BaseAddress) + m.RegionSize;
}

enum class Result { done, same, gone, silent, odd, fault };

class Car {
public:
    static Result backfire(const Game& g, const void* handle, uint32_t event = kBackfire) noexcept
    {
        return locked(g, [&] {
            auto* v = g.vehicle(handle);
            if (!v)
                return Result::gone;
            if (!voice(g, v))
                return Result::silent;
            g.event(v, event);
            return Result::done;
        });
    }

    // On every frame, for the game moves the value back towards zero. "off" puts zero back.
    static Result louder(const Game& g, const void* handle, bool on, float& found) noexcept
    {
        if (!g.volume)
            return Result::odd;
        return locked(g, [&] {
            auto* v = g.vehicle(handle);
            if (!v)
                return Result::gone;
            auto* source = voice(g, v);
            if (!source)
                return Result::silent;
            auto* place = reinterpret_cast<float*>(source + g.volume);
            found = *place;
            if (!(found >= kLeast && found <= kLouder))
                return Result::odd;
            const float goal = on ? kLouder : 0.f;
            if (found == goal || (!on && found < 0))
                return Result::same;
            *place = goal;
            return Result::done;
        });
    }

    // On every frame, like the volume, for the game makes a new turbo now and then.
    static Result quiet(const Game& g, const void* handle) noexcept
    {
        if (!g.valve || !g.clock || !g.among)
            return Result::odd;
        return locked(g, [&] {
            auto* v = g.vehicle(handle);
            if (!v)
                return Result::gone;
            auto* sounds = static_cast<uint8_t*>(g.sounds(peek<uint32_t>(v, g.id)));
            auto* parts = sounds ? held(g, sounds) : nullptr;
            auto* turbo = parts ? g.among(parts, kTurbo) : nullptr;
            if (!turbo)
                return Result::silent;
            auto* place = reinterpret_cast<uint32_t*>(turbo + g.valve);
            if (*place == kFarAhead)
                return Result::same;
            // Only a time that has been. Anything else is not what it is taken for.
            if (*place > *g.clock)
                return Result::odd;
            *place = kFarAhead;
            return Result::done;
        });
    }

    // Nothing is written. The copy is made while the game holds still, the words are for the log.
    static Result list(const Game& g, const void* handle, Parts& out) noexcept
    {
        if (!g.among)
            return Result::odd;
        return locked(g, [&] {
            auto* v = g.vehicle(handle);
            if (!v)
                return Result::gone;
            auto* sounds = static_cast<uint8_t*>(g.sounds(peek<uint32_t>(v, g.id)));
            if (!sounds)
                return Result::silent;
            auto* parts = held(g, sounds);
            if (!parts)
                return Result::silent;
            for (const auto name : kKinds) {
                const auto* p = g.among(parts, name);
                if (!readable(p, sizeof Seen::word))
                    continue;
                auto& s = out.seen[out.parts++];
                s.name = name;
                std::memcpy(s.word, p, sizeof s.word);
                for (size_t i = 0; i < std::size(s.word); ++i)
                    if (const auto* q = reinterpret_cast<const void*>(s.word[i]); readable(q, sizeof s.behind[i])) {
                        s.points[i] = true;
                        std::memcpy(s.behind[i], q, sizeof s.behind[i]);
                    }
            }
            const auto pieces = readable(parts + 0x118, 16) ? peek<uint32_t>(parts, 0x11C) : 0;
            const auto* list = pieces && pieces < 512 ? peek<uint8_t*>(parts, 0x120) : nullptr;
            for (uint32_t i = 0; list && i < pieces && readable(list + i * 24, 24); ++i) {
                const auto n = peek<uint32_t>(list, i * 24 + 12);
                const auto* at = peek<uint8_t*>(list, i * 24 + 16);
                for (uint32_t k = 0; k < n && k < 64 && out.sounds < std::size(out.brought) && readable(at + k * 24, 24); ++k) {
                    auto& b = out.brought[out.sounds++];
                    b.piece = peek<uint32_t>(list, i * 24);
                    std::memcpy(b.word, at + k * 24, sizeof b.word);
                }
            }
            return Result::done;
        });
    }

private:
    static uint8_t* held(const Game& g, uint8_t* sounds)
    {
        using Holder = uint8_t*(__fastcall*)(void*);
        return peek<Holder>(peek<uint8_t*>(sounds), g.holder)(sounds);
    }
    static uint8_t* voice(const Game& g, uint8_t* v)
    {
        void* sounds = g.sounds(peek<uint32_t>(v, g.id));
        auto* part = sounds ? g.engine(sounds) : nullptr;
        auto* engine = part ? peek<uint8_t*>(part, g.part) : nullptr;
        auto* owner = engine ? peek<uint8_t*>(engine, 0x10) : nullptr;
        return owner ? peek<uint8_t*>(owner, 0x40) : nullptr;
    }
    template <class F> static Result guarded(F& f) noexcept
    {
        __try {
            return f();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return Result::fault;
        }
    }
    template <class F> static Result locked(const Game& g, F f) noexcept
    {
        g.enter(g.lock);
        const auto r = guarded(f);
        g.leave(g.lock);
        return r;
    }
};

} // namespace voice
