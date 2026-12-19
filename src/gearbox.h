// The player's gearbox: gear, engine speed, idle and limiter, read from the game (build 1.0.2.1 only).
//
// What the game keeps (found by jackonick's Manual-6, GPL; this file is our own code): every vehicle with gears
// has a gearbox object, updated each physics step by the function at RVA 0x5199c60 with rcx = the gearbox,
// xmm1 = throttle, xmm2 / xmm3 = the engine's idle and top speed (rad/s) and the engine's speed now (rad/s) as
// the fifth argument. In the gearbox: +0x28 the gear ratios (f32 each, reverse negative), +0xc4 the engaged
// gear index, +0xcc the wanted one, +0xd4 how many indices, +0xd8 / +0xdc the highest / lowest allowed,
// +0xe4 the reverse index (-1 none), +0xe8 the first forward gear.
//
// Which gearbox is the player's: we look inside the player's vehicle object for a block (or a pointer to one)
// shaped like a gearbox. The gear is then read straight from it. The engine speed is only passed to the update,
// so a small hook on its entry copies the arguments when rcx is the player's gearbox, and jumps on.
#pragma once
#include <cstdint>
#include <string>

namespace gearbox {

struct Reading {
    bool found = false;       // the player's gearbox is known
    bool hasRpm = false;      // the engine speed came in recently
    int gear = 0;             // -1 reverse, 0 neutral, 1.. forward
    int gears = 0;            // forward gears
    float rpm = 0, idleRpm = 0, limitRpm = 0;
};

bool supported();                         // the game build and the code we rely on match
bool attach();                            // installs the engine-speed hook; false if it couldn't (gear still works)
void detach();
// Once a frame from the game's thread, with the player's vehicle (the 16-byte script handle) or nullptr on foot.
Reading update(const void* vehicleHandle);
std::string describe();                   // for the menu: where things stand
std::string takeLog();                    // a line for the log, or ""

}  // namespace gearbox
