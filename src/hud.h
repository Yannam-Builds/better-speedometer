// Draws a design with Direct2D. The parts and their numbers are the ones Speedo Studio draws, so both look the same.
#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <memory>
#include <string>
#include "hud_design.h"

namespace hud {

// Everything a part may show. Angles in degrees.
struct World {
    double t = 0;                                       // seconds
    float rpm = 0, red = .875f, limit = 1;              // the needle, the red line and the rev limiter, 0..1 of the dial
    bool hasRpm = true;                                 // false: the dial follows the speed
    float dialMax = 8;                                  // the dial's last number: thousands of rpm, or a speed
    int dialNumbers = 8;                                // numbered marks after zero
    float rpmNow = 0;
    float speed = 0, top = 240, fuel = 1, nos = 1, throttle = 0, brake = 0, health = 1;
    bool hasFuel = true, hasNos = true, nosOn = false, ev = false, kers = false;
    bool hasGear = true;
    int gear = 1, shiftDir = 1;
    float shiftAge = 9, perfect = 0;                    // seconds since the shift, 1..0 after a perfect one
    bool shiftFlash = true, shiftLights = true;
    float blinkPhase = 0;                               // turns of the shift light flash
    bool left = false, right = false;                   // turn signals, lit at this moment
    bool park = false, beam = false, hazard = false, engine = false, lock = false, skid = false, trunk = false, hood = false, abs = false, offroad = false;
    bool carLamps = true;
    float roll = 0, pitch = 0, heading = 0, alt = 0, climb = 0, grade = 0, latG = 0, lonG = 0, driftX = 0, driftY = 0;
    float leanLeft = 0, leanRight = 0;
    float wheelTurn = 0, spin = 0;
    float crash = 0, damage = 0;                        // red flash, cracks in the gear glass
    bool atTop = false;
    bool waypoint = false;
    float waypointTurn = 0, waypointDist = 0;           // degrees right of straight ahead, metres
    float trip = 0, average = 0, range = 0, launch = 0, best = 0;
    bool miles = false;                                 // distances in miles
    bool feet = true;                                   // heights in feet
    const char* unit = "km/h";
    const char* vehicle = "";
    bool day = false;                                   // deeper shadows against a bright sky
    unsigned accent = 0;                                // 0: the design's own
    unsigned hot = 0;
};

void closeText();   // once, when the add-on stops

class Painter {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    Painter();
    ~Painter();
    void init(ID2D1DeviceContext* dc, ID2D1Factory1* factory);
    void release();
    // toPixels: from the 1920 x 1080 design screen to the target, whose size is width x height pixels at 96 dpi.
    void paint(const Design& design, const World& world, const D2D1_MATRIX_3X2_F& toPixels, unsigned width, unsigned height, float alpha);
    // One line of text on a small dark plate, for the vehicle's name and the launch time.
    void banner(const std::string& text, float x, float y, float room, const D2D1_MATRIX_3X2_F& toPixels, float alpha);   // from x to the right, at most `room` wide
};

}  // namespace hud
