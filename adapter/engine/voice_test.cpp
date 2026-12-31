// Runs the plugin's reader against the game file on disk and against a small stand-in.
#include "voice.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>

static int bad = 0;
static void check(const char* what, bool ok)
{
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    bad += !ok;
}

// A made-up car whose parts hang together the way the game's do.
struct Source { uint8_t all[0x1000]{}; } source;
struct Owner { uint8_t pad[0x40]{}; Source* source = &::source; } owner;
struct Engine { uint8_t pad[0x10]{}; Owner* owner = &::owner; } engine;
struct Part { uint8_t pad[0x68]{}; Engine* engine = &::engine; uint8_t rest[0x400]{}; } part;
// The game asks the sounds for their list of parts through their table of functions.
static uint8_t* __fastcall holder(void* p) { return static_cast<uint8_t*>(p) + 0x100; }
static void* table[64];
static uint8_t* __fastcall among(void* parts, uint32_t name)
{
    return parts == reinterpret_cast<uint8_t*>(&part) + 0x100 && (name == 0x1324C9DA || name == 0x172FEB5A) ? reinterpret_cast<uint8_t*>(&part) : nullptr;
}
struct Vehicle { uint8_t pad[0x9c]{}; uint32_t id = 77; } vehicle;
static int locks, deepest, calls;
static uint32_t heard;
static bool here = true, voiced = true, broken = false;
static void __fastcall enter(void*) { deepest = std::max(deepest, ++locks); }
static void __fastcall leave(void*) { --locks; }
static uint8_t* __fastcall find(const void* h)
{
    ++calls;
    if (broken)
        return reinterpret_cast<uint8_t*>(0x10);
    return here && static_cast<const uint8_t*>(h)[15] == 0xEE ? reinterpret_cast<uint8_t*>(&vehicle) : nullptr;
}
static void* __fastcall sounds(uint32_t id) { return id == 77 && voiced ? &part : nullptr; }
static uint8_t* __fastcall piece(void* p) { return static_cast<uint8_t*>(p); }
static void __fastcall event(uint8_t* v, uint32_t name)
{
    if (v == reinterpret_cast<uint8_t*>(&vehicle) && locks == 1)
        heard = name;
}

int main(int argc, char** argv)
{
    using voice::Result;
    voice::Game g{&locks, enter, leave, find, sounds, piece, event, 0x9c, 0x68, 0x298};
    alignas(16) unsigned char car[16]{};
    car[15] = 0xEE;
    using voice::Car;
    std::memset(source.all, 0x5A, sizeof source.all);
    const Source as_found = source;
    check("backfire", Car::backfire(g, car) == Result::done && heard == voice::kBackfire);
    for (int i = 0; i < 2000; ++i)
        Car::backfire(g, car);
    check("the voice itself is never written, its volume least of all", std::memcmp(&source, &as_found, sizeof source) == 0);
    // The volume. The stand-in does what the game does: it moves the value back on each frame.
    auto& volume = *reinterpret_cast<float*>(source.all + g.volume);
    float was = 0;
    volume = 0;
    check("louder", Car::louder(g, car, true, was) == Result::done && volume == voice::kLouder && was == 0);
    check("asked again, nothing changes", Car::louder(g, car, true, was) == Result::same && volume == voice::kLouder);
    float highest = -100, lowest = 100;
    for (int i = 0; i < 200000; ++i) {
        // Down by half a decibel, now and then twice or not at all, or a fresh start at zero.
        volume = i % 977 == 0 ? 0.f : std::max(volume - .5f * (i % 3), -.9f);
        Car::louder(g, car, true, was);
        highest = std::max(highest, volume);
        lowest = std::min(lowest, volume);
    }
    check("an hour of frames never leaves 3 dB", highest == voice::kLouder && lowest == voice::kLouder);
    check("back to the game's own", Car::louder(g, car, false, was) == Result::done && volume == 0);
    check("back twice", Car::louder(g, car, false, was) == Result::same && volume == 0);
    for (const float odd : {-40.f, -1.5f, 3.5f, 65.f, 1e30f, -INFINITY, INFINITY, NAN}) {
        volume = odd;
        Car::louder(g, car, true, was);
        Car::louder(g, car, false, was);
        check("a value of the game's own is left alone", std::memcmp(&volume, &odd, 4) == 0);
    }
    std::memcpy(source.all + g.volume, as_found.all + g.volume, 4);
    check("nothing around it is written", std::memcmp(&source, &as_found, sizeof source) == 0);
    auto without = g;
    without.volume = 0;
    check("no volume in this game, nothing written", Car::louder(without, car, true, was) == Result::odd && std::memcmp(&source, &as_found, sizeof source) == 0);
    {
        const auto parts = std::make_unique<voice::Parts>();
        check("no list of parts in this game", Car::list(g, car, *parts) == Result::odd && !parts->parts);
        table[0x160 / 8] = reinterpret_cast<void*>(&holder);
        void** t = table;
        std::memcpy(&part, &t, sizeof t);
        auto h = g;
        h.among = among;
        h.holder = 0x160;
        uint32_t rows[2][6]{{1, 2, 3, 4, 5, 6}, {7, 8, 9, 10, 11, 12}};
        struct { uint32_t piece = 0xABCD, pad = 0, cap = 2, n = 2; uint32_t (*rows)[6]; } piece{.rows = rows};
        auto* at = reinterpret_cast<uint8_t*>(&part) + 0x100;
        auto fill = [&](uint32_t n, const void* p) { std::memcpy(at + 0x11C, &n, 4); std::memcpy(at + 0x120, &p, 8); };
        fill(1, &piece);
        const Part before = part;
        check("the list of parts", Car::list(h, car, *parts) == Result::done && parts->parts == 2 && parts->seen[0].name == 0x1324C9DA && parts->seen[0].points[0x68 / 8]);
        check("and what the fitted pieces brought", parts->sounds == 2 && parts->brought[1].piece == 0xABCD && parts->brought[1].word[5] == 12);
        check("the list is only read", std::memcmp(&before, &part, sizeof part) == 0);
        for (const auto n : {0u, 5000u, 3u}) {
            *parts = {};
            fill(n, n == 3 ? reinterpret_cast<void*>(0x12345678) : static_cast<void*>(&piece));
            check("odd lists are not followed", Car::list(h, car, *parts) == Result::done && !parts->sounds);
        }
        part = {};
    }
    {
        // The turbo. The stand-in plays the valve the way the game does it on each frame off the gas.
        static uint8_t turbo[0x400];
        static uint32_t now = 500000;
        auto h = g;
        h.among = [](void* parts, uint32_t name) -> uint8_t* { return parts == reinterpret_cast<uint8_t*>(&part) + 0x100 && name == voice::kTurbo ? turbo : nullptr; };
        h.holder = 0x160;
        void** t = table;
        std::memcpy(&part, &t, sizeof t);
        auto& last = *reinterpret_cast<uint32_t*>(turbo + 0x164);
        auto frame = [&] { now += 16; if (now > last + 750) { last = now; return 1; } return 0; };
        int played = 0;
        for (int i = 0; i < 1000; ++i) played += frame();
        check("without help the valve is heard", played > 10);
        check("valve unknown in this game: nothing written", Car::quiet(h, car) == Result::odd && last <= now);
        h.valve = 0x164;
        h.clock = &now;
        std::memset(turbo, 0x5A, sizeof turbo);
        check("a value that is no time is left alone", Car::quiet(h, car) == Result::odd && last == 0x5A5A5A5A);
        last = 0;
        uint8_t was_there[sizeof turbo];
        std::memcpy(was_there, turbo, sizeof turbo);
        check("a new turbo is silenced", Car::quiet(h, car) == Result::done && last == voice::kFarAhead);
        check("and stays so", Car::quiet(h, car) == Result::same);
        std::memcpy(was_there + 0x164, turbo + 0x164, 4);
        check("nothing else in it is written", std::memcmp(was_there, turbo, sizeof turbo) == 0);
        played = 0;
        for (int i = 0; i < 100000; ++i) { Car::quiet(h, car); played += frame(); }
        check("no valve in 100000 frames", !played);
        last = now;
        check("a turbo made anew, just after a sound", Car::quiet(h, car) == Result::done && !frame());
        h.among = [](void*, uint32_t) -> uint8_t* { return nullptr; };
        check("a car without a turbo", Car::quiet(h, car) == Result::silent);
        voiced = false;
        check("a car without sounds", Car::quiet(h, car) == Result::silent);
        voiced = true;
        part = {};
    }
    voiced = false;
    heard = 0;
    check("no voice, no volume", Car::louder(g, car, true, was) == Result::silent);
    check("no voice, no backfire", Car::backfire(g, car) == Result::silent && !heard);
    voiced = true;
    here = false;
    check("car gone", Car::backfire(g, car) == Result::gone);
    here = true;
    broken = true;
    check("a bad pointer does not reach the game", Car::backfire(g, car) == Result::fault);
    check("the game's lock is always given back", locks == 0 && deepest == 1);
    if (argc > 1) {
        std::ifstream f(argv[1], std::ios::binary);
        std::vector<uint8_t> head(4096);
        f.read(reinterpret_cast<char*>(head.data()), 4096);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(head.data() + voice::peek<int32_t>(head.data(), 0x3c));
        const auto* s = IMAGE_FIRST_SECTION(nt);
        std::vector<uint8_t> code(s->SizeOfRawData);
        f.seekg(s->PointerToRawData);
        f.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(code.size()));
        const char* missing = "";
        const auto start = GetTickCount64();
        const auto found = voice::recognize(code, missing);
        std::printf("searched %zu MB in %llu ms%s%s\n", code.size() >> 20, GetTickCount64() - start, missing ? ", missing " : "", missing ? missing : "");
        auto rva = [&](auto p) { return static_cast<uint32_t>(reinterpret_cast<const uint8_t*>(p) - code.data() + s->VirtualAddress); };
        check("recognizes this game", found.has_value());
        if (found) {
            std::printf("lock %x enter %x leave %x vehicle %x sounds %x engine %x event %x\n", rva(found->lock), rva(found->enter), rva(found->leave),
                        rva(found->vehicle), rva(found->sounds), rva(found->engine), rva(found->event));
            check("same places as read by hand", rva(found->lock) == 0xaad44e0 && rva(found->enter) == 0x4b40 && rva(found->leave) == 0x4d9dab0 &&
                  rva(found->vehicle) == 0xd35050 && rva(found->sounds) == 0x506c3d0 && rva(found->engine) == 0x7a0c50 && rva(found->event) == 0x4534990 &&
                  found->id == 0x9c && found->part == 0x68);
            std::printf("volume at %x\n", found->volume);
            check("finds the volume", found->volume != 0);
            check("finds the parts", found->holder == 0x160 && rva(found->among) == 0x4dd9c70);
            check("finds the valve and its clock", found->valve == 0x164 && rva(found->clock) == 0xabbef40);
        }
        // An update that changes any of the pieces must switch the plugin off.
        for (const size_t at : {size_t{0x4bf720f}, size_t{0x4bf7235}, size_t{0x4c05a5c}, size_t{0x4534990}}) {
            const auto i = at - s->VirtualAddress;
            const auto old = code[i];
            code[i] ^= 0x55;
            check("switches off when the code differs", !voice::recognize(code, missing) && missing);
            code[i] = old;
        }
        const auto i = size_t{0x4534990} - s->VirtualAddress;
        std::memcpy(code.data(), code.data() + i, 64);
        check("switches off when a shape is not unique", !voice::recognize(code, missing));
    }
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
