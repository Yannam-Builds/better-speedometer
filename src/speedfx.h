// SpeedFX: draws the speedometer on the GPU in its own small window over the game.
// Direct2D on a DirectComposition surface, one thread of its own. The add-on hands it a design and, on every tick,
// a State; SpeedFX animates between the values it gets.
#pragma once
#include <memory>
#include <string>
#include <vector>
#include "hud_design.h"

namespace speedfx {

enum Aside { Stay, ForCall, ForPhone };   // what the game shows in the lower right corner

struct State {
    int aside = Stay;
    bool show = false;            // in a vehicle and the speedometer belongs on screen
    float dim = 1;                // 0..1: fades it, for parking, first person and the hide key
    int units = 1;                // 0 mph, 1 km/h, 2 m/s, 3 kt
    float speed = 0;              // already in display units
    float topSpeed = 240;         // display units
    char vehicleName[48]{};       // shown for a moment after getting in
    float vehicleNameAlpha = 0;
    char result[48]{};            // the launch time
    float resultAlpha = 0;
    bool hasRpm = false;          // false: the dial follows the speed instead
    float rpm = 0, idleRpm = 800, redlineRpm = 6500, limitRpm = 7000;
    bool hasGear = false;
    int gear = 0;                 // -1 reverse, 0 neutral, 1.. forward
    float throttle = 0, brake = 0;
    bool handbrake = false, abs = false, skid = false, offroad = false;
    bool highBeam = false, hazard = false, locked = false, hood = false, trunk = false, checkEngine = false;
    bool blinkLeft = false, blinkRight = false;
    bool lamps = true;            // this vehicle has dashboard lamps
    bool sweep = true, shiftLights = true, perfectShift = true;
    float sway = 1;               // how much G-force moves it, 0 = off
    float latG = 0, lonG = 0;     // + right turn, + speeding up
    bool electric = false, kers = false;
    float fuel = 1, nos = 1;      // 0..1
    bool showFuel = true, showNos = true, nosActive = false;
    float health = 1;
    float damage = 0;             // cracks in the gear glass, 0..1
    int crashes = 0;              // goes up with every hard hit: a short red flash
    bool atTop = false;           // at the vehicle's top speed: the number flickers
    float pitch = 0, roll = 0, heading = 0;   // degrees; heading 0 = north, clockwise
    float altitude = 0, climb = 0;            // in feet or metres
    bool feet = true;
    float driftX = 0, driftY = 0;
    float grade = 0;              // the slope of the road, degrees up
    float leanLeft = 0, leanRight = 0;
    bool waypoint = false;
    float waypointTurn = 0, waypointDist = 0;
    float trip = 0, average = 0, range = 0, launch = 0, best = 0;   // display units
    bool daylight = false;        // by day: deeper shadows
    unsigned accent = 0;          // 0xRRGGBB, 0: the design's own colours
    float opacity = 1;
};

bool start();
void stop();
bool running();
void update(const State& state);
void setDesign(std::shared_ptr<const hud::Design> design);
std::vector<std::string> takeLog();

// Draws one frame of a design into a PNG, over a picture or a plain backdrop. For checks and the README; no window needed.
bool renderFrame(const hud::Design& design, const State& state, float shiftAge, double time, unsigned width, unsigned height,
                 const wchar_t* pngPath, std::string* error = nullptr);

}  // namespace speedfx
