// Raises the wing of a car made here, refuses everything that is not one, and finds the game's code in its file.
#include "aero.hpp"
#include <cstdio>
#include <fstream>

static int bad = 0;
static void check(const char* what, bool ok) { std::printf("%s %s\n", ok ? "PASS" : "FAIL", what); bad += !ok; }

struct Model { uint8_t head[0x28]; uint8_t* pose; };
struct Skeleton { uint8_t* block; uint8_t pad[0x10]; Model* model; uint8_t more[0x1D4 - 0x20]; uint32_t count, slots; };
struct Entity { void** table; Skeleton* skeleton; };
static_assert(offsetof(Model, pose) == 0x28 && offsetof(Skeleton, model) == 0x18 && offsetof(Skeleton, count) == 0x1D4 && offsetof(Skeleton, slots) == 0x1D8);
static Entity* g_entity;
static uint8_t* __fastcall find(const void*) { return reinterpret_cast<uint8_t*>(g_entity); }
static uint8_t* __fastcall skeleton(void* e) { return reinterpret_cast<uint8_t*>(static_cast<Entity*>(e)->skeleton); }

int main(int argc, char** argv)
{
    using aero::Result;
    std::vector<float> pose(309 * 20);
    for (size_t i = 0; i < 309; ++i) pose[i * 20 + 3] = 1.f, pose[i * 20 + 6] = 0.1f;
    auto z = [&](size_t joint) -> float& { return pose[joint * 20 + 6]; };
    auto y = [&](size_t joint) -> float& { return pose[joint * 20 + 5]; };
    z(1) = z(282) = 0.4955f, z(8) = 0;
    y(1) = y(282) = -1.9f;
    const auto before = pose;
    void* table[0xB0 / 8]{};
    table[0xA8 / 8] = reinterpret_cast<void*>(&skeleton);
    Model model{}; model.pose = reinterpret_cast<uint8_t*>(pose.data());
    Skeleton bones{}; bones.model = &model; bones.count = 309;
    // The car's own pose: three slots, joint 1 in the second one, the others in none.
    std::vector<float> mine((3 * 96 + 0x30 + 309 * 2 + 3) / 4);
    auto* list = reinterpret_cast<int16_t*>(mine.data()) + (3 * 96 + 0x30) / 2;
    for (size_t i = 0; i < 309; ++i) list[i] = -1;
    list[1] = 1;
    mine[12 + 3] = 1.f, mine[12 + 5] = -1.9f, mine[12 + 6] = 0.4955f;
    const auto own = mine;
    bones.block = reinterpret_cast<uint8_t*>(mine.data()), bones.slots = 3;
    Entity car{table, &bones};
    const aero::Game g{&find, 0xA8, 0x1D4, 0x1D8, 0x30};
    const aero::Wing w{1, 8, 282, 0.4955f};
    const char handle[16]{};
    auto near_ = [](float a, float b) { return std::fabs(a - b) < 1e-5f; };
    auto unchanged = [&] { return pose == before; };
    check("no car", aero::lift(g, handle, w, .1f) == Result::gone);
    g_entity = &car;
    check("raised: the wing and its legs, not the joint the game turns", aero::lift(g, handle, w, .15f) == Result::done && z(8) == .15f && y(8) == 0 && z(282) == .4955f + .15f && z(1) == .4955f);
    check("the same height again changes nothing", aero::lift(g, handle, w, .15f) == Result::same);
    // Tipped up by 35 degrees: turned back, the place must still be straight above.
    const float half = 35.f / 2 * 3.14159265f / 180;
    for (const float side : {1.f, -1.f}) {
        mine[12] = side * std::sin(half), mine[15] = std::cos(half);
        const bool done = aero::lift(g, handle, w, .15f) == Result::done;
        const float s = side * std::sin(2 * half), c = std::cos(2 * half);
        check("tipped up: it stays above its place", done && near_(y(8) * c - z(8) * s, 0) && near_(y(8) * s + z(8) * c, .15f) && std::fabs(y(8)) > .08f && z(282) == .4955f + .15f);
    }
    mine[13] = .3f;
    check("turned another way: taken as level", aero::lift(g, handle, w, .15f) == Result::done && y(8) == 0 && z(8) == .15f);
    mine[13] = 0, list[1] = 5;
    check("a slot that does not exist: level", aero::lift(g, handle, w, .15f) == Result::same);
    list[1] = 1, mine[12] = NAN;
    check("no number: level", aero::lift(g, handle, w, .15f) == Result::same);
    mine[12] = std::sin(half), mine[15] = std::cos(half);
    aero::lift(g, handle, w, .3f);
    check("down while it is tipped, and every joint as before", aero::lift(g, handle, w, 0) == Result::done && unchanged());
    // A wing that moves back as well: 25 cm back and 10 cm up, tipped by 35 degrees and level.
    const aero::Wing tail{1, 8, 282, 0.4955f, 1.9f};
    {
        const bool done = aero::lift(g, handle, tail, .1f, .25f) == Result::done;
        const float s = std::sin(2 * half), c = std::cos(2 * half);
        check("back and up while it is tipped", done && near_(y(8) * c - z(8) * s, -.25f) && near_(y(8) * s + z(8) * c, .1f) && near_(y(282), -2.15f) && z(282) == .4955f + .1f && y(1) == -1.9f);
        check("only back", aero::lift(g, handle, tail, 0, .25f) == Result::done && near_(y(8) * c - z(8) * s, -.25f) && near_(y(8) * s + z(8) * c, 0) && z(282) == .4955f);
        check("and home again", aero::lift(g, handle, tail, 0, 0) == Result::done && unchanged());
        check("too far back, or its joints lie elsewhere", aero::lift(g, handle, tail, .1f, .41f) == Result::other && aero::lift(g, handle, tail, .1f, -.1f) == Result::other && aero::lift(g, handle, {1, 8, 282, .4955f, 1.8f}, .1f, .1f) == Result::other && unchanged());
    }
    // The bracket of a McLaren W1: it swings 60 degrees back about its pin, 10 cm behind and 21 cm below the wing's joint.
    {
        const auto tilt = [&](size_t i) -> float& { return pose[282 * 20 + i]; };
        const float a = 60.f * 3.14159265f / 180, back = .102f - (.102f * std::cos(a) - .214f * std::sin(a)), up = .102f * std::sin(a) + .214f * std::cos(a) - .214f;
        const bool done = aero::lift(g, handle, tail, up, back, a) == Result::done;
        const float s = 2 * tilt(0) * tilt(3), c = 1 - 2 * tilt(0) * tilt(0);
        // The pin, as the bracket carries it, has not moved.
        check("a bracket that swings back turns about its pin", done && std::fabs(s - std::sin(a)) < 1e-5f && near_(y(282) + (-.102f * c + .214f * s), -1.9f - .102f) && near_(z(282) + (-.102f * s - .214f * c), .4955f - .214f));
        check("the same again changes nothing, another angle does", aero::lift(g, handle, tail, up, back, a) == Result::same && aero::lift(g, handle, tail, up, back, a / 2) == Result::done);
        check("too far round, or lower without a bracket", aero::lift(g, handle, tail, up, back, 1.5f) == Result::other && aero::lift(g, handle, tail, up, back, -.1f) == Result::other && aero::lift(g, handle, tail, -.02f, .1f) == Result::other && aero::lift(g, handle, tail, up, back, NAN) == Result::other);
        check("and folded in again", aero::lift(g, handle, tail, 0, 0) == Result::done && unchanged());
        // Under braking the game tips it step by step, up to 35 degrees either way: it must follow all the time and come home.
        for (const float side : {1.f, -1.f}) {
            bool followed = true;
            for (int i = 1; i <= 35; ++i) {
                const float h = side * i / 2.f * 3.14159265f / 180;
                mine[12] = std::sin(h), mine[15] = std::cos(h);
                const float t = std::sin(2 * h), l = std::cos(2 * h);
                followed &= aero::lift(g, handle, tail, up, back, a) == Result::done && near_(y(8) * l - z(8) * t, -back) && near_(y(8) * t + z(8) * l, up);
            }
            check("a wing that moves back follows the whole braking", followed);
            check("and folds in from there", aero::lift(g, handle, tail, 0, 0) == Result::done && unchanged());
        }
    }
    check("the car's own pose is only read", mine[18] == own[18] && mine[17] == own[17]);
    mine = own;
    check("too high, below the car, no number", aero::lift(g, handle, w, .31f) == Result::other && aero::lift(g, handle, w, -.01f) == Result::other && aero::lift(g, handle, w, NAN) == Result::other && unchanged());
    check("another car: the joint lies elsewhere", aero::lift(g, handle, {1, 8, 282, .6761f}, .1f) == Result::other && aero::lift(g, handle, {1, 8, 283, .4955f}, .1f) == Result::other && unchanged());
    pose = before;
    check("no such joint", aero::lift(g, handle, {1, 8, 309, .4955f}, .1f) == Result::other && aero::lift(g, handle, {1, 309, 282, .4955f}, .1f) == Result::other && aero::lift(g, handle, {0xFFFFFFFF, 8, 1, .4955f}, .1f) == Result::other && aero::lift(g, handle, {1, 8, 1, .4955f}, .1f) == Result::other && aero::lift(g, handle, {1, 1, 282, .4955f}, .1f) == Result::other && unchanged());
    pose[1 * 20] = .2f;
    check("a joint that is turned", aero::lift(g, handle, w, .1f) == Result::other && z(8) == 0);
    pose = before;
    model.pose = reinterpret_cast<uint8_t*>(0x12340000);
    check("a pose that cannot be read", aero::lift(g, handle, w, .1f) == Result::other);
    bones.model = nullptr;
    check("no model", aero::lift(g, handle, w, .1f) == Result::other);
    car.skeleton = nullptr;
    check("no skeleton", aero::lift(g, handle, w, .1f) == Result::gone);
    car.table = reinterpret_cast<void**>(0x10000);
    check("a broken car is no crash", aero::lift(g, handle, w, .1f) == Result::fault);
    check("not found in the game: nothing happens", aero::lift({}, handle, w, .1f) == Result::other);
    if (argc < 2) return 2;
    std::ifstream f(argv[1], std::ios::binary | std::ios::ate);
    const auto size = static_cast<size_t>(f.tellg());
    std::vector<uint8_t> head(4096);
    f.seekg(0); f.read(reinterpret_cast<char*>(head.data()), 4096);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(head.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(head.data())->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    bool found = false;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE) || section->SizeOfRawData < 1u << 20 || section->PointerToRawData + size_t{section->SizeOfRawData} > size)
            continue;
        std::vector<uint8_t> code(section->SizeOfRawData);
        f.seekg(section->PointerToRawData); f.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(code.size()));
        const auto got = aero::recognize(code);
        if (!got) continue;
        found = true;
        const auto rva = static_cast<uint32_t>(reinterpret_cast<const uint8_t*>(got->entity) - code.data() + section->VirtualAddress);
        std::printf("  entity %08X skeleton +%X joints +%X\n", rva, got->skeleton, got->count);
        check("the places seen in the game", rva == 0x00C51680 && got->skeleton == 0xA8 && got->count == 0x1D4 && got->slots == 0x1D8 && got->list == 0x30);
        const char* missing = nullptr;
        const auto voice = voice::recognize(code, missing);
        // The voice asks for a vehicle, this asks for anything with joints. Two functions, the same handle.
        std::printf("  voice's vehicle %08X\n", voice ? static_cast<uint32_t>(reinterpret_cast<const uint8_t*>(voice->vehicle) - code.data() + section->VirtualAddress) : 0);
        check("the voice is still found next to it", voice.has_value());
        auto* at = const_cast<uint8_t*>(voice::Shape(aero::kWhere).only(code));
        at[46] ^= 8;
        check("other code: not recognized", !aero::recognize(code));
        at[46] ^= 8, at[45] ^= 1;
        check("another shape: not recognized", !aero::recognize(code));
    }
    check("found in the game file", found);
    std::printf("%s\n", bad ? "FAILED" : "ALL PASSED");
    return bad != 0;
}
