// SpeedFX demo: a fake game window and a pretend drive, for trying the designs without the game.
//   speedfx_demo.exe                       live. Left/Right: design, D: day, H: hide, B: waypoint, X: crash, C: call or phone, +/-: size, arrows with Shift: move
//   speedfx_demo.exe --design 21           start on a design (its id or its place in the list)
//   speedfx_demo.exe --seconds 40          quit after that long
//   speedfx_demo.exe --file my.json        also load the designs of a Speedo Studio file
//   speedfx_demo.exe --frames <folder>     write every design as a transparent 1920 x 1080 PNG and quit
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include "speedfx.h"
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

static std::vector<hud::Design> g_designs;
static int g_at = 0;
static bool g_hidden = false, g_day = false, g_point = true;
static int g_crashes = 0, g_aside = 0;

static void use(int i) {
    g_at = (i + int(g_designs.size())) % int(g_designs.size());
    speedfx::setDesign(std::make_shared<hud::Design>(g_designs[g_at]));
    printf("%s  %s\n", g_designs[g_at].id.c_str(), g_designs[g_at].name.c_str());
}
static void nudge(const char* key, double by) {
    hud::Json root = *g_designs[g_at].data.get("root");
    root.set(key, hud::Json(root.num(key) + by));
    g_designs[g_at].data.set("root", root);
    use(g_at);
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_KEYDOWN: {
            const bool shift = GetKeyState(VK_SHIFT) < 0;
            if (w == VK_RIGHT) { if (shift) nudge("x", 20); else use(g_at + 1); }
            if (w == VK_LEFT) { if (shift) nudge("x", -20); else use(g_at - 1); }
            if (w == VK_UP) nudge("y", -20);
            if (w == VK_DOWN) nudge("y", 20);
            if (w == VK_OEM_PLUS || w == VK_ADD) nudge("s", .05);
            if (w == VK_OEM_MINUS || w == VK_SUBTRACT) nudge("s", -.05);
            if (w == 'H') g_hidden = !g_hidden;
            if (w == 'D') { g_day = !g_day; InvalidateRect(h, nullptr, FALSE); }
            if (w == 'B') g_point = !g_point;
            if (w == 'X') ++g_crashes;
            if (w == 'C') g_aside = (g_aside + 1) % 3;
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            for (int y = 0; y < r.bottom; y += 4) {
                const float t = float(y) / std::max<LONG>(1, r.bottom);
                HBRUSH b = CreateSolidBrush(g_day ? RGB(int(150 + 40 * t), int(185 + 10 * t), int(215 - 50 * t)) : RGB(int(58 - 30 * t), int(62 - 32 * t), int(74 - 36 * t)));
                RECT band{0, y, r.right, y + 4};
                FillRect(dc, &band, b);
                DeleteObject(b);
            }
            EndPaint(h, &ps);
            return 0;
        }
        case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- the car --------------------------------------------------------------------------------------------------------------
struct Car {
    // ratios by gear: [0] reverse, [1] neutral, [2..7] first..sixth
    float ratio[8] = {-3.3f, 0, 3.4f, 2.3f, 1.72f, 1.32f, 1.06f, .86f};
    float finalDrive = 3.7f, wheel = .34f, idle = 800, redline = 7000, limit = 7800;
    float v = 0;           // m/s
    int gear = 0;          // -1 R, 0 N, 1..6
    float rpm = 800;
    float shiftLeft = 0;   // seconds left in a shift
    int shiftTo = 0;
    float perMps(int g) const { return 1.f / wheel * 60.f / (2 * 3.14159265f) * std::abs(ratio[g + 1]) * finalDrive; }
    void step(float dt, float throttle, float brake, bool autoShift, double t) {
        if (shiftLeft > 0) {
            shiftLeft -= dt;
            const float target = perMps(shiftTo) * v;
            rpm += (std::max(target, idle) - rpm) * std::min(1.f, dt * 14);
            if (shiftLeft <= 0) gear = shiftTo;
            v = std::max(0.f, v - (0.0004f * v * v + .15f) * dt - brake * 9 * dt);
            return;
        }
        if (gear == 0) {   // neutral: revs follow the pedal
            const float want = idle + throttle * 5200;
            rpm += (want - rpm) * std::min(1.f, dt * (want > rpm ? 9.f : 4.f));
            v = std::max(0.f, v - (brake * 9 + .3f) * dt);
            return;
        }
        float cut = 1;
        float fromSpeed = perMps(gear) * v;
        if (fromSpeed >= limit) { cut = 0; fromSpeed = limit; }   // rev limiter
        const float a = throttle * cut * 2.6f * ratio[gear + 1] - 0.0004f * v * v - .15f - brake * 9;
        v = std::max(0.f, v + a * dt);
        fromSpeed = perMps(gear) * v;
        float want = std::max(fromSpeed, idle);
        if (gear == 1 && v < 9) want = std::max(want, idle + throttle * 2600);   // clutch slip on launch
        if (fromSpeed >= limit - 1) want = limit - 160 * float(std::abs(std::sin(t * 26)));
        rpm += (want - rpm) * std::min(1.f, dt * 18);
        if (autoShift && gear < 6 && rpm > 7550 && throttle > .5f) { shiftTo = gear + 1; shiftLeft = .24f; }
        if (gear > 1 && rpm < 2500 && (brake > 0 || throttle < .2f)) { shiftTo = gear - 1; shiftLeft = .18f; }
    }
};


// The values a design of this kind gets, around a car's speed, revs and gear.
static speedfx::State stateFor(const std::string& kind, float speed, float rpm, int gear, double t) {
    speedfx::State s;
    s.show = true;
    s.speed = speed; s.rpm = rpm; s.redlineRpm = 7000; s.limitRpm = 7800; s.topSpeed = 300;
    s.hasRpm = s.hasGear = true; s.gear = gear;
    s.fuel = .72f; s.nos = .8f; s.throttle = .6f; s.highBeam = true; s.range = 450;
    s.heading = float(40 + std::sin(t * .2) * 60); s.grade = float(std::sin(t * .33) * 7);
    if (kind == "bike") { s.roll = float(std::sin(t * .9) * 44); s.leanLeft = -38; s.leanRight = 41; }
    if (kind == "truck") { s.topSpeed = 130; s.speed = speed * .4f; }
    if (kind == "cycle") { s.hasRpm = s.hasGear = s.showFuel = s.showNos = false; s.topSpeed = 60; s.speed = speed * .15f; s.trip = 4.2f; s.average = 21; }
    if (kind == "boat" || kind == "air" || kind == "heli") {
        s.hasGear = false; s.units = 3; s.lamps = false; s.showNos = false;
        s.pitch = float(std::sin(t * .31) * 11); s.roll = float(std::sin(t * .4) * 24); s.altitude = float(1240 + std::sin(t * .31) * 180); s.climb = float(std::cos(t * .31) * 14);
        if (kind == "boat") { s.topSpeed = 70; s.speed = speed * .2f; s.pitch *= .4f; s.roll *= .3f; }
        if (kind == "heli") { s.driftX = float(std::sin(t) * .4); s.topSpeed = 170; s.speed = speed * .5f; }
    }
    return s;
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_designs = hud::builtIn();
    printf("%d designs\n", int(g_designs.size()));
    double seconds = 0;
    std::string first;
    for (int i = 1; i + 1 < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--design") for (const wchar_t* c = argv[++i]; *c; ++c) first += char(*c);
        else if (a == L"--aside") g_aside = _wtoi(argv[++i]);
        else if (a == L"--seconds") seconds = _wtof(argv[++i]);
        else if (a == L"--file") {
            std::ifstream in(argv[++i], std::ios::binary);
            std::stringstream text;
            text << in.rdbuf();
            hud::Json j;
            hud::Design d;
            const bool ok = hud::parseJson(text.str(), j);
            const hud::Json* list = j.get("designs");
            if (ok && list) for (const auto& one : list->items) { if (hud::prepare(one, d)) g_designs.push_back(d); }
            else if (ok && hud::prepare(j, d)) g_designs.push_back(d);
            printf("file: %s, %d designs now\n", ok ? "ok" : "not readable", int(g_designs.size()));
        }
        else if (a == L"--frames") {
            const std::wstring dir = argv[++i];
            int failed = 0;
            for (const auto& d : g_designs) for (int shot = 0; shot < 7; ++shot) {
                if (shot > 2 && d.kind != "air" && d.kind != "heli" && d.kind != "boat" && d.kind != "bike") break;
                speedfx::State s = stateFor(d.kind, shot == 1 ? 262.f : 148.f, shot == 1 ? 7350.f : 3300.f, shot == 1 ? 6 : 4, 2.6);
                if (shot == 1) { s.nosActive = true; s.handbrake = s.skid = s.blinkLeft = true; s.damage = .8f; s.waypoint = true; s.waypointTurn = 50; s.waypointDist = 1240; s.fuel = .12f; snprintf(s.vehicleName, sizeof s.vehicleName, "Corsair GT"); s.vehicleNameAlpha = 1; snprintf(s.result, sizeof s.result, "0-100  3.42 s"); s.resultAlpha = 1; }
                if (shot == 2) s.daylight = true;
                if (shot > 2) {                             // real flying: a hard bank, a steep climb, a dive the other way, upside down
                    constexpr float roll[] = {57, 0, -75, 172}, pitch[] = {-4, 48, -60, 12}, heading[] = {3, 92, 181, 355};
                    s.roll = roll[shot - 3]; s.pitch = pitch[shot - 3]; s.heading = heading[shot - 3];
                }
                std::wstring path = dir + L"\\" + std::wstring(d.id.begin(), d.id.end()) + L"-" + std::to_wstring(shot) + L".png";
                std::string err;
                if (!speedfx::renderFrame(d, s, shot == 1 ? .12f : 9, 2.6, 1920, 1080, path.c_str(), &err)) { ++failed; printf("%ls: %s\n", path.c_str(), err.c_str()); }
            }
            hud::Json back;
            for (const auto& d : g_designs) { hud::Design again; if (!hud::parseJson(hud::writeJson(d.data), back) || !hud::prepare(back, again) || hud::writeJson(again.data) != hud::writeJson(d.data)) { ++failed; printf("%s changes when saved and loaded\n", d.id.c_str()); } }
            for (const char* bad : {"", "{", "[1,2", "{\"els\":5}", "{\"els\":[1]}", "{\"els\":[{\"x\":1}]}", "nonsense", "{\"els\":[{\"t\":\"text\",\"x\":1e999}]}"}) { hud::Json j; hud::Design d; if (hud::parseJson(bad, j) && hud::prepare(j, d)) { ++failed; printf("took a broken file: %s\n", bad); } }
            printf("frames: %d failed\n", failed);
            return failed;
        }
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"sgaWindowClass";   // the class the speedometer looks for
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    HWND game = CreateWindowExW(0, wc.lpszClassName, L"fake game: Left/Right design, D day, H hide, B waypoint, X crash", WS_OVERLAPPEDWINDOW, 100, 100, 1600, 900, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(game, SW_SHOW);
    SetForegroundWindow(game);
    int start = 10;
    for (size_t i = 0; i < g_designs.size(); ++i) if (g_designs[i].id == first) start = int(i);
    if (!speedfx::start()) { puts("start failed"); return 1; }
    use(start);

    Car car;
    LARGE_INTEGER f, c0, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c0);
    double last = 0;
    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        QueryPerformanceCounter(&c);
        const double now = double(c.QuadPart - c0.QuadPart) / f.QuadPart, t = std::fmod(now, 34.0);
        const float dt = float(std::min(.05, now - last));
        last = now;
        if (seconds > 0 && now > seconds) break;
        float throttle = 0, brake = 0;
        bool autoShift = true;
        if (t < 2) { car.gear = 0; throttle = (t > .9 && t < 1.3) ? .7f : 0; }
        else if (t < 15) { if (car.gear == 0) car.gear = 1; throttle = 1; }
        else if (t < 19) throttle = .28f;
        else if (t < 24) { brake = car.v * 3.6f > 45 ? 1.f : 0.f; throttle = brake ? 0 : .3f; }
        else if (t < 28) { autoShift = false; throttle = 1; }
        else { brake = 1; if (car.v < .5f) car.gear = 0; }
        car.step(dt, throttle, brake, autoShift, now);

        speedfx::State s = stateFor(g_designs[g_at].kind, car.v * 3.6f, car.rpm, car.gear, now);
        s.show = !g_hidden && t > .3 && t < 33;
        s.throttle = throttle; s.brake = brake; s.lonG = throttle * .6f - brake; s.latG = float(std::sin(now * .7) * .8);
        s.skid = throttle > .9f && car.gear == 1 && car.v < 8; s.abs = brake > .9f && car.v > 5;
        s.nosActive = t > 7 && t < 10; s.blinkRight = std::fmod(now, 20) > 15 && std::fmod(now, .8) < .4;
        s.atTop = s.speed > 235; s.crashes = g_crashes; s.aside = g_aside; s.daylight = g_day;
        s.waypoint = g_point; s.waypointTurn = float(std::sin(now * .3) * 90); s.waypointDist = float(2000 - std::fmod(now * 40, 1900));
                speedfx::update(s);
        for (auto& line : speedfx::takeLog()) printf("  log: %s\n", line.c_str());
        Sleep(8);
    }
    speedfx::stop();
    for (auto& line : speedfx::takeLog()) printf("  log: %s\n", line.c_str());
    printf("running after stop: %d\n", speedfx::running() ? 1 : 0);
    DestroyWindow(game);
    return 0;
}
