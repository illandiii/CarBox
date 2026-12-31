// Puts a finished page on the handset's glass.
//
// The method was worked out by Leering for PandaMart (GPL-3.0-or-later), and is also what
// Vice All You Can Buy uses. This is a new C++ version of it. See CREDITS.md and
// docs/PHONE.md. The phone's screen is a 512 x 1024 render target. When the game is done
// drawing on it, a texture barrier takes it out of the render-target layout. Right before
// that barrier we copy our page over it, in the same command list.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace screen {

struct Frame {
    uint64_t serial = 0;       // unique for every picture ever shown
    std::vector<uint8_t> rgba; // 512 x 1024 x 4
};

// Once per process, before the first page. Thread-safe, and later calls do nothing.
bool install(std::string& why);
// What the glass shows from now on. Null gives the screen back to the game.
void show(std::shared_ptr<const Frame> frame);
// The last picture that was recorded into a command list.
uint64_t copied();
// For the log: what went past while a page was wanted.
std::string seen();

} // namespace screen
