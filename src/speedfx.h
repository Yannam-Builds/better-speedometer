// SpeedFX: the Better Speedometer's dial, drawn on the GPU in its own small window over the game.
// Same engine as ViceWave's animated card: Direct2D on a DirectComposition swap chain, one thread of its own.
// The add-on fills a State on its tick and calls update(); SpeedFX animates between the values it gets.
#pragma once
#include <string>
#include <vector>

namespace speedfx {

enum Theme { Apex = 0, NightSprint = 1, Reference = 2, Telemetry = 3, ThemeCount = 4 };
enum Style { Analog = 0, Digital = 1 };

struct State {
    bool show = false;          // in a vehicle and the dial belongs on screen
    int theme = Apex;
    int style = Analog;
    float speed = 0;            // already in display units
    int units = 1;              // 0 mph, 1 km/h, 2 m/s (label only)
    bool hasRpm = false;        // false: the dial and bar follow speed instead
    float rpm = 0;              // engine speed now
    float idleRpm = 800;
    float redlineRpm = 6500;    // where the red zone starts
    float limitRpm = 7000;      // the engine's top speed (rev limiter)
    float topSpeed = 240;       // display units; used when there's no RPM
    bool hasGear = false;
    int gear = 0;               // -1 reverse, 0 neutral, 1.. forward
    bool abs = false, tcs = false, stm = false;
    bool assists = true;        // draw the ABS / TCS / STM labels
    bool sweep = true;          // needle sweep when the dial comes on
    unsigned accent = 0xFF2D7A; // red zone, gear ring and shift arc colour (0xRRGGBB)
    float opacity = 1;          // 0.1 .. 1
    float x = 100, y = 100;     // percent of the free space in the game window
    float size = 100;           // percent
};

bool start();
void stop();
bool running();
void update(const State& state);
std::vector<std::string> takeLog();

// Draws reference sheets (4 states x analog/digital) for one theme into a PNG. For design checks; no window needed.
bool renderSheet(int theme, const wchar_t* pngPath, std::string* error = nullptr);

// Records all four themes side by side in one style as numbered PNG frames (frame-0000.png ...), driven by `drive`
// (the State at time t). For the README's animation; no window needed.
bool recordGrid(int style, double seconds, int fps, float scale, State (*drive)(double t), const wchar_t* folder,
                std::string* error = nullptr);

}  // namespace speedfx
