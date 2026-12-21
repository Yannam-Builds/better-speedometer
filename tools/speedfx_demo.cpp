// SpeedFX demo: a fake game window and a simulated car driving the Better Speedometer through every state.
//   speedfx_demo.exe                      live, Apex analog; T cycles the look, S switches analog/digital, H hides
//   speedfx_demo.exe --theme 2 --style 1  start on a look/style
//   speedfx_demo.exe --cycle              each lap of the drive moves to the next look and style
//   speedfx_demo.exe --seconds 40         quit after that long (default: run until the window closes)
//   speedfx_demo.exe --sheet <folder>     write sheet-<look>.png for all four looks and quit
//   speedfx_demo.exe --record <folder> --style N   a 9 s drive, all four looks side by side, as PNG frames (30 fps)
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include "speedfx.h"
#pragma comment(lib, "gdi32.lib")

static speedfx::State g_state;
static bool g_hidden = false;
static const wchar_t* kNames[speedfx::ThemeCount] = {
    L"gran-turismo", L"cyber", L"street", L"minimal", L"midnight"
};

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
        case WM_KEYDOWN:
            if (w == 'T') g_state.theme = (g_state.theme + 1) % speedfx::ThemeCount;
            if (w == 'S') g_state.style = 1 - g_state.style;
            if (w == 'H') g_hidden = !g_hidden;
            if (w == 'L') g_state.shiftLights = !g_state.shiftLights;
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            // a road-ish dusk gradient so the dial reads over something
            for (int y = 0; y < r.bottom; y += 4) {
                const float t = float(y) / std::max<LONG>(1, r.bottom);
                HBRUSH b = CreateSolidBrush(RGB(int(58 - 30 * t), int(62 - 32 * t), int(74 - 36 * t)));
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


// ---- the drive recorded for the README: get in, idle, one blip, launch through the gears, lift, brake, get out ----
static Car g_rec;
static double g_recLast = 0;
static speedfx::State recordDrive(double t) {
    const float dt = float(t - g_recLast);
    g_recLast = t;
    float throttle = 0, brake = 0;
    if (t < 2.2) { g_rec.gear = 0; throttle = (t > 1.55 && t < 1.9) ? .75f : 0; }
    else if (t < 6.6) { if (g_rec.gear == 0) g_rec.gear = 1; throttle = 1; }
    else if (t < 7.3) throttle = 0;
    else brake = 1;
    if (dt > 0) for (int i = 0; i < 4; ++i) g_rec.step(dt / 4, throttle, brake, true, t);
    speedfx::State s;
    s.show = t >= .25 && t < 8.6;
    s.units = 1;
    s.hasRpm = s.hasGear = true;
    s.speed = g_rec.v * 3.6f;
    s.rpm = g_rec.rpm; s.idleRpm = g_rec.idle; s.redlineRpm = g_rec.redline; s.limitRpm = g_rec.limit;
    s.gear = g_rec.gear;
    s.topSpeed = 280;
    s.tcs = throttle > .9f && g_rec.gear == 1 && g_rec.v < 8;
    s.abs = brake > .9f && g_rec.v > 5;
    return s;
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    double seconds = 0;
    bool cycle = false, parked = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--theme" && i + 1 < argc) g_state.theme = _wtoi(argv[++i]) % speedfx::ThemeCount;
        else if (a == L"--style" && i + 1 < argc) g_state.style = _wtoi(argv[++i]) ? 1 : 0;
        else if (a == L"--seconds" && i + 1 < argc) seconds = _wtof(argv[++i]);
        else if (a == L"--cycle") cycle = true;
        else if (a == L"--parked") parked = true;
        else if (a == L"--record" && i + 1 < argc) {
            std::wstring dir = argv[++i];
            int style = 0;
            for (int j = i + 1; j < argc; ++j) if (std::wstring(argv[j]) == L"--style" && j + 1 < argc) style = _wtoi(argv[j + 1]);
            std::string err;
            const bool ok = speedfx::recordGrid(style, 9.0, 30, .62f, recordDrive, dir.c_str(), &err);
            printf("record: %s %s\n", ok ? "ok" : "FAILED", err.c_str());
            return ok ? 0 : 1;
        }
        else if (a == L"--sheet" && i + 1 < argc) {
            std::wstring dir = argv[++i];
            int failed = 0;
            for (int t = 0; t < speedfx::ThemeCount; ++t) {
                std::wstring path = dir + L"\\sheet-" + kNames[t] + L".png";
                std::string err;
                const bool ok = speedfx::renderSheet(t, path.c_str(), &err);
                printf("%ls: %s %s\n", path.c_str(), ok ? "ok" : "FAILED", err.c_str());
                failed += !ok;
            }
            {
                std::wstring fpath = dir + L"\\sheet-features.png";
                std::string err;
                const bool ok = speedfx::renderFeatureSheet(fpath.c_str(), &err);
                printf("%ls: %s %s\n", fpath.c_str(), ok ? "ok" : "FAILED", err.c_str());
                failed += !ok;
            }
            return failed;
        }
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"sgaWindowClass";   // the class the dial looks for
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    HWND game = CreateWindowExW(0, wc.lpszClassName, L"fake game - T look, S style, H hide", WS_OVERLAPPEDWINDOW,
        100, 100, 1600, 900, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(game, SW_SHOW);
    SetForegroundWindow(game);

    g_state.x = 96; g_state.y = 94; g_state.units = 1;
    g_state.hasRpm = true; g_state.hasGear = true;
    if (!speedfx::start()) { puts("start failed"); return 1; }

    Car car;
    LARGE_INTEGER f, c0, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c0);
    double last = 0;
    int lap = -1;
    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = false;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        QueryPerformanceCounter(&c);
        const double now = double(c.QuadPart - c0.QuadPart) / f.QuadPart;
        const float dt = float(std::min(.05, now - last));
        last = now;
        if (seconds > 0 && now > seconds) break;

        // one lap of the drive: 34 seconds
        const double t = std::fmod(now, 34.0);
        const int thisLap = int(now / 34.0);
        if (thisLap != lap) {
            lap = thisLap;
            if (cycle && lap > 0) {
                if (g_state.style == 1) g_state.theme = (g_state.theme + 1) % speedfx::ThemeCount;
                g_state.style = 1 - g_state.style;
            }
            car = Car{};
        }
        float throttle = 0, brake = 0;
        bool autoShift = true;
        bool inCar = parked ? true : (t >= 1.5 && t < 32);
        if (parked) {
            car.gear = 0; car.v = 0; car.rpm = car.idle;
        } else {
            if (t < 3.5) { car.gear = 0; throttle = (t > 2.4 && t < 2.8) ? .7f : 0; }       // idle, one blip
            else if (t < 15) { if (car.gear == 0) car.gear = 1; throttle = 1; }               // full launch
            else if (t < 19) throttle = .28f;                                                // cruise
            else if (t < 24) { brake = car.v * 3.6f > 45 ? 1.f : 0.f; throttle = brake ? 0 : .3f; }  // brake to ~45
            else if (t < 28) { autoShift = false; throttle = 1; }                            // hold it on the limiter
            else if (t < 31) { brake = .6f; }                                                // slow down
            else { brake = 1; if (car.v < .5f) car.gear = 0; }
            car.step(dt, throttle, brake, autoShift, now);
        }

        g_state.show = inCar && !g_hidden;
        g_state.speed = car.v * 3.6f;
        g_state.rpm = car.rpm;
        g_state.idleRpm = car.idle;
        g_state.redlineRpm = car.redline;
        g_state.limitRpm = car.limit;
        g_state.gear = car.gear;
        g_state.topSpeed = 280;
        g_state.tcs = throttle > .9f && car.gear == 1 && car.v < 8;   // traction control blinks on launch
        g_state.abs = brake > .9f && car.v > 5;
        speedfx::update(g_state);

        for (auto& line : speedfx::takeLog()) printf("  log: %s\n", line.c_str());
        Sleep(8);
    }
    speedfx::stop();
    for (auto& line : speedfx::takeLog()) printf("  log: %s\n", line.c_str());
    printf("running after stop: %d\n", speedfx::running() ? 1 : 0);
    DestroyWindow(game);
    return 0;
}
