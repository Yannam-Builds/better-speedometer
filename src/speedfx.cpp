// SpeedFX: the Better Speedometer's own window over the game, its thread and everything that moves.
// One thread owns the window and every graphics object; the add-on only hands it a State and a design. hud_draw.cpp draws.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dcomp.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "hud.h"
#include "speedfx.h"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace speedfx {
namespace {

constexpr double never = std::numeric_limits<double>::infinity();
constexpr float kMargin = 104;                    // room around a design for its glow, the sway and the way it slides in

// ---- shared with the add-on's thread ---------------------------------------------------------------------------------
std::mutex g_lock;
State g_pending;
bool g_hasState = false;
std::shared_ptr<const hud::Design> g_design;
bool g_everSent = false;
std::atomic<double> g_lastUpdateTime{0};
HANDLE g_wake = nullptr;
std::thread g_thread;
std::atomic<bool> g_quit{false}, g_alive{false};
std::mutex g_logLock;
std::vector<std::string> g_log;

void say(const char* fmt, ...) {
    char line[300];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    std::lock_guard<std::mutex> guard(g_logLock);
    if (g_log.size() < 64) g_log.emplace_back(std::string("better speedometer: ") + line);
}

struct GraphicsError : std::runtime_error {
    HRESULT code;
    GraphicsError(HRESULT result, const std::string& message) : std::runtime_error(message), code(result) {}
};
bool lostDevice(HRESULT hr) { return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET || hr == D2DERR_RECREATE_TARGET; }
void check(HRESULT hr, const char* stage) {
    if (SUCCEEDED(hr)) return;
    char code[20]{};
    snprintf(code, sizeof(code), " (0x%08lx)", static_cast<unsigned long>(hr));
    throw GraphicsError(hr, std::string(stage) + code);
}
double clockNow() {
    static const double frequency = [] { LARGE_INTEGER n; QueryPerformanceFrequency(&n); return double(n.QuadPart); }();
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return n.QuadPart / frequency;
}
float unit(float x) { return std::clamp(x, 0.f, 1.f); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
float smooth(float t) { t = unit(t); return t * t * (3 - 2 * t); }
float easeInOut(float t) { t = unit(t); return t < .5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2; }
float finite(float v, float lo, float hi, float fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; }

State sanitize(State s) {
    s.units = std::clamp(s.units, 0, 3);
    s.vehicleName[sizeof s.vehicleName - 1] = s.result[sizeof s.result - 1] = 0;
    for (float* v : {&s.dim, &s.vehicleNameAlpha, &s.resultAlpha, &s.throttle, &s.brake, &s.fuel, &s.nos, &s.health, &s.damage}) *v = finite(*v, 0, 1, 0);
    s.opacity = finite(s.opacity, .1f, 1, 1);
    s.speed = finite(s.speed, 0, 999, 0);
    s.topSpeed = finite(s.topSpeed, 30, 999, 240);
    s.limitRpm = finite(s.limitRpm, 1000, 25000, 7000);
    s.idleRpm = finite(s.idleRpm, 0, s.limitRpm * .8f, 800);
    s.redlineRpm = finite(s.redlineRpm, 0, s.limitRpm, s.limitRpm * .9f);
    s.rpm = finite(s.rpm, 0, s.limitRpm * 1.15f, 0);
    s.gear = std::clamp(s.gear, -1, 12);
    s.sway = finite(s.sway, 0, 2.5f, 1);
    s.latG = finite(s.latG, -4, 4, 0);
    s.lonG = finite(s.lonG, -4, 4, 0);
    s.pitch = finite(s.pitch, -89, 89, 0);
    s.roll = finite(s.roll, -180, 180, 0);
    s.heading = finite(s.heading, -720, 720, 0);
    s.altitude = finite(s.altitude, -999, 99999, 0);
    s.climb = finite(s.climb, -999, 999, 0);
    s.driftX = finite(s.driftX, -1, 1, 0);
    s.driftY = finite(s.driftY, -1, 1, 0);
    s.grade = finite(s.grade, -60, 60, 0);
    s.leanLeft = finite(s.leanLeft, -70, 0, 0);
    s.leanRight = finite(s.leanRight, 0, 70, 0);
    s.waypointTurn = finite(s.waypointTurn, -720, 720, 0);
    s.waypointDist = finite(s.waypointDist, 0, 1e6f, 0);
    for (float* v : {&s.trip, &s.average, &s.range, &s.launch, &s.best}) *v = finite(*v, 0, 1e6f, 0);
    s.accent &= 0xFFFFFFu;
    return s;
}

struct Spring {
    float x = 0, v = 0, target = 0;
    bool active() const { return x != target || v != 0; }
    void reset(float n) { x = target = n; v = 0; }
    void step(double dt, float stiffness, float damping) {
        if (!active()) return;
        int n = (std::max)(1, int(std::ceil(dt * 240)));
        float h = float(dt / n);
        while (n--) { v += (stiffness * (target - x) - damping * v) * h; x += v * h; }
        if (std::abs(target - x) < .0004f && std::abs(v) < .004f) reset(target);
    }
};

// What the dial counts: rpm, or the speed when there is none.
struct Scale {
    bool rpm = false;
    float max = 8;      // its last number: thousands of rpm, or a speed
    int numbers = 8;    // numbered marks after zero
    float red = 1.01f;  // where the red zone starts, 0..1
    float limit = 1;    // the rev limiter, 0..1
    float value = 0;    // where the needle wants to be, 0..1
};
Scale scaleOf(const State& s) {
    Scale k;
    k.rpm = s.hasRpm;
    if (k.rpm) {
        const float limit = std::max(s.limitRpm, 3000.f), top = std::ceil((limit + 200) / 1000) * 1000;
        k.max = top / 1000;
        k.numbers = std::clamp(int(k.max), 3, 20);
        k.red = unit(std::min(s.redlineRpm, limit) / top);
        k.limit = unit(limit / top);
        k.value = unit(s.rpm / top);
    } else {
        const float top = std::max(s.topSpeed, 60.f), step = top > 300 ? 50.f : top > 150 ? 30.f : 20.f;
        k.numbers = std::clamp(int(std::ceil(top / step)), 3, 20);
        k.max = k.numbers * step;
        k.value = unit(s.speed / k.max);
    }
    return k;
}

// ---- the animated values -------------------------------------------------------------------------------------------------
struct Motion {
    Spring asideX, asideY;                                // out of the way of a call or the phone
    Spring needle, limiter, speed, entry, dim, gx, gy, nos, fuel, throttle, pitch, roll, heading, altitude, climb, driftX, driftY, grade, waypoint;
    float nameAge = 0, resultAge = 0;                     // seconds since the name or the launch time came up
    float shiftAge = 9, sweepAge = 9, perfect = 0, crash = 0, blinkPhase = 0, wheel = 0, spin = 0;
    int gear = 0, shiftDir = 1, crashes = 0;
    bool hadGear = false, wasShown = false, wasBlink = false;
    float before = 0;                                     // the revs a moment ago, of the limiter
    double t = 0, blinkStart = 0;

    template <class F> void follow(const State& s, F&& f) {
        f(speed, s.speed, 95, 19); f(nos, s.nos, 180, 24); f(fuel, s.fuel, 90, 18); f(throttle, s.throttle, 200, 26); f(dim, s.dim, 60, 15.5f);
        f(gx, std::clamp(-s.latG * 7.5f * s.sway, -22.f, 22.f), 120, 16); f(gy, std::clamp(s.lonG * 6.5f * s.sway, -18.f, 18.f), 120, 16);
        f(pitch, s.pitch, 180, 24); f(altitude, s.altitude, 120, 20); f(climb, s.climb, 120, 20);
        f(driftX, s.driftX, 140, 22); f(driftY, s.driftY, 140, 22); f(grade, s.grade, 40, 12);
        f(roll, nearest(roll.target, s.roll), 180, 24); f(heading, nearest(heading.target, s.heading), 180, 24); f(waypoint, nearest(waypoint.target, s.waypointTurn), 90, 18);
    }
    static float nearest(float from, float to) { return from + std::remainder(to - from, 360.f); }   // the short way round

    void settle(const State& s) {
        follow(s, [](Spring& q, float v, float, float) { q.reset(v); });
        needle.reset(scaleOf(s).value);
        limiter.reset(0);
        entry.reset(s.show ? 1.f : 0.f);
        gear = s.gear; hadGear = s.hasGear; shiftAge = sweepAge = 9; wasShown = s.show; crashes = s.crashes; crash = perfect = 0;
        wasBlink = false; blinkStart = t; nameAge = resultAge = 9;
    }
    void step(const State& s, double dt) {
        t += dt;
        const float d = float(dt);
        const Scale k = scaleOf(s);
        if (s.show && !wasShown && entry.x < .05f) {
            follow(s, [](Spring& q, float v, float, float) { q.reset(v); });
            crashes = s.crashes;
            if (s.sweep && (k.rpm || k.value < .1f)) { sweepAge = 0; needle.reset(0); }
        }
        wasShown = s.show;
        sweepAge += d;
        nameAge = s.vehicleNameAlpha > .01f ? nameAge + d : 0;
        resultAge = s.resultAlpha > .01f ? resultAge + d : 0;
        entry.target = s.show ? 1.f : 0.f;
        entry.step(dt, 70, 15.5f);
        if (sweepAge < 1.25f) needle.reset(sweepAge < .5f ? easeInOut(sweepAge / .5f) : sweepAge < .62f ? 1 : mix(1, k.value, easeInOut((sweepAge - .62f) / .63f)));
        else { needle.target = k.value; needle.step(dt, 210, 19); }
        asideX.step(dt, 90, 18);
        asideY.step(dt, 90, 18);
        limiter.target = k.rpm && s.rpm >= s.limitRpm * .985f ? 1.f : 0.f;
        limiter.step(dt, 300, 30);
        follow(s, [dt](Spring& q, float v, float stiff, float damp) { q.target = v; q.step(dt, stiff, damp); });

        const float revs = k.rpm ? unit(s.rpm / std::max(s.limitRpm, 1000.f)) : 0;
        if (s.hasGear && (!hadGear || s.gear != gear)) {
            if (hadGear) {
                shiftDir = s.gear > gear ? 1 : -1;
                if (s.perfectShift && shiftDir > 0 && gear >= 1 && before >= .87f && before <= .975f) perfect = 1;
                shiftAge = 0;
            }
            gear = s.gear;
        }
        before = revs;
        hadGear = s.hasGear;
        shiftAge += d;
        perfect = std::max(0.f, perfect - d * 1.2f);
        if (s.crashes != crashes) { crashes = s.crashes; crash = 1; }
        crash = std::max(0.f, crash - d * 1.4f);
        blinkPhase = revs > .84f ? blinkPhase + d * (3 + 15 * unit((revs - .84f) / .13f)) : 0;
        const float perHour = s.units == 0 ? s.speed * 1.609f : s.units == 2 ? s.speed * 3.6f : s.units == 3 ? s.speed * 1.852f : s.speed;
        wheel = std::fmod(wheel + perHour * d * 14, 360.f);
        spin = std::fmod(spin + d * (50 + 330 * needle.x), 360.f);
        const bool blink = s.blinkLeft || s.blinkRight;
        if (blink && !wasBlink) blinkStart = t;
        wasBlink = blink;
    }
    // The game blinks its bulbs itself; if one stays lit, the arrow blinks on its own.
    bool blinkOn() const { const double held = t - blinkStart; return held < .55 || std::fmod(held - .55, .72) >= .36; }
    bool busy(const State& s, bool alive) const {
        if (asideX.active() || asideY.active()) return true;
        if ((s.vehicleNameAlpha > .01f && nameAge < .6f) || (s.resultAlpha > .01f && resultAge < .6f)) return true;
        if (needle.active() || limiter.active() || speed.active() || entry.active() || dim.active() || gx.active() || gy.active() || nos.active() || fuel.active() || throttle.active() ||
            pitch.active() || roll.active() || heading.active() || altitude.active() || climb.active() || driftX.active() || driftY.active() || grade.active() || waypoint.active()) return true;
        if (shiftAge < 1.2f || sweepAge < 1.4f || limiter.x > 0 || perfect > 0 || crash > 0 || blinkPhase > 0) return true;
        return s.show && (alive || s.blinkLeft || s.blinkRight || s.nosActive || s.atTop || entry.x < 1);
    }
};

hud::World worldOf(const State& s, const Motion& m, bool capitals) {
    static const char* const kUnits[2][4] = {{"mph", "km/h", "m/s", "kt"}, {"MPH", "KM/H", "M/S", "KT"}};
    const Scale k = scaleOf(s);
    hud::World w;
    w.t = m.t;
    w.hasRpm = k.rpm; w.dialMax = k.max; w.dialNumbers = k.numbers; w.red = k.red; w.limit = k.limit; w.rpmNow = s.rpm;
    w.rpm = unit(m.needle.x + m.limiter.x * .0065f * float(std::sin(m.t * 61) + .5 * std::sin(m.t * 97)));
    w.speed = std::max(0.f, m.speed.x); w.top = s.topSpeed; w.unit = kUnits[capitals][s.units];
    w.fuel = unit(m.fuel.x); w.nos = unit(m.nos.x); w.throttle = unit(m.throttle.x); w.brake = s.brake; w.health = s.health;
    w.hasFuel = s.showFuel; w.hasNos = s.showNos; w.nosOn = s.nosActive; w.ev = s.electric; w.kers = s.kers;
    w.hasGear = s.hasGear; w.gear = m.gear; w.shiftDir = m.shiftDir; w.shiftAge = m.shiftAge; w.perfect = m.perfect;
    w.shiftLights = s.shiftLights; w.blinkPhase = m.blinkPhase;
    w.left = s.blinkLeft && m.blinkOn(); w.right = s.blinkRight && m.blinkOn(); w.hazard = s.hazard;
    w.park = s.handbrake; w.beam = s.highBeam; w.engine = s.checkEngine; w.lock = s.locked; w.skid = s.skid; w.trunk = s.trunk; w.hood = s.hood; w.abs = s.abs; w.offroad = s.offroad; w.carLamps = s.lamps;
    w.roll = std::remainder(m.roll.x, 360.f); w.pitch = m.pitch.x; w.heading = std::fmod(std::fmod(m.heading.x, 360.f) + 360.f, 360.f);
    w.alt = m.altitude.x; w.climb = m.climb.x; w.feet = s.feet; w.grade = m.grade.x; w.latG = s.latG; w.lonG = s.lonG; w.driftX = m.driftX.x; w.driftY = m.driftY.x;
    w.leanLeft = s.leanLeft; w.leanRight = s.leanRight; w.wheelTurn = m.wheel; w.spin = m.spin;
    w.crash = m.crash; w.damage = s.damage; w.atTop = s.atTop;
    w.waypoint = s.waypoint; w.waypointTurn = m.waypoint.x; w.waypointDist = s.waypointDist;
    w.trip = s.trip; w.average = s.average; w.range = s.range; w.launch = s.launch; w.best = s.best; w.miles = s.units == 0;
    w.vehicle = s.vehicleName; w.day = s.daylight; w.accent = s.accent;
    return w;
}

// Where a design is on the 1920 x 1080 screen, with its own move and size, and a margin.
hud::Box placeOf(const hud::Design& d, float margin, bool shadows = true) {
    hud::Box b = hud::bounds(d, shadows);
    if (const hud::Json* r = d.data.get("root")) {
        const float z = std::clamp(r->num("s", 1), .1f, 8.f), px = r->num("px"), py = r->num("py");
        b = {(b.x - px) * z + px + r->num("x"), (b.y - py) * z + py + r->num("y"), b.w * z, b.h * z};
    }
    return {b.x - margin, b.y - margin, b.w + margin * 2, b.h + margin * 2};
}
// Where to go while the game shows something in the lower right corner: up over a call's card, left of the phone.
struct Shift { float x = 0, y = 0; };
Shift asideFor(const hud::Design& d, int why) {
    if (why == Stay) return {};
    const hud::Box b = placeOf(d, 0, false);
    const float cardTop = 960, cardLeft = 1478, phoneTop = 460, phoneLeft = 1462;
    const bool phone = why == ForPhone;
    if (b.x + b.w < (phone ? phoneLeft : cardLeft) || b.y + b.h < (phone ? phoneTop : cardTop)) return {};
    const Shift up{0, cardTop - 8 - (b.y + b.h)}, left{(phone ? phoneLeft : cardLeft) - 12 - (b.x + b.w), 0};
    return !phone && b.y + up.y > 8 ? up : left;
}
bool alwaysMoves(const hud::Design& d) {
    for (const auto& e : d.parts()) { const std::string t = e.str("t"); if (!e.on("off") && (t == "sea" || t == "rotor" || t == "horizon" || t == "wheel")) return true; }
    return false;
}
void paintAll(hud::Painter& painter, const hud::Design& d, const State& s, const Motion& m, const D2D1_MATRIX_3X2_F& toPixels, unsigned w, unsigned h) {
    const float shown = unit(m.entry.x), alpha = smooth(shown) * unit(m.dim.x) * s.opacity;
    if (alpha <= .004f) return;
    const auto view = Matrix3x2F::Translation(m.gx.x + m.asideX.x, m.gy.x + m.asideY.x + (1 - smooth(shown)) * 26) * toPixels;
    const hud::World world = worldOf(s, m, d.classic);
    painter.paint(d, world, view, w, h, alpha);
    const hud::Box b = placeOf(d, 0, false);
    const bool below = b.y < 90;                          // no room for two lines above it
    float y = below ? b.y + b.h + 42 : b.y - 18;
    const float next = below ? 38.f : -38.f, x = std::max(b.x, 12.f), room = std::max(b.w, 280.f);
    // Both slide in from the left and fade where they are.
    auto slide = [&](const char* text, float age, float a) {
        const float left = 1 - unit(age / .55f), in = 1 - left * left * left * left;
        painter.banner(text, x - 88 * (1 - in), y, room, view, alpha * a * unit(age / .3f));
        y += next;
    };
    if (s.resultAlpha > .01f) slide(s.result, m.resultAge, s.resultAlpha);
    if (s.vehicleNameAlpha > .01f) slide(s.vehicleName, m.nameAge, s.vehicleNameAlpha);
}

// ---- the game's window -------------------------------------------------------------------------------------------------
LRESULT CALLBACK windowProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCHITTEST: return HTTRANSPARENT;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATEANDEAT;
        case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
HINSTANCE self() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&windowProc), &module);
    return module;
}
HWND findGame(HWND own) {
    struct Search { DWORD pid; HWND own, best; long area; bool sga; } s{GetCurrentProcessId(), own, nullptr, 0, false};
    EnumWindows([](HWND h, LPARAM l) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(l);
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != s.pid || h == s.own || !IsWindowVisible(h)) return TRUE;
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (!_wcsicmp(cls, L"SpeedFXDial") || !_wcsicmp(cls, L"ViceFXCard")) return TRUE;
        RECT r{};
        if (!GetClientRect(h, &r)) return TRUE;
        const long area = (r.right - r.left) * (r.bottom - r.top);
        const bool sga = !_wcsicmp(cls, L"sgaWindowClass");
        if ((sga && !s.sga) || (sga == s.sga && area > s.area)) { s.best = h; s.area = area; s.sga = sga; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&s));
    return s.area > 0 ? s.best : nullptr;
}

class Renderer {
    HWND hwnd = nullptr, game = nullptr;
    HANDLE timer = nullptr;
    UINT pxW = 0, pxH = 0;
    bool shown = false, rebuilding = false, dirty = true;
    double recoverAt = 0, nextPlace = 0, lastStep = 0, lastFrame = -never;
    double statFrom = 0, drawTime = 0;
    int frames = 0;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> immediate;
    // Not a swap chain: ViceHook hooks Present for the whole process and takes every one for the game's, so each frame of
    // ours made it throw away and rebuild what it draws with.
    ComPtr<ID3D11Texture2D> picture;        // drawn on
    ComPtr<IDCompositionSurface> surface;   // shown
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> windowTarget;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<ID2D1Bitmap1> target;
    hud::Painter painter;
    std::shared_ptr<const hud::Design> design;
    bool lively = false;                    // the design has parts that never stand still
    D2D1_MATRIX_3X2_F toPixels = Matrix3x2F::Identity();
    Motion motion;
    State st;
    bool hasState = false;
    double staleUntil = 0;
    int failures = 0;
    bool asideMoving = false;

    void makeWindow() {
        WNDCLASSW wc{};
        wc.lpfnWndProc = windowProc;
        wc.hInstance = self();
        wc.lpszClassName = L"SpeedFXDial";
        if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) check(HRESULT_FROM_WIN32(GetLastError()), "RegisterClass");
        hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            wc.lpszClassName, L"Better Speedometer", WS_POPUP, 0, 0, 1, 1, game, nullptr, wc.hInstance, nullptr);
        if (!hwnd) check(HRESULT_FROM_WIN32(GetLastError()), "CreateWindowEx");
        SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
    }
    bool place() {
        if (!game || !IsWindow(game)) game = findGame(hwnd);
        if (!game || IsIconic(game)) return false;
        if (hwnd && reinterpret_cast<HWND>(GetWindowLongPtrW(hwnd, GWLP_HWNDPARENT)) != game)
            SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(game));
        RECT client{};
        POINT origin{0, 0};
        if (!GetClientRect(game, &client) || !ClientToScreen(game, &origin)) return false;
        const float W = float(client.right), H = float(client.bottom);
        if (W < 200 || H < 150) return false;
        // Designs are made for 1920 x 1080. On other shapes of screen they keep their distance to the nearest edge.
        const hud::Box home = placeOf(*design, kMargin);
        hud::Box box = home;
        const float edge = box.x + box.w / 2;
        // While it moves aside, the window holds both places.
        for (const float dx : {motion.asideX.x, motion.asideX.target}) for (const float dy : {motion.asideY.x, motion.asideY.target}) {
            const float x1 = std::max(box.x + box.w, home.x + home.w + dx), y1 = std::max(box.y + box.h, home.y + home.h + dy);
            box.x = std::min(box.x, home.x + dx); box.y = std::min(box.y, home.y + dy); box.w = x1 - box.x; box.h = y1 - box.y;
        }
        const float u = H / 1080, mid = edge, left = mid > 1200 ? W - 1920 * u : mid < 720 ? 0 : W / 2 - 960 * u;
        const int x0 = int(std::floor(std::clamp(left + box.x * u, 0.f, W - 16))), y0 = int(std::floor(std::clamp(box.y * u, 0.f, H - 16)));
        const UINT w = UINT(std::max(16.f, std::ceil(std::min(W, left + (box.x + box.w) * u)) - x0)), h = UINT(std::max(16.f, std::ceil(std::min(H, (box.y + box.h) * u)) - y0));
        toPixels = Matrix3x2F::Scale(u, u) * Matrix3x2F::Translation(left - x0, -float(y0));
        if (w != pxW || h != pxH) { pxW = w; pxH = h; if (picture) { bindTarget(); dirty = true; } }
        const int x = origin.x + x0, y = origin.y + y0;
        RECT now{};
        GetWindowRect(hwnd, &now);
        if (now.left != x || now.top != y || UINT(now.right - now.left) != pxW || UINT(now.bottom - now.top) != pxH)
            SetWindowPos(hwnd, nullptr, x, y, int(pxW), int(pxH), SWP_NOACTIVATE | SWP_NOZORDER);
        return true;
    }
    void setShown(bool on) {
        if (on == shown) return;
        shown = on;
        ShowWindow(hwnd, on ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (on) dirty = true;
    }
    void bindTarget() {
        dc->SetTarget(nullptr);
        target.Reset(); surface.Reset(); picture.Reset();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = pxW; desc.Height = pxH; desc.MipLevels = desc.ArraySize = 1; desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        check(d3d->CreateTexture2D(&desc, nullptr, &picture), "Create dial picture");
        check(comp->CreateSurface(pxW, pxH, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED, &surface), "Create composition surface");
        check(visual->SetContent(surface.Get()), "Set composition content");
        ComPtr<IDXGISurface> canvas;
        check(picture.As(&canvas), "Get dial picture");
        const auto props = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        check(dc->CreateBitmapFromDxgiSurface(canvas.Get(), &props, &target), "Create Direct2D target");
        dc->SetTarget(target.Get());
        dc->SetDpi(96, 96);
    }
    HRESULT showPicture() {
        ComPtr<ID3D11Texture2D> place;
        POINT at{};
        HRESULT hr = surface->BeginDraw(nullptr, IID_PPV_ARGS(&place), &at);
        if (FAILED(hr)) return hr;
        const D3D11_BOX all{0, 0, 0, pxW, pxH, 1};
        immediate->CopySubresourceRegion(place.Get(), 0, UINT(at.x), UINT(at.y), 0, picture.Get(), 0, &all);
        hr = surface->EndDraw();
        return FAILED(hr) ? hr : comp->Commit();
    }
    void gpu() {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate);
        if (FAILED(hr)) check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate), "Create D3D11 device");
        ComPtr<IDXGIDevice> dxgi;
        check(d3d.As(&dxgi), "Query DXGI device");
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "Create D2D factory");
        ComPtr<ID2D1Device> device;
        check(factory->CreateDevice(dxgi.Get(), &device), "Create D2D device");
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc), "Create D2D context");
        check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&comp)), "Create DirectComposition device");
        check(comp->CreateTargetForHwnd(hwnd, TRUE, &windowTarget), "Create composition target");
        check(comp->CreateVisual(&visual), "Create composition visual");
        check(windowTarget->SetRoot(visual.Get()), "Set composition root");
        bindTarget();
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        painter.init(dc.Get(), factory.Get());
    }
    void releaseGraphics() noexcept {
        painter.release();
        if (dc) dc->SetTarget(nullptr);
        if (visual) visual->SetContent(nullptr);
        if (windowTarget) windowTarget->SetRoot(nullptr);
        if (comp) comp->Commit();
        if (immediate) { immediate->ClearState(); immediate->Flush(); }
        target.Reset(); dc.Reset(); factory.Reset();
        visual.Reset(); windowTarget.Reset(); surface.Reset(); picture.Reset(); comp.Reset();
        immediate.Reset(); d3d.Reset();
    }
    void scheduleRecovery(HRESULT hr, const char* source) noexcept {
        say("graphics device lost in %s (0x%08lx), rebuilding", source, static_cast<unsigned long>(hr));
        releaseGraphics();
        rebuilding = true;
        recoverAt = clockNow();
    }
    void recover() noexcept {
        try {
            gpu();
            rebuilding = false;
            dirty = true;
            say("graphics rebuilt");
        } catch (const GraphicsError& e) {
            releaseGraphics();
            recoverAt = clockNow() + 1;
            say("rebuild failed: %s, retrying", e.what());
        }
    }
    State drawn;
    HRESULT draw() {
        dc->BeginDraw();
        dc->Clear(ColorF(0, 0.f));
        try {
            paintAll(painter, *design, drawn, motion, toPixels, pxW, pxH);
            failures = 0;
        } catch (const std::exception& e) {
            say("%s", e.what());
            dc->EndDraw();
            return ++failures < 5 ? D2DERR_RECREATE_TARGET : E_FAIL;   // start over with new graphics, but not forever
        }
        dc->SetTransform(Matrix3x2F::Identity());
        return dc->EndDraw();
    }
    void waitUntil(double wake, bool wakeOnUpdate = true) {
        const double delay = wake - clockNow();
        if (delay <= 0) return;
        HANDLE handles[2]{};
        DWORD count = 0;
        if (wakeOnUpdate) handles[count++] = g_wake;
        DWORD timeout = INFINITE;
        if (std::isfinite(delay)) {
            timeout = DWORD(std::clamp(std::ceil(delay * 1000), 1., 1000.));
            if (timer) {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>((std::max)(1., delay * 10000000));
                if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) {
                    handles[count++] = timer;
                    timeout = INFINITE;
                }
            }
        }
        MsgWaitForMultipleObjectsEx(count, handles, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

public:
    ~Renderer() {
        releaseGraphics();
        if (timer) CloseHandle(timer);
        if (hwnd) DestroyWindow(hwnd);
        UnregisterClassW(L"SpeedFXDial", self());
    }
    void run() {
        constexpr double period = 1. / 60;
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
        lastStep = statFrom = clockNow();
        bool graphicsUp = false;
        while (!g_quit) {
            MSG msg{};
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
            const double now = clockNow();
            bool layoutChanged = false;
            double lastNews = 0;
            try {
                {
                    std::lock_guard<std::mutex> guard(g_lock);
                    if (g_hasState) {
                        layoutChanged = !hasState || g_pending.show != st.show;
                        if (!hasState) {
                            State off = g_pending;
                            off.show = false;
                            motion.settle(off);
                            hasState = true;
                        }
                        st = g_pending;
                        g_hasState = false;
                        dirty = true; // Keep a pending redraw even if the frame deadline hasn't arrived.
                    }
                    if (g_design != design && g_design) { design = g_design; lively = alwaysMoves(*design); layoutChanged = dirty = true; }
                }
                lastNews = g_lastUpdateTime.load(std::memory_order_relaxed);
                const bool stale = hasState && now - lastNews > .35;
                if (stale) staleUntil = now + .6;
                const bool visible = hasState && st.show && !stale && design;
                if (!visible && !shown) {
                    lastStep = now;
                    waitUntil(never);
                    continue;
                }

                if (!graphicsUp) {
                    if (!hwnd) {
                        game = findGame(nullptr);
                        if (!game) { waitUntil(std::min(now + .5, lastNews + .35)); continue; }
                        makeWindow();
                    }
                    if (!place()) { waitUntil(std::min(now + .5, lastNews + .35)); continue; }
                    gpu();
                    graphicsUp = true;
                    nextPlace = now + .25;
                    layoutChanged = false;
                    setShown(true);
                    say("dial ready (%ux%u px)", pxW, pxH);
                }
                if (rebuilding) {
                    if (now >= recoverAt) recover();
                    if (rebuilding) { waitUntil(recoverAt); continue; }
                }
                {
                    const Shift to = asideFor(*design, st.show ? st.aside : int(Stay));
                    if (to.x != motion.asideX.target || to.y != motion.asideY.target) {
                        if (motion.entry.x < .05f) { motion.asideX.reset(to.x); motion.asideY.reset(to.y); }
                        motion.asideX.target = to.x; motion.asideY.target = to.y;
                        layoutChanged = dirty = asideMoving = true;
                    } else if (asideMoving && !motion.asideX.active() && !motion.asideY.active()) { asideMoving = false; layoutChanged = true; }
                }
                // Visible overlays still track game-window placement at 4 Hz.
                if (now >= nextPlace || layoutChanged) {
                    nextPlace = now + .25;
                    const bool where = place();
                    setShown(where && (visible || motion.entry.x > 0 || motion.entry.active()));
                }
            } catch (const GraphicsError& e) {
                if (graphicsUp && lostDevice(e.code)) { scheduleRecovery(e.code, e.what()); continue; }
                throw;
            }
            const bool stale = now - lastNews > .35;
            State eff = st;
            if (stale) eff.show = false;
            else if (now < staleUntil) eff.sweep = false;
            if (!shown) { lastStep = now; waitUntil(std::min(nextPlace, lastNews + .35)); continue; }
            const bool busy = dirty || motion.busy(eff, lively) || eff.show != motion.wasShown;
            const double renderAt = lastFrame + period;
            const double idleUntil = stale ? nextPlace : std::min(nextPlace, lastNews + .35);
            if (busy && now >= renderAt) {
                const double real = now - lastStep;
                motion.step(eff, real > .1 ? 1. / 60 : std::max(0., real));
                lastStep = now;
                const double t0 = clockNow();
                this->drawn = eff;
                const HRESULT drawResult = draw();
                if (FAILED(drawResult)) {
                    if (lostDevice(drawResult)) { scheduleRecovery(drawResult, "EndDraw"); continue; }
                    say("drawing stopped (0x%08lx)", static_cast<unsigned long>(drawResult));
                    return;
                }
                const HRESULT hr = showPicture();
                if (FAILED(hr)) {
                    if (lostDevice(hr)) { scheduleRecovery(hr, "Show"); continue; }
                    say("showing stopped (0x%08lx)", static_cast<unsigned long>(hr));
                    return;
                }
                drawTime += clockNow() - t0;
                ++frames;
                lastFrame = now;
                dirty = false;
                if (!eff.show && !motion.entry.active() && motion.entry.x <= 0) setShown(false);
                if (now - statFrom > 10) {
                    say("%d frames in %.0f s, %.2f ms each to draw", frames, now - statFrom, frames ? drawTime * 1000 / frames : 0.);
                    statFrom = now; frames = 0; drawTime = 0;
                }
            } else {
                if (!busy) lastStep = now;
                waitUntil(busy ? renderAt : idleUntil, !busy);
            }
        }
    }
};

void threadMain() {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    try {
        Renderer r;
        r.run();
    } catch (const std::exception& e) {
        say("dial stopped: %s", e.what());
    } catch (...) {
        say("dial stopped");
    }
    if (SUCCEEDED(co)) CoUninitialize();
    g_alive = false;
}

// ---- shared offscreen PNG writer helper ----
void writePng(IWICImagingFactory* wic, const wchar_t* path, UINT W, UINT H, const D2D1_MAPPED_RECT& mapped) {
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream), "Create stream");
    check(stream->InitializeFromFilename(path, GENERIC_WRITE), "Open PNG");
    ComPtr<IWICBitmapEncoder> enc;
    check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc), "Create PNG encoder");
    check(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Init encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    check(enc->CreateNewFrame(&frame, nullptr), "New frame");
    check(frame->Initialize(nullptr), "Init frame");
    check(frame->SetSize(W, H), "Frame size");
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&pf), "Frame format");
    std::vector<BYTE> rows(size_t(W) * 4 * H);          // PNG wants colours that aren't multiplied by their alpha
    for (UINT y = 0; y < H; ++y) for (UINT x = 0; x < W; ++x) {
        const BYTE* from = mapped.bits + size_t(y) * mapped.pitch + x * 4;
        BYTE* to = &rows[(size_t(y) * W + x) * 4];
        for (int k = 0; k < 3; ++k) to[k] = from[3] ? BYTE(std::min(255, from[k] * 255 / from[3])) : 0;
        to[3] = from[3];
    }
    check(frame->WritePixels(H, W * 4, UINT(rows.size()), rows.data()), "Write pixels");
    check(frame->Commit(), "Commit frame");
    check(enc->Commit(), "Commit PNG");
}

}  // namespace

bool start() {
    if (g_alive) return true;
    if (g_thread.joinable()) g_thread.join();
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_wake) return false;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_everSent = false;
        g_hasState = false;
    }
    g_quit = false;
    g_alive = true;
    try { g_thread = std::thread(threadMain); }
    catch (...) { g_alive = false; return false; }
    return true;
}

void stop() {
    g_quit = true;
    if (g_wake) SetEvent(g_wake);
    if (g_thread.joinable()) g_thread.join();
    if (g_wake) { CloseHandle(g_wake); g_wake = nullptr; }
    hud::closeText();
    g_alive = false;
}

bool running() { return g_alive; }
void setDesign(std::shared_ptr<const hud::Design> design) {
    { std::lock_guard<std::mutex> guard(g_lock); g_design = std::move(design); }
    if (g_wake) SetEvent(g_wake);
}

void update(const State& raw) {
    const double now = clockNow();
    const double previous = g_lastUpdateTime.exchange(now, std::memory_order_relaxed);
    const State clean = raw.show ? sanitize(raw) : State{};
    bool wake = false;
    {
        std::lock_guard<std::mutex> guard(g_lock);
        if (!g_everSent || (clean.show && now - previous > .35) || (clean.show ? std::memcmp(&clean, &g_pending, sizeof clean) != 0 : g_pending.show)) {
            if (!clean.show && g_everSent) g_pending.show = false;   // fades out with the last values
            else std::memcpy(&g_pending, &clean, sizeof clean);
            wake = !g_hasState;
            g_hasState = g_everSent = true;
        }
    }
    if (wake && g_wake) SetEvent(g_wake);
}

std::vector<std::string> takeLog() {
    std::lock_guard<std::mutex> guard(g_logLock);
    std::vector<std::string> out;
    out.swap(g_log);
    return out;
}

bool renderFrame(const hud::Design& design, const State& state, float shiftAge, double time, unsigned W, unsigned H, const wchar_t* pngPath, std::string* error) {
    try {
        ComPtr<ID3D11Device> d3d;
        ComPtr<ID3D11DeviceContext> imm;
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &imm)))
            check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &imm), "Create D3D11 device");
        ComPtr<IDXGIDevice> dxgi;
        check(d3d.As(&dxgi), "Query DXGI");
        ComPtr<ID2D1Factory1> factory;
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "Create D2D factory");
        ComPtr<ID2D1Device> device;
        check(factory->CreateDevice(dxgi.Get(), &device), "Create D2D device");
        ComPtr<ID2D1DeviceContext> dc;
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc), "Create D2D context");
        const auto fmt = PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
        ComPtr<ID2D1Bitmap1> canvas, readback;
        const auto p1 = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, fmt), p2 = BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, fmt);
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p1, &canvas), "Create canvas");
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p2, &readback), "Create readback");
        hud::Painter painter;
        painter.init(dc.Get(), factory.Get());
        dc->SetTarget(canvas.Get());
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        const State s = sanitize(state);
        Motion m;
        m.t = time;
        m.settle(s);
        m.shiftAge = shiftAge;
        if (shiftAge < 1) m.nameAge = shiftAge;             // a still of the name halfway in
        m.spin = 20; m.wheel = 30;
        dc->BeginDraw();
        dc->Clear(ColorF(0, 0.f));
        const float u = H / 1080.f;
        paintAll(painter, design, s, m, Matrix3x2F::Scale(u, u), W, H);
        check(dc->EndDraw(), "Draw frame");
        check(readback->CopyFromBitmap(nullptr, canvas.Get(), nullptr), "Copy frame");
        D2D1_MAPPED_RECT mapped{};
        check(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "Map frame");
        ComPtr<IWICImagingFactory> wic;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)), "Create WIC");
        writePng(wic.Get(), pngPath, W, H, mapped);
        readback->Unmap();
        painter.release();
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

}  // namespace speedfx
