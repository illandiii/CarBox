// The height of a car's rear wing. The game has active wings of its own (Thrax, Emerus, Furia):
// under braking it turns the joint "active_aero" by itself. It never raises one. A real Bugatti
// does both, so the car's script asks for the height here.
// Every frame the game works out each joint from the pose that the model rests in. That pose is
// kept once for a model: 80 bytes a joint, a turn and then a place. Two joints get another place
// there: "wing", which carries the wing itself and hangs on "active_aero", and "wing_parent", which
// its legs hang on and which does not turn. All cars of that model have it in common. It is gone
// when the game lets go of the model.
// "active_aero" itself is left alone: from the first hard braking on the game keeps a place of its
// own for it, for good, and a wing that was up at that moment would never come down again.
// The game turns "active_aero" and all that hangs on it. A raised wing would swing forward with it,
// so its place is given in the turned directions: straight up from where it was, at any angle.
// A McLaren W1's wing also moves backwards, away from the car: the same, along the car. It stands on two
// brackets that swing back about a pin near the bumper, and those hang on "wing_parent": that one may be turned.
// Nothing has a fixed address. The way from the handle to the joints is read from the game's own
// "where is this joint", and a joint is only touched if it lies where this car's file has it.
#pragma once
#include "voice.hpp"
#include <cmath>

namespace aero {

using voice::Bytes;
using voice::peek;
using voice::readable;
using voice::Shape;

// entity = find(handle); if (!entity || !entity->skeleton() || entity->skeleton()->count <= joint) return; ...
inline constexpr std::string_view kWhere =
    "48 8D 4C 24 20 44 89 C6 E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 89 C3 48 8B 00 48 89 D9 FF 90 ?? ?? 00 00 48 85 C0 74 ?? "
    "48 8B 03 48 89 D9 FF 90 ?? ?? 00 00 39 B0 ?? ?? 00 00 76 ?? 48 8B 03 48 89 D9 FF 90 ?? ?? 00 00 48 89 C1 48 89 FA 41 89 F0 48 83 C4 30 5B 5F 5E E9 ?? ?? ?? ??";
// ... and then the matrix of a joint: if (joint == -1) ...; slot = block[slots * 96 + 0x30 + joint * 2]
inline constexpr std::string_view kMatrix =
    "56 57 48 83 EC 68 C5 F8 29 74 24 50 41 83 F8 FF 0F 84 ?? ?? ?? ?? 4C 63 89 ?? ?? 00 00 48 8B 01 4D 63 D8 4F 8D 14 49 49 C1 E2 05 "
    "49 01 C2 4F 0F BF 54 5A ??";

inline constexpr float kHighest = 0.30f, kFarthest = 0.40f; // metres, up and back
inline constexpr float kLowest = -0.06f, kSwing = 1.4f;      // a bracket that swings back ends a little lower; radians
inline constexpr float kRoom = 0.60f; // as far as the turned place of both may lie from where it was
inline constexpr float kNear = 0.002f;
inline constexpr size_t kModel = 0x18, kPose = 0x28, kJoint = 80, kPlace = 16, kSlot = 48;

struct Game {
    voice::Game::Find entity{};
    uint32_t skeleton{}, count{}; // the entity's own function for it, and where that keeps the number of joints
    uint32_t slots{}, list{};     // where it keeps the number of its slots, and what lies between them and the list by joint
};

inline std::optional<Game> recognize(Bytes code)
{
    const auto* where = Shape(kWhere).only(code);
    if (!where)
        return {};
    Game g;
    const auto* entity = voice::follow(where + 8);
    const auto a = peek<uint32_t>(where, 29), b = peek<uint32_t>(where, 46), c = peek<uint32_t>(where, 66);
    g.skeleton = a;
    g.count = peek<uint32_t>(where, 52);
    if (entity < code.data() || entity >= code.data() + code.size() || a != b || a != c || a % 8 || a > 0x800 || g.count % 4 || g.count > 0x800)
        return {};
    const auto* matrix = voice::follow(where + kWhere.size() / 3 - 4);
    if (matrix < code.data() || matrix + 64 > code.data() + code.size() || !Shape(kMatrix).at(matrix))
        return {};
    g.slots = peek<uint32_t>(matrix, 25);
    g.list = peek<uint8_t>(matrix, 51);
    if (g.slots % 4 || g.slots > 0x800)
        return {};
    g.entity = reinterpret_cast<voice::Game::Find>(const_cast<uint8_t*>(entity));
    return g;
}

struct Wing {
    uint32_t turns{}, carries{}, stays{}; // the numbers of the three joints
    float rest{};                         // the height that the first and the last have in the car's file
    float behind{};                       // and how far they lie behind the middle, for a wing that moves back
};

enum class Result { done, same, gone, other, fault };

// One joint's place, or nothing if this is not the joint it should be: not turned (or only swung back, where that
// is allowed), in the middle of the car, at this height or up to kRoom above it, and no further below it than `low`.
inline float* place(uint8_t* pose, uint32_t joint, float rest, bool swings = false, float low = kLowest)
{
    auto* row = pose + size_t{joint} * kJoint;
    if (!readable(row, kJoint))
        return nullptr;
    const auto* turn = reinterpret_cast<const float*>(row);
    auto* at = reinterpret_cast<float*>(row + kPlace);
    if (!((swings ? turn[0] > -1e-3f && turn[0] < .7f && std::fabs(turn[0] * turn[0] + turn[3] * turn[3] - 1.f) < 1e-3f
                  : std::fabs(turn[0]) < 1e-3f && std::fabs(turn[3] - 1.f) < 1e-3f) && std::fabs(turn[1]) < 1e-3f && std::fabs(turn[2]) < 1e-3f))
        return nullptr;
    if (!(std::fabs(at[0]) < kNear && at[2] > rest + low - kNear && at[2] < rest + kRoom + kNear))
        return nullptr;
    return at;
}

struct Turn { float sine = 0.f, cosine = 1.f; };

// How far this one car's joint is tipped up now, from the car's own pose: 48 bytes for each joint
// that has a slot, a turn and then a place. Level if there is anything unusual about it.
inline Turn tipped(const Game& g, const uint8_t* skeleton, uint32_t joint)
{
    const auto* block = peek<const uint8_t*>(skeleton);
    const auto slots = peek<uint32_t>(skeleton, g.slots);
    if (!slots || slots > 2000)
        return {};
    const auto* slot = block + size_t{slots} * 2 * kSlot + g.list + size_t{joint} * 2;
    if (!readable(block, kSlot) || !readable(reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(slot) & ~uintptr_t{3}), 4))
        return {};
    const auto n = peek<int16_t>(slot);
    if (n < 0 || static_cast<uint32_t>(n) >= slots)
        return {};
    const auto* row = reinterpret_cast<const float*>(block + size_t{static_cast<uint16_t>(n)} * kSlot);
    if (!readable(row, kSlot))
        return {};
    const float x = row[0], w = row[3];
    if (!(std::fabs(row[1]) < 1e-3f && std::fabs(row[2]) < 1e-3f && std::fabs(x * x + w * w - 1.f) < 1e-2f && std::fabs(x) < .6f))
        return {};
    return {2.f * x * w, 1.f - 2.f * x * x};
}

inline Result lift(const Game& g, const void* handle, const Wing& w, float up, float back = 0.f, float swing = 0.f) noexcept
{
    if (!g.entity || w.turns == w.stays || w.turns == w.carries || w.carries == w.stays || !(up >= (swing > 0.f ? kLowest : 0.f) && up <= kHighest) || !(swing >= 0.f && swing <= kSwing) || !(back >= 0.f && back <= kFarthest) || !(std::fabs(w.rest) < 3.f) || !(std::fabs(w.behind) < 4.f))
        return Result::other;
    __try {
        auto* e = g.entity(handle);
        if (!e)
            return Result::gone;
        using Ask = uint8_t*(__fastcall*)(void*);
        auto* s = reinterpret_cast<Ask>(peek<void*>(peek<void*>(e), g.skeleton))(e);
        if (!s)
            return Result::gone;
        const auto joints = peek<uint32_t>(s, g.count);
        if (joints > 2000 || w.turns >= joints || w.carries >= joints || w.stays >= joints)
            return Result::other;
        auto* model = peek<uint8_t*>(s, kModel);
        if (!readable(model, kPose + 8))
            return Result::other;
        auto* pose = peek<uint8_t*>(model, kPose);
        // The middle one hangs on the first, without a distance of its own.
        const auto *a = place(pose, w.turns, w.rest);
        // Written in the turned directions, the place of a wing that is moved back comes to lie below the joint while the car brakes.
        auto *b = place(pose, w.carries, 0.f, false, w.behind != 0.f ? -kRoom : kLowest), *c = place(pose, w.stays, w.rest, true);
        if (!a || !b || !c || std::fabs(a[2] - w.rest) > kNear || std::fabs(b[1]) > kRoom || (w.behind != 0.f && std::fabs(a[1] + w.behind) > kNear))
            return Result::other;
        const auto t = up != 0.f || back > 0.f ? tipped(g, s, w.turns) : Turn{};
        const float y = up * t.sine - back * t.cosine, z = up * t.cosine + back * t.sine, legs = up != 0.f ? w.rest + up : a[2];
        const float feet = w.behind == 0.f ? c[1] : back > 0.f ? a[1] - back : a[1];
        auto* tilt = c - kPlace / sizeof(float); // the turn of the joint that the legs hang on, before its place
        const float sine = swing > 0.f ? std::sin(swing / 2) : 0.f, cosine = swing > 0.f ? std::cos(swing / 2) : 1.f;
        const bool swung = sine != tilt[0] && (swing > 0.f || std::fabs(tilt[0]) > 1e-3f);
        const bool same = b[1] == y && b[2] == z && c[2] == legs && c[1] == feet && !swung;
        if (swung) {
            tilt[0] = sine;
            tilt[3] = cosine;
        }
        b[1] = y;
        b[2] = z;
        c[2] = legs;
        c[1] = feet;
        return same ? Result::same : Result::done;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return Result::fault;
    }
}

} // namespace aero
