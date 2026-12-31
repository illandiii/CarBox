// Another livery in the graphics card, while the game runs.
//
// The game loads a car's texture from its file and copies it to the graphics card. From then
// on it exists only there. This watches Direct3D 12's copy commands. When one fills a texture
// that could be a livery, it reads 8 KB of it back and compares them with the liveries it
// knows. Only a texture that is one of them, byte for byte, is ever written: with another
// livery of the same car, all levels at once, and then read back again as the proof.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "looks.hpp"

namespace card {

// Puts the hooks in. Direct3D must be running already. Later calls do nothing.
bool install(std::string& why);
// The liveries to know. Once, before or after install.
void teach(std::vector<looks::Model> models);
// Which livery every texture of that model shall show. -1: whatever it has.
void wear(int model, int look);
struct State {
    int textures = 0; // of this model, in the graphics card right now
    int right = 0;    // of those, how many show the wanted livery
    int written = 0;  // since the start
    int failed = 0;   // since the start
};
State state(int model);
// Every few milliseconds from one thread: looks at what was read back.
// True while something is going on.
bool step();
// Nothing is touched any more. The hooks stay, for others may have built on them.
void stop();
// For the log: how far things got.
std::string seen();

} // namespace card
