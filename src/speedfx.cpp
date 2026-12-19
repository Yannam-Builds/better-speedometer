// SpeedFX: the Better Speedometer's dial. Four looks (Apex, Night Sprint, Reference, Telemetry), each analog or digital.
// One thread owns the dial's window and every graphics object; the add-on only hands it a State.
// The Painter draws a frame from a State and the animated values in Motion; the Renderer runs it in a window over the
// game, and renderSheet() runs it into a PNG for design checks.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <dwrite_1.h>
#include <dcomp.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "speedfx.h"
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace speedfx {
namespace {

constexpr float pi = 3.14159265359f;
constexpr double never = std::numeric_limits<double>::infinity();
constexpr float A0 = 215, A1 = -35;               // dial: zero at lower left, the top at lower right (degrees, maths)
constexpr float analogW = 440, analogH = 350;     // window sizes in dial units
constexpr float digitalW = 520, digitalH = 220;
constexpr int kSegs = 30;

// ---- shared with the add-on's thread ---------------------------------------------------------------------------------
std::mutex g_lock;
State g_pending;
bool g_hasState = false;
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
float easeOut(float t) { t = unit(t); return 1 - (1 - t) * (1 - t) * (1 - t); }
float easeInOut(float t) { t = unit(t); return t < .5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.f) / 2; }
D2D1_COLOR_F rgba(unsigned rgb, float a) { return ColorF(rgb, unit(a)); }
unsigned darken(unsigned rgb, float t) {   // toward near-black by t
    auto ch = [&](int sh) { return unsigned(std::lround(((rgb >> sh) & 255) * (1 - t) + 18 * t)) << sh; };
    return ch(16) | ch(8) | ch(0);
}
D2D1_COLOR_F blend(unsigned a, unsigned b, float t, float alpha) {
    auto ca = ColorF(a), cb = ColorF(b);
    return ColorF(mix(ca.r, cb.r, t), mix(ca.g, cb.g, t), mix(ca.b, cb.b, t), unit(alpha));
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

// ---- the four looks ----------------------------------------------------------------------------------------------------
struct Look {
    const wchar_t* family;
    DWRITE_FONT_WEIGHT weight;
    DWRITE_FONT_STRETCH stretch;
    float skew;                      // degrees the speed digits lean
    float analogSize, digitalSize;   // speed digits
    float majorLen, majorW, majorA, minorLen, minorW, minorA;
    float outerOff, outerW, outerA;  // a ring along the ticks (width 0: none)
    float innerOff, innerW, innerA;  // a hairline inside the numbers
    float redOff, redW;              // the red zone's arc
    bool sketchBadge;                // two loose rings drift around the gear
    bool litArc;                     // the ring brightens up to the needle
    int segGroup;                    // RPM bar segments per group (0: one run)
};

const Look kLooks[ThemeCount] = {
    // Apex: hairline ticks, a faint double ring, light semi-condensed digits.
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_SEMI_CONDENSED, 10, 104, 128,
     14, 2.0f, .95f, 7, 1.0f, .42f, 5, 1.0f, .20f, -24, 1.0f, .14f, 7, 2.0f, false, false, 0},
    // Night Sprint: heavy dashes for the thousands, loose rings drifting round the gear, wide thin digits.
    {L"Segoe UI", DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_NORMAL, 8, 96, 124,
     15, 3.4f, .95f, 6, 1.0f, .38f, 5, 1.0f, .16f, -26, 1.0f, .12f, 8, 2.4f, true, false, 0},
    // Reference: one clean ring under the ticks, nothing extra.
    {L"Segoe UI", DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_NORMAL, 10, 100, 124,
     11, 1.6f, .90f, 6, 1.0f, .38f, 0, 1.2f, .50f, 0, 0, 0, 2, 2.6f, false, false, 0},
    // Telemetry: a solid silver ring that lights up to the needle, condensed medium digits, grouped bar.
    {L"Bahnschrift", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_CONDENSED, 9, 100, 124,
     12, 1.6f, .90f, 6, 1.0f, .38f, 1, 2.2f, .38f, 0, 0, 0, 2, 3.0f, false, true, 6},
};

constexpr unsigned kWhite = 0xF2F2F5, kPink = 0xFF2D7A, kTeal = 0x1D2B33, kMaroon = 0x3D1B2B, kSilver = 0xC9CBD3;

// ---- what the dial shows, derived from a State -------------------------------------------------------------------------
struct Scale {
    bool rpm;
    float max;       // the dial's top value (rpm or speed)
    int labels;      // numbered marks after zero
    float redFrom;   // fraction where the red zone starts (1: none)
    float value;     // fraction the needle wants
};
Scale scaleOf(const State& s) {
    Scale k{};
    k.rpm = s.hasRpm;
    if (k.rpm) {
        const float limit = (std::max)(s.limitRpm, 3000.f);
        k.max = std::ceil((limit + 200) / 1000) * 1000;
        k.labels = int(k.max / 1000);
        k.redFrom = unit(std::min(s.redlineRpm, limit) / k.max);
        k.value = unit(s.rpm / k.max);
    } else {
        const float top = (std::max)(s.topSpeed, 60.f);
        const float step = top > 300 ? 50.f : top > 150 ? 30.f : 20.f;
        k.labels = int(std::ceil(top / step));
        k.max = k.labels * step;
        k.redFrom = 1;
        k.value = unit(s.speed / k.max);
    }
    return k;
}

// ---- the animated values -----------------------------------------------------------------------------------------------
struct Motion {
    Spring needle, speed, entry, red, limiter, badge;   // badge: the gear circle, 0 when there's no gear
    std::array<Spring, 3> roll{}, sig{};      // per digit place: rolling position (unwrapped), and how present it is
    std::array<float, kSegs> seg{};           // RPM bar segments, lit 0..1 (they fall slowly: a trail)
    float peak = 0, peakAge = 9;
    int gear = 0, oldGear = 0, shiftDir = 1;
    bool hadGear = false;
    float shiftAge = 9, ignAge = 9;           // seconds since the last shift / since the dial came on
    bool wasShown = false;
    double t = 0;

    void settle(const State& s) {               // jump straight to a State (sheets, first frame)
        const auto k = scaleOf(s);
        needle.reset(k.value);
        speed.reset(s.speed);
        const int v = std::clamp(int(std::lround(std::max(0.f, s.speed))), 0, 999);
        for (int p = 0, d = 1; p < 3; ++p, d *= 10) {
            roll[p].reset(float((v / d) % 10));
            sig[p].reset(p == 0 || v >= d ? 1.f : 0.f);
        }
        red.reset(k.rpm && s.rpm >= s.redlineRpm ? 1.f : 0.f);
        badge.reset(s.hasGear ? 1.f : 0.f);
        limiter.reset(0);
        entry.reset(s.show ? 1.f : 0.f);
        for (int i = 0; i < kSegs; ++i) seg[i] = unit(k.value * kSegs - i);
        peak = k.value * kSegs; peakAge = 9;
        gear = oldGear = s.gear; hadGear = s.hasGear; shiftAge = 9; ignAge = 9; wasShown = s.show;
    }

    void step(const State& s, double dt) {
        t += dt;
        const float fdt = float(dt);
        const auto k = scaleOf(s);
        // Coming on: the needle sweeps to the top and back like an ignition check, the marks light up behind it.
        if (s.show && !wasShown && entry.x < .05f && s.sweep) { ignAge = 0; needle.reset(0); }
        wasShown = s.show;
        ignAge += fdt;
        entry.target = s.show ? 1.f : 0.f;
        entry.step(dt, 230, 27);

        float want = k.value;
        if (ignAge < 1.25f) {
            if (ignAge < .5f) want = easeInOut(ignAge / .5f);
            else if (ignAge < .62f) want = 1;
            else want = mix(1, k.value, easeInOut((ignAge - .62f) / .63f));
            needle.reset(want);
        } else {
            needle.target = want;
            needle.step(dt, 210, 19);   // a touch under critical: the needle lands with a small settle
        }
        limiter.target = k.rpm && s.rpm >= s.limitRpm * .985f ? 1.f : 0.f;
        limiter.step(dt, 300, 30);
        red.target = k.rpm ? (s.rpm >= s.redlineRpm ? 1.f : 0.f) : (k.value > .92f ? 1.f : 0.f);
        red.step(dt, 170, 22);
        badge.target = s.hasGear ? 1.f : 0.f;
        badge.step(dt, 200, 26);

        // Speed: smoothed, then each digit rolls to its new value like a slot.
        speed.target = std::max(0.f, s.speed);
        speed.step(dt, 95, 19);
        const int v = std::clamp(int(std::lround(speed.x)), 0, 999);
        for (int p = 0, d = 1; p < 3; ++p, d *= 10) {
            const int digit = (v / d) % 10;
            const int now = ((int(std::lround(roll[p].target)) % 10) + 10) % 10;
            int delta = ((digit - now) % 10 + 10) % 10;
            if (delta > 5) delta -= 10;
            roll[p].target += float(delta);
            if (p == 0) roll[p].reset(roll[p].target);   // the ones change too fast to roll: they snap
            else roll[p].step(dt, 900, 58);              // tens and hundreds roll, quickly
            sig[p].target = p == 0 || v >= d ? 1.f : 0.f;
            sig[p].step(dt, 190, 26);
        }

        // Gear: the new one pops in, the old one shrinks into the corner and fades, a ring sweeps round.
        if (s.hasGear && (!hadGear || s.gear != gear)) {
            if (hadGear) { oldGear = gear; shiftDir = s.gear > gear ? 1 : -1; shiftAge = 0; }
            gear = s.gear;
        }
        hadGear = s.hasGear;
        shiftAge += fdt;

        // RPM bar: lights instantly, falls with a short trail; the highest segment holds a moment.
        const float fill = needle.x * kSegs;
        for (int i = 0; i < kSegs; ++i) seg[i] = std::max(unit(fill - i), seg[i] - fdt * 5.5f);
        if (fill >= peak) { peak = fill; peakAge = 0; }
        else if ((peakAge += fdt) > .55f) peak = std::max(fill, peak - fdt * 26);
    }

    bool busy(const State& s) const {
        if (entry.active() || needle.active() || speed.active() || red.active() || limiter.active() || badge.active()) return true;
        for (int p = 0; p < 3; ++p) if (roll[p].active() || sig[p].active()) return true;
        if (shiftAge < 1.2f || ignAge < 1.4f || limiter.x > 0) return true;
        const float fill = needle.x * kSegs;
        for (int i = 0; i < kSegs; ++i) if (seg[i] > unit(fill - i) + .001f) return true;
        if (peak > fill + .01f) return true;
        return s.show && entry.x < 1;
    }
    float shown() const { return unit(entry.x); }
    float needleNow() const { return needle.x + limiter.x * .0065f * float(std::sin(t * 61) + .5 * std::sin(t * 97)); }
};

// ---- drawing -----------------------------------------------------------------------------------------------------------
struct Text { ComPtr<IDWriteTextLayout> layout; float w = 0, h = 0, top = 0; };

class Painter {
    ID2D1DeviceContext* dc = nullptr;
    ID2D1Factory1* factory = nullptr;
    IDWriteFactory* write = nullptr;
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<ID2D1RadialGradientBrush> shade;
    ComPtr<ID2D1StrokeStyle> round, flat;
    std::array<ComPtr<IDWriteTextFormat>, ThemeCount> analogDigits, digitalDigits, gearFont;
    ComPtr<IDWriteTextFormat> dialNumbers, label, tiny;
    std::map<std::pair<IDWriteTextFormat*, std::wstring>, Text> texts;
    D2D1_MATRIX_3X2_F base = Matrix3x2F::Identity();
    float alpha = 1;
    unsigned pink = kPink, maroon = kMaroon, pinkDim = 0x7A2045;   // the accent colour and its dark shades

    ComPtr<IDWriteTextFormat> format(const wchar_t* family, DWRITE_FONT_WEIGHT w, DWRITE_FONT_STRETCH s, float size) {
        ComPtr<IDWriteTextFormat> f;
        check(write->CreateTextFormat(family, nullptr, w, DWRITE_FONT_STYLE_NORMAL, s, size, L"en-us", &f), "Create text format");
        f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return f;
    }
    const Text& text(IDWriteTextFormat* f, const std::wstring& s, float tracking = 0) {
        auto key = std::make_pair(f, s + (tracking ? L"\x1" : L""));
        auto it = texts.find(key);
        if (it != texts.end()) return it->second;
        Text t;
        check(write->CreateTextLayout(s.c_str(), UINT32(s.size()), f, 4096, 512, &t.layout), "Create text layout");
        if (tracking) {
            ComPtr<IDWriteTextLayout1> l1;
            if (SUCCEEDED(t.layout.As(&l1))) l1->SetCharacterSpacing(0, tracking, 0, DWRITE_TEXT_RANGE{0, UINT32(s.size())});
        }
        DWRITE_TEXT_METRICS m{};
        t.layout->GetMetrics(&m);
        t.w = m.width; t.h = m.height;
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        t.layout->GetLineMetrics(&line, 1, &lines);
        t.top = line.baseline;   // distance from the layout's top to the baseline
        return texts.emplace(key, std::move(t)).first->second;
    }
    void setT(const D2D1_MATRIX_3X2_F& m) { dc->SetTransform(m * base); }
    void put(const Text& t, float x, float baseline, D2D1_COLOR_F c) {   // x: left edge
        c.a *= alpha;
        if (c.a <= .003f) return;
        ink->SetColor(c);
        dc->DrawTextLayout(Point2F(x, baseline - t.top), t.layout.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    }
    void putCentred(const Text& t, float cx, float baseline, D2D1_COLOR_F c) { put(t, cx - t.w / 2, baseline, c); }
    void line(D2D1_POINT_2F a, D2D1_POINT_2F b, float w, D2D1_COLOR_F c, bool rounded = false) {
        c.a *= alpha;
        if (c.a <= .003f) return;
        ink->SetColor(c);
        dc->DrawLine(a, b, ink.Get(), w, rounded ? round.Get() : flat.Get());
    }
    void disc(D2D1_POINT_2F p, float r, D2D1_COLOR_F c) {
        c.a *= alpha;
        if (c.a <= .003f) return;
        ink->SetColor(c);
        dc->FillEllipse(Ellipse(p, r, r), ink.Get());
    }
    void ring(D2D1_POINT_2F p, float r, float w, D2D1_COLOR_F c) {
        c.a *= alpha;
        if (c.a <= .003f) return;
        ink->SetColor(c);
        dc->DrawEllipse(Ellipse(p, r, r), ink.Get(), w);
    }
    static D2D1_POINT_2F at(D2D1_POINT_2F c, float r, float deg) {
        const float a = deg * pi / 180;
        return Point2F(c.x + r * std::cos(a), c.y - r * std::sin(a));
    }
    static float angleOf(float f) { return mix(A0, A1, f); }
    // An arc from a0 to a1 (degrees, maths convention); decreasing angles run clockwise on screen.
    void arc(D2D1_POINT_2F c, float r, float a0, float a1, float w, D2D1_COLOR_F col) {
        col.a *= alpha;
        if (col.a <= .003f || std::abs(a0 - a1) < .05f || r <= 0) return;
        ComPtr<ID2D1PathGeometry> g;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return;
        sink->BeginFigure(at(c, r, a0), D2D1_FIGURE_BEGIN_HOLLOW);
        float from = a0;
        const float dir = a1 < a0 ? -1.f : 1.f;
        while (std::abs(a1 - from) > .05f) {   // in pieces under 180 degrees, so the arc size is never ambiguous
            const float to = std::abs(a1 - from) > 170 ? from + dir * 170 : a1;
            sink->AddArc(ArcSegment(at(c, r, to), SizeF(r, r), 0,
                dir < 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
            from = to;
        }
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (FAILED(sink->Close())) return;
        ink->SetColor(col);
        dc->DrawGeometry(g.Get(), ink.Get(), w, round.Get());
    }
    void vignette(D2D1_POINT_2F c, float r, float strength) {
        if (!shade) return;
        shade->SetCenter(c);
        shade->SetRadiusX(r);
        shade->SetRadiusY(r);
        shade->SetOpacity(strength * alpha);
        dc->FillEllipse(Ellipse(c, r, r), shade.Get());
    }
    static std::wstring gearName(int g) { return g < 0 ? L"R" : g == 0 ? L"N" : std::to_wstring(g); }
    static const wchar_t* unitName(int u) { return u == 0 ? L"MPH" : u == 2 ? L"M/S" : L"KM/H"; }

    // ---- the gear badge, shared by both styles ----
    void badge(const Look& look, const State& s, const Motion& m, D2D1_POINT_2F c, float r, int theme) {
        const float shown = unit(m.badge.x);
        if (shown <= .01f) return;
        struct Fade { float& a; float keep; ~Fade() { a = keep; } } fade{alpha, alpha};
        alpha *= shown;
        r *= mix(.6f, 1.f, easeOut(shown));
        const float red = unit(m.red.x);
        if (look.sketchBadge) {   // two loose rings drifting round, as in the Night Sprint references
            const float spin = float(m.t * 14);
            arc(Point2F(c.x - 1.5f, c.y + 1), r + 4.5f, 200 + spin, 330 + spin, 1.1f, rgba(pink, .55f));
            arc(Point2F(c.x + 1.5f, c.y - 1), r + 3.5f, 20 - spin * .7f, 140 - spin * .7f, 1.1f, rgba(pink, .40f));
        }
        disc(c, r, blend(kTeal, maroon, red, .96f));
        const float flash = m.shiftAge < .35f ? 1 - m.shiftAge / .35f : 0;
        ring(c, r, 1.3f + flash * .9f, blend(pink, 0xFFFFFF, flash * .35f, .85f + .15f * flash));
        // shift: a pink arc whips round the badge (clockwise up, the other way down) and fades
        if (m.shiftAge < .8f) {
            const float e = easeOut(m.shiftAge / .45f);
            const float startA = 90 - m.shiftDir * 360 * e;
            const float len = mix(300, 24, e);
            arc(c, r + 7, startA, startA - m.shiftDir * len, 1.7f, rgba(pink, (1 - m.shiftAge / .8f) * .95f));
        }
        // (with no gear any more the last one fades out with the circle)
        // the old gear: shrinks into the top left and fades
        if (m.shiftAge < 1.1f && m.oldGear != m.gear) {
            const float e = easeOut(m.shiftAge / .22f);
            const float a = m.shiftAge < .55f ? mix(1, .45f, e) : .45f * (1 - (m.shiftAge - .55f) / .55f);
            const float sc = mix(1, .42f, e);
            const auto& t = text(gearFont[theme].Get(), gearName(m.oldGear));
            const D2D1_POINT_2F to = Point2F(c.x - r * .52f, c.y - r * .40f);
            const D2D1_POINT_2F p = Point2F(mix(c.x, to.x, e), mix(c.y, to.y, e));
            setT(Matrix3x2F::Scale(sc, sc, p));
            putCentred(t, p.x, p.y + t.h * .30f, rgba(kWhite, a * .9f));
        }
        // the new gear: pops in a size up and settles with a small bounce
        const float age = m.shiftAge;
        const float pop = age < 1.2f ? 1 + .38f * std::exp(-7.5f * age) * std::cos(13.f * age) : 1;
        const float in = age < 1.2f ? unit(age / .08f) : 1;
        const auto& t = text(gearFont[theme].Get(), gearName(m.gear));
        const D2D1_POINT_2F p = m.shiftAge < 1.1f && m.oldGear != m.gear ? Point2F(c.x + 1.5f, c.y + 1.5f) : c;
        setT(Matrix3x2F::Scale(pop, pop, p));
        putCentred(t, p.x, p.y + t.h * .30f, rgba(kWhite, in * .97f));
        setT(Matrix3x2F::Identity());
    }

    // ---- speed digits: fixed cells, right-aligned, each one rolls; leading zeros fade to ghosts (or away) ----
    void digits(IDWriteTextFormat* f, const Look& look, const Motion& m, float right, float baseline, float ghost) {
        const auto& zero = text(f, L"0");
        const float size = f->GetFontSize();
        const float cw = zero.w * .98f;
        const float top = baseline - size * .80f, bottom = baseline + size * .07f;   // the digits' window
        const float travel = bottom - top;                                            // a full roll leaves it
        setT(Matrix3x2F::Skew(-look.skew, 0, Point2F(right, baseline)));
        // an odometer window: rolling digits show only inside the number's own line
        dc->PushAxisAlignedClip(RectF(right - 3 * cw - size * .3f, top, right + size * .3f, bottom), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (int p = 0; p < 3; ++p) {
            const float x = right - (p + 1) * cw;
            const float present = mix(ghost, 1, unit(m.sig[p].x));
            if (present <= .01f) continue;
            const float tint = unit(m.sig[p].x);
            const float pos = m.roll[p].x;
            const float lo = std::floor(pos), frac = pos - lo;
            const int a = ((int(lo) % 10) + 10) % 10, b = (a + 1) % 10;
            const auto colour = [&](float vis) { return blend(0x8A8B92, kWhite, tint, present * vis); };
            // digit `a` rolls up out of the window as `b` rolls in from below
            if (frac < .999f) put(text(f, std::to_wstring(a)), x, baseline - frac * travel, colour(1 - .6f * frac));
            if (frac > .001f) put(text(f, std::to_wstring(b)), x, baseline + (1 - frac) * travel, colour(.4f + .6f * frac));
        }
        dc->PopAxisAlignedClip();
        setT(Matrix3x2F::Identity());
    }

    void analog(int theme, const State& s, const Motion& m) {
        const Look& look = kLooks[theme];
        const auto k = scaleOf(s);
        const D2D1_POINT_2F c = Point2F(190, 160);
        const float R = 136;
        const float needle = unit(m.needleNow());
        const float red = unit(m.red.x);
        const float pulse = .78f + .22f * float(std::sin(m.t * 17)) * unit(m.limiter.x);
        vignette(c, R * 1.55f, .55f);

        const float reveal = m.ignAge < 1.5f ? m.ignAge * 2.4f : 99;   // the marks light up behind the ignition sweep
        const auto shownAt = [&](float f) { return unit((reveal - f) * 5); };

        // rings
        if (look.outerW > 0) {
            if (look.litArc) {
                arc(c, R + look.outerOff, A0, angleOf(std::min(needle, k.redFrom)), look.outerW, rgba(kSilver, .80f));
                arc(c, R + look.outerOff, angleOf(std::min(needle, k.redFrom)), angleOf(k.redFrom), look.outerW, rgba(kSilver, look.outerA));
            } else {
                arc(c, R + look.outerOff, A0, angleOf(k.redFrom), look.outerW, rgba(kWhite, look.outerA));
            }
        }
        if (look.innerW > 0) arc(c, R + look.innerOff, A0, A1, look.innerW, rgba(kWhite, look.innerA));
        // red zone: brightens and glows at the redline, throbs on the limiter
        if (k.redFrom < 1) {
            const float a0 = angleOf(k.redFrom);
            const float rr = R + look.redOff;
            if (red > .01f) {
                arc(c, rr, a0, A1, look.redW * 6, rgba(pink, .06f * red * pulse));
                arc(c, rr, a0, A1, look.redW * 3, rgba(pink, .14f * red * pulse));
            }
            arc(c, rr, a0, A1, look.redW + 1.2f * red, rgba(pink, (.55f + .45f * red) * pulse));
        }

        // ticks: five per numbered mark; those under the needle light up
        const int marks = k.labels * 5;
        for (int i = 0; i <= marks; ++i) {
            const float f = float(i) / marks;
            const bool major = i % 5 == 0, hot = f >= k.redFrom - .0001f;
            const float lit = unit((needle - f) * 60 + .5f);
            const float vis = shownAt(f);
            const float len = major ? look.majorLen : look.minorLen;
            const float w = major ? look.majorW : look.minorW;
            const float base = major ? look.majorA : look.minorA;
            const float a = vis * (hot ? (major ? .9f : .6f) * mix(.8f, 1.f, red) : mix(base * .55f, base, lit));
            const float ang = angleOf(f);
            line(at(c, R, ang), at(c, R - len, ang), w, rgba(hot ? pink : kWhite, a));
        }
        // numbers
        for (int n = 0; n <= k.labels; ++n) {
            const float f = float(n) / k.labels;
            const bool hot = f >= k.redFrom - .0001f;
            const int shownValue = k.rpm ? n : int(std::lround(k.max / k.labels * n));
            const auto& t = text(dialNumbers.Get(), std::to_wstring(shownValue));
            const auto p = at(c, R - look.majorLen - 15, angleOf(f));
            putCentred(t, p.x, p.y + t.h * .28f, rgba(hot ? pink : kWhite, shownAt(f) * (hot ? .75f : .62f)));
        }
        if (k.rpm) putCentred(text(tiny.Get(), L"RPM \u00d71000", 1.4f), c.x, c.y - 58, rgba(kWhite, .45f));
        if (s.assists) {   // assists
            const wchar_t* names[3] = {L"ABS", L"TCS", L"STM"};
            const bool on[3] = {s.abs, s.tcs, s.stm};
            float x = c.x - 40;
            for (int i = 0; i < 3; ++i) {
                const auto& t = text(tiny.Get(), names[i], 1.2f);
                put(t, x, c.y + 68, rgba(on[i] ? 0xFFC34D : kWhite, on[i] ? .95f : .34f));
                x += t.w + 9;
            }
        }
        // needle: from the badge's edge to the marks, a soft glow under it
        {
            const float ang = angleOf(needle);
            const float hub = unit(m.badge.x);
            const auto from = at(c, mix(9, 27, hub), ang), to = at(c, R - 4, ang);
            line(from, to, 6, rgba(kWhite, .07f), true);
            line(from, to, 2.1f, rgba(kWhite, .96f), true);
            disc(to, 1.6f, rgba(kWhite, 1));
            if (hub < .99f) {   // no gear circle: a small hub where the needle turns
                ring(c, 5.5f, 1.2f, rgba(kWhite, .55f * (1 - hub)));
                disc(c, 2.2f, rgba(pink, .9f * (1 - hub)));
            }
        }
        badge(look, s, m, c, 24, theme);

        // speed
        const float right = 428, baseline = 314;
        digits(analogDigits[theme].Get(), look, m, right, baseline, 0);
        const auto& u = text(label.Get(), unitName(s.units), 1.6f);
        put(u, right - 24 - u.w, baseline + 26, rgba(kWhite, .62f));
    }

    void digital(int theme, const State& s, const Motion& m) {
        const Look& look = kLooks[theme];
        const auto k = scaleOf(s);
        const float red = unit(m.red.x);
        const float pulse = .78f + .22f * float(std::sin(m.t * 17)) * unit(m.limiter.x);
        vignette(Point2F(230, 110), 300, .35f);
        badge(look, s, m, Point2F(56, 104), 25, theme);

        const auto& zero = text(digitalDigits[theme].Get(), L"0");
        const float cw = zero.w * .98f;
        const float slide = (1 - easeOut(unit(m.badge.x))) * 52;   // no gear circle: the numbers move into its place
        const float left = 112 - slide, baseline = 146, right = left + 3 * cw;
        digits(digitalDigits[theme].Get(), look, m, right, baseline, .30f);
        const float lx = right + 16;
        put(text(label.Get(), unitName(s.units), 1.6f), lx, 58, rgba(kWhite, .7f));
        const wchar_t* names[3] = {L"ABS", L"TCS", L"STM"};
        const bool on[3] = {s.abs, s.tcs, s.stm};
        for (int i = 0; i < 3 && s.assists; ++i)
            put(text(tiny.Get(), names[i], 1.2f), lx, 94.f + i * 18, rgba(on[i] ? 0xFFC34D : kWhite, on[i] ? .95f : .36f));

        // RPM bar: slanted segments; lit ones fade out behind a falling needle; the red end glows at the redline
        const float x0 = 34, x1 = 432, y = 166, h = 10, slant = 3.5f;
        const int groups = look.segGroup ? kSegs / look.segGroup : 1;
        const float groupGap = look.segGroup ? 9.f : 0.f, gap = 3.2f;
        const float segW = (x1 - x0 - groupGap * (groups - 1) - gap * (kSegs - 1)) / kSegs;
        const int peakSeg = int(std::floor(m.peak - .001f));
        for (int i = 0; i < kSegs; ++i) {
            const int g = look.segGroup ? i / look.segGroup : 0;
            const float sx = x0 + i * (segW + gap) + g * groupGap;
            const bool hot = (i + .5f) / kSegs >= k.redFrom;
            const float lit = m.seg[i];
            const bool isPeak = i == peakSeg && m.peakAge < 1.2f && m.peak > 1;
            D2D1_COLOR_F col = hot ? blend(pinkDim, pink, lit, (.75f + .25f * lit) * (lit > 0 ? pulse : 1))
                                   : blend(0x55565D, kWhite, lit, .55f + .40f * lit);
            if (isPeak && !hot) col = rgba(kWhite, 1);
            col.a *= alpha;
            ComPtr<ID2D1PathGeometry> geo;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory->CreatePathGeometry(&geo)) || FAILED(geo->Open(&sink))) continue;
            sink->BeginFigure(Point2F(sx + slant, y), D2D1_FIGURE_BEGIN_FILLED);
            sink->AddLine(Point2F(sx + segW + slant, y));
            sink->AddLine(Point2F(sx + segW, y + h));
            sink->AddLine(Point2F(sx, y + h));
            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            if (FAILED(sink->Close())) continue;
            ink->SetColor(col);
            dc->FillGeometry(geo.Get(), ink.Get());
            if (hot && lit > .05f && red > .01f) {   // glow on the red end at the redline
                ink->SetColor(rgba(pink, .22f * red * lit * alpha * pulse));
                dc->DrawGeometry(geo.Get(), ink.Get(), 3.f);
            }
        }
        line(Point2F(x0, y + h + 8), Point2F(x1, y + h + 8), 1, rgba(kWhite, .12f));
    }

public:
    void init(ID2D1DeviceContext* context, ID2D1Factory1* f, IDWriteFactory* w) {
        dc = context; factory = f; write = w;
        texts.clear();
        check(dc->CreateSolidColorBrush(rgba(kWhite, 1), &ink), "Create brush");
        const D2D1_GRADIENT_STOP stops[] = {{0, ColorF(0x0A0B0E, .70f)}, {.55f, ColorF(0x0A0B0E, .38f)}, {1, ColorF(0x0A0B0E, 0)}};
        ComPtr<ID2D1GradientStopCollection> coll;
        check(dc->CreateGradientStopCollection(stops, 3, &coll), "Create gradient stops");
        check(dc->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(0, 0), Point2F(0, 0), 100, 100), coll.Get(), &shade), "Create vignette");
        D2D1_STROKE_STYLE_PROPERTIES1 rp = StrokeStyleProperties1(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
        D2D1_STROKE_STYLE_PROPERTIES1 fp = StrokeStyleProperties1(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT);
        ComPtr<ID2D1StrokeStyle1> r1, f1;
        check(factory->CreateStrokeStyle(rp, nullptr, 0, &r1), "Create round stroke");
        check(factory->CreateStrokeStyle(fp, nullptr, 0, &f1), "Create flat stroke");
        round = r1; flat = f1;
        for (int i = 0; i < ThemeCount; ++i) {
            const Look& l = kLooks[i];
            analogDigits[i] = format(l.family, l.weight, l.stretch, l.analogSize);
            digitalDigits[i] = format(l.family, l.weight, l.stretch, l.digitalSize);
            gearFont[i] = format(l.family, DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_NORMAL, 27);
        }
        dialNumbers = format(L"Bahnschrift", DWRITE_FONT_WEIGHT_LIGHT, DWRITE_FONT_STRETCH_NORMAL, 13);
        label = format(L"Bahnschrift", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 10.5f);
        tiny = format(L"Bahnschrift", DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 9);
    }
    void release() {
        texts.clear(); ink.Reset(); shade.Reset(); round.Reset(); flat.Reset();
        for (auto& f : analogDigits) f.Reset();
        for (auto& f : digitalDigits) f.Reset();
        for (auto& f : gearFont) f.Reset();
        dialNumbers.Reset(); label.Reset(); tiny.Reset();
        dc = nullptr; factory = nullptr; write = nullptr;
    }
    // Draws one dial with its top-left at the current transform `origin`.
    void paint(const State& s, const Motion& m, const D2D1_MATRIX_3X2_F& origin) {
        const int theme = std::clamp(s.theme, 0, ThemeCount - 1);
        alpha = m.shown() * std::clamp(s.opacity, .1f, 1.f);
        pink = s.accent & 0xFFFFFF;
        maroon = darken(pink, .76f);
        pinkDim = darken(pink, .52f);
        if (alpha <= .002f) return;
        // entering/leaving: a slight scale from the dial's centre with the fade
        const D2D1_POINT_2F pivot = s.style == Digital ? Point2F(230, 110) : Point2F(190, 160);
        const float sc = mix(.94f, 1, easeOut(alpha));
        base = Matrix3x2F::Scale(sc, sc, pivot) * origin;
        setT(Matrix3x2F::Identity());
        if (s.style == Digital) digital(theme, s, m);
        else analog(theme, s, m);
        dc->SetTransform(origin);
    }
    IDWriteFactory* dwrite() { return write; }
    void caption(const std::wstring& s, float cx, float baseline) {   // sheet labels
        alpha = 1;
        base = Matrix3x2F::Identity();
        setT(Matrix3x2F::Identity());
        putCentred(text(label.Get(), s, 3.f), cx, baseline, rgba(kWhite, .55f));
    }
};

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
    float scale = 1;
    int style = -1;
    UINT pxW = 0, pxH = 0;
    bool shown = false, rebuilding = false, dirty = true;
    double recoverAt = 0, nextPlace = 0, lastStep = 0, lastFrame = -never;
    double statFrom = 0, drawTime = 0;
    int frames = 0;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> immediate;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> windowTarget;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID2D1Factory1> factory;
    ComPtr<ID2D1DeviceContext> dc;
    ComPtr<ID2D1Bitmap1> target;
    ComPtr<IDWriteFactory> write;
    Painter painter;
    Motion motion;
    State st;
    bool hasState = false;
    double lastNews = 0, staleUntil = 0;   // when the add-on last sent anything; end of a pause-menu hide
    HANDLE frameReady = nullptr;           // the swap chain's "ready for a frame" signal

    float boxW() const { return style == Digital ? digitalW : analogW; }
    float boxH() const { return style == Digital ? digitalH : analogH; }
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
        const int want = st.style == Digital ? Digital : Analog;
        const float s = std::clamp(std::min({H / 1080.f * .72f * st.size / 100.f, W / analogW, H / analogH}), .35f, 4.f);
        if (want != style || std::abs(s - scale) > .001f || !pxW) { style = want; resize(s); }
        const int x = origin.x + int((W - pxW) * unit(st.x / 100.f));
        const int y = origin.y + int((H - pxH) * unit(st.y / 100.f));
        RECT now{};
        GetWindowRect(hwnd, &now);
        if (now.left != x || now.top != y || UINT(now.right - now.left) != pxW || UINT(now.bottom - now.top) != pxH)
            SetWindowPos(hwnd, nullptr, x, y, int(pxW), int(pxH), SWP_NOACTIVATE | SWP_NOZORDER);
        return true;
    }
    void resize(float s) {
        scale = s;
        pxW = UINT(std::ceil(boxW() * s));
        pxH = UINT(std::ceil(boxH() * s));
        if (!swap) return;
        dc->SetTarget(nullptr);
        target.Reset();
        immediate->ClearState();
        immediate->Flush();
        check(swap->ResizeBuffers(0, pxW, pxH, DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT), "Resize swap chain");
        bindTarget();
        dirty = true;
    }
    void setShown(bool on) {
        if (on == shown) return;
        shown = on;
        ShowWindow(hwnd, on ? SW_SHOWNOACTIVATE : SW_HIDE);
        if (on) dirty = true;
    }
    void bindTarget() {
        ComPtr<IDXGISurface> surface;
        check(swap->GetBuffer(0, IID_PPV_ARGS(&surface)), "Get swap-chain surface");
        const auto props = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale);
        check(dc->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target), "Create swap target");
        dc->SetTarget(target.Get());
        dc->SetDpi(96 * scale, 96 * scale);
    }
    void gpu() {
        const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate);
        if (FAILED(hr)) check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &d3d, nullptr, &immediate), "Create D3D11 device");
        ComPtr<IDXGIDevice> dxgi;
        check(d3d.As(&dxgi), "Query DXGI device");
        ComPtr<IDXGIAdapter> adapter;
        check(dxgi->GetAdapter(&adapter), "Get adapter");
        ComPtr<IDXGIFactory2> dxFactory;
        check(adapter->GetParent(IID_PPV_ARGS(&dxFactory)), "Get DXGI factory");
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = pxW; desc.Height = pxH; desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH; desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        check(dxFactory->CreateSwapChainForComposition(d3d.Get(), &desc, nullptr, &swap), "Create composition swap chain");
        ComPtr<IDXGISwapChain2> swap2;
        if (SUCCEEDED(swap.As(&swap2))) { swap2->SetMaximumFrameLatency(1); frameReady = swap2->GetFrameLatencyWaitableObject(); }
        check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()), "Create D2D factory");
        ComPtr<ID2D1Device> device;
        check(factory->CreateDevice(dxgi.Get(), &device), "Create D2D device");
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc), "Create D2D context");
        bindTarget();
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        check(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&comp)), "Create DirectComposition device");
        check(comp->CreateTargetForHwnd(hwnd, TRUE, &windowTarget), "Create composition target");
        check(comp->CreateVisual(&visual), "Create composition visual");
        check(visual->SetContent(swap.Get()), "Set composition content");
        check(windowTarget->SetRoot(visual.Get()), "Set composition root");
        check(comp->Commit(), "Commit composition");
        if (!write) check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())), "Create DirectWrite");
        painter.init(dc.Get(), factory.Get(), write.Get());
    }
    void releaseGraphics() noexcept {
        painter.release();
        if (dc) dc->SetTarget(nullptr);
        if (visual) visual->SetContent(nullptr);
        if (windowTarget) windowTarget->SetRoot(nullptr);
        if (comp) comp->Commit();
        if (immediate) { immediate->ClearState(); immediate->Flush(); }
        target.Reset(); dc.Reset(); factory.Reset();
        if (frameReady) { CloseHandle(frameReady); frameReady = nullptr; }
        visual.Reset(); windowTarget.Reset(); comp.Reset(); swap.Reset();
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
        painter.paint(drawn, motion, Matrix3x2F::Identity());
        return dc->EndDraw();
    }
    void waitUntil(double wake) {
        const double delay = wake - clockNow();
        if (delay <= 0) return;
        HANDLE handles[2] = {g_wake, timer};
        DWORD count = 1;
        if (timer && delay < 3600) {
            LARGE_INTEGER due{};
            due.QuadPart = -static_cast<LONGLONG>((std::max)(1., delay * 10000000));
            if (SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) count = 2;
        }
        MsgWaitForMultipleObjectsEx(count, handles, count == 2 ? INFINITE : DWORD(std::min(delay * 1000, 1000.)), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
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
            bool fresh = false;
            try {
                if (!hwnd) {
                    game = findGame(nullptr);
                    if (!game) { waitUntil(now + .5); continue; }
                    makeWindow();
                    if (!place()) { waitUntil(now + .5); continue; }
                    gpu();
                    graphicsUp = true;
                    say("dial ready (%ux%u px)", pxW, pxH);
                }
                if (rebuilding) {
                    if (now >= recoverAt) recover();
                    if (rebuilding) { waitUntil(recoverAt); continue; }
                }
                {
                    std::lock_guard<std::mutex> guard(g_lock);
                    if (g_hasState) {
                        lastNews = now;
                        const State& n = g_pending;
                        // the add-on sends every tick; only a real change counts as news
                        fresh = !hasState || n.show != st.show || n.theme != st.theme || n.style != st.style ||
                            std::abs(n.speed - st.speed) > .02f || std::abs(n.rpm - st.rpm) > 2 || n.gear != st.gear ||
                            n.hasGear != st.hasGear || n.hasRpm != st.hasRpm || n.abs != st.abs || n.tcs != st.tcs ||
                            n.stm != st.stm || n.units != st.units || n.x != st.x || n.y != st.y || n.size != st.size ||
                            n.redlineRpm != st.redlineRpm || n.limitRpm != st.limitRpm || n.assists != st.assists ||
                            n.topSpeed != st.topSpeed || n.accent != st.accent || n.opacity != st.opacity;
                        st = n;
                        g_hasState = false;
                    }
                }
                if (fresh && !hasState) { hasState = true; State off = st; off.show = false; motion.settle(off); }
                if (now >= nextPlace || fresh) {
                    nextPlace = now + .1;
                    const bool where = place();
                    setShown(where && ((st.show && now - lastNews <= .35) || motion.entry.x > 0 || motion.entry.active()));
                }
            } catch (const GraphicsError& e) {
                if (graphicsUp && lostDevice(e.code)) { scheduleRecovery(e.code, e.what()); continue; }
                throw;
            }
            // The game stops our ticks in its pause menu and while loading: no news for a moment hides the dial.
            const bool stale = hasState && now - lastNews > .35;
            if (stale) staleUntil = now + .6;
            State eff = st;
            if (stale) eff.show = false;
            else if (now < staleUntil) eff.sweep = false;   // back from the pause menu: no ignition sweep
            if (stale && shown && !motion.entry.active() && motion.entry.x <= 0) setShown(false);
            if (!shown) { lastStep = now; waitUntil(std::min(nextPlace, now + .25)); continue; }
            const bool busy = fresh || dirty || motion.busy(eff) || eff.show != motion.wasShown;
            const double renderAt = lastFrame + period;
            if (busy && now >= renderAt) {
                const double real = now - lastStep;
                // a busy graphics card: skip this frame rather than wait for it
                if (frameReady && WaitForSingleObject(frameReady, 0) != WAIT_OBJECT_0) { waitUntil(now + .002); continue; }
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
                const HRESULT hr = swap->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
                if (FAILED(hr) && hr != DXGI_ERROR_WAS_STILL_DRAWING) {
                    if (lostDevice(hr)) { scheduleRecovery(hr, "Present"); continue; }
                    say("present stopped (0x%08lx)", static_cast<unsigned long>(hr));
                    return;
                }
                drawTime += clockNow() - t0;
                ++frames;
                lastFrame = now;
                dirty = hr == DXGI_ERROR_WAS_STILL_DRAWING;
                if (!eff.show && !motion.entry.active() && motion.entry.x <= 0) setShown(false);
                if (now - statFrom > 10) {
                    say("%d frames in %.0f s, %.2f ms each to draw", frames, now - statFrom, frames ? drawTime * 1000 / frames : 0.);
                    statFrom = now; frames = 0; drawTime = 0;
                }
            } else {
                if (!busy) lastStep = now;
                waitUntil(busy ? renderAt : std::min(nextPlace, now + .5));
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

}  // namespace

bool start() {
    if (g_alive) return true;
    if (g_thread.joinable()) g_thread.join();
    if (!g_wake) g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_wake) return false;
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
    g_alive = false;
}

bool running() { return g_alive; }

void update(const State& state) {
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_pending = state;
        g_hasState = true;
    }
    if (g_wake) SetEvent(g_wake);
}

std::vector<std::string> takeLog() {
    std::lock_guard<std::mutex> guard(g_logLock);
    std::vector<std::string> out;
    out.swap(g_log);
    return out;
}

// ---- reference sheets ----------------------------------------------------------------------------------------------------
bool renderSheet(int theme, const wchar_t* pngPath, std::string* error) {
    try {
        constexpr UINT W = 2560, H = 1440;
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
        auto p1 = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, fmt);
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p1, &canvas), "Create canvas");
        auto p2 = BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, fmt);
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p2, &readback), "Create readback");
        ComPtr<IDWriteFactory> write;
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())), "Create DirectWrite");
        Painter painter;
        painter.init(dc.Get(), factory.Get(), write.Get());
        dc->SetTarget(canvas.Get());
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        dc->BeginDraw();
        dc->Clear(ColorF(0x222327));

        struct Shot { const wchar_t* name; float speed, rpm; int gear, old; float shiftAge; };
        const Shot shots[4] = {{L"idle", 0, 800, 0, 0, 9}, {L"cruise", 87, 2900, 4, 4, 9},
                               {L"redline", 164, 7700, 5, 5, 9}, {L"shift", 164, 6250, 6, 5, .16f}};
        const float sc = 1.25f;
        for (int style = 0; style < 2; ++style) {
            for (int i = 0; i < 4; ++i) {
                State s;
                s.show = true; s.theme = theme; s.style = style; s.units = 1;
                s.hasRpm = true; s.rpm = shots[i].rpm; s.idleRpm = 800; s.redlineRpm = 7000; s.limitRpm = 7800;
                s.hasGear = true; s.gear = shots[i].gear; s.speed = shots[i].speed;
                Motion m;
                m.settle(s);
                m.oldGear = shots[i].old; m.shiftAge = shots[i].shiftAge; m.shiftDir = 1;
                m.t = 1.3;
                const float cx = 350 + i * 620.f;
                const float boxW = style ? digitalW : analogW;
                const float x = cx - boxW * sc / 2;
                const float y = style ? 850.f : 120.f;
                painter.paint(s, m, Matrix3x2F::Scale(sc, sc) * Matrix3x2F::Translation(x, y));
                dc->SetTransform(Matrix3x2F::Identity());
                painter.caption(shots[i].name, cx, style ? 1235.f : 710.f);
            }
        }
        dc->SetTransform(Matrix3x2F::Identity());
        ComPtr<ID2D1SolidColorBrush> rule;
        dc->CreateSolidColorBrush(ColorF(0xFFFFFF, .06f), &rule);
        dc->DrawLine(Point2F(140, 790), Point2F(2420, 790), rule.Get(), 1);
        check(dc->EndDraw(), "Draw sheet");
        check(readback->CopyFromBitmap(nullptr, canvas.Get(), nullptr), "Copy sheet");
        D2D1_MAPPED_RECT mapped{};
        check(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "Map sheet");

        ComPtr<IWICImagingFactory> wic;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)), "Create WIC");
        ComPtr<IWICStream> stream;
        check(wic->CreateStream(&stream), "Create stream");
        check(stream->InitializeFromFilename(pngPath, GENERIC_WRITE), "Open PNG");
        ComPtr<IWICBitmapEncoder> enc;
        check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc), "Create PNG encoder");
        check(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Init encoder");
        ComPtr<IWICBitmapFrameEncode> frame;
        check(enc->CreateNewFrame(&frame, nullptr), "New frame");
        check(frame->Initialize(nullptr), "Init frame");
        check(frame->SetSize(W, H), "Frame size");
        WICPixelFormatGUID pf = GUID_WICPixelFormat32bppPBGRA;
        check(frame->SetPixelFormat(&pf), "Frame format");
        check(frame->WritePixels(H, mapped.pitch, mapped.pitch * H, mapped.bits), "Write pixels");
        readback->Unmap();
        check(frame->Commit(), "Commit frame");
        check(enc->Commit(), "Commit PNG");
        painter.release();
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

bool recordGrid(int style, double seconds, int fps, float scale, State (*drive)(double), const wchar_t* folder, std::string* error) {
    try {
        const float boxW = style == Digital ? digitalW : analogW, boxH = style == Digital ? digitalH : analogH;
        const float cellW = boxW * scale, gap = 18 * scale;
        const UINT W = UINT(std::ceil(4 * cellW + 3 * gap + 2 * gap)), H = UINT(std::ceil(boxH * scale + 2 * gap));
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
        auto p1 = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, fmt);
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p1, &canvas), "Create canvas");
        auto p2 = BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, fmt);
        check(dc->CreateBitmap(SizeU(W, H), nullptr, 0, &p2, &readback), "Create readback");
        ComPtr<IDWriteFactory> write;
        check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())), "Create DirectWrite");
        ComPtr<IWICImagingFactory> wic;
        check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)), "Create WIC");
        Painter painter;
        painter.init(dc.Get(), factory.Get(), write.Get());
        dc->SetTarget(canvas.Get());
        dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        ComPtr<ID2D1LinearGradientBrush> sky;
        {
            const D2D1_GRADIENT_STOP stops[] = {{0, ColorF(0x2A2D36)}, {1, ColorF(0x15161A)}};
            ComPtr<ID2D1GradientStopCollection> coll;
            check(dc->CreateGradientStopCollection(stops, 2, &coll), "Background stops");
            check(dc->CreateLinearGradientBrush(LinearGradientBrushProperties(Point2F(0, 0), Point2F(0, float(H))), coll.Get(), &sky), "Background");
        }
        Motion m;
        State first = drive(0);
        first.show = false;
        m.settle(first);
        const int frames = int(seconds * fps);
        for (int f = 0; f < frames; ++f) {
            State s = drive(double(f) / fps);
            s.style = style;
            m.step(s, 1.0 / fps);
            dc->BeginDraw();
            dc->SetTransform(Matrix3x2F::Identity());
            dc->FillRectangle(RectF(0, 0, float(W), float(H)), sky.Get());
            for (int t = 0; t < ThemeCount; ++t) {
                State one = s;
                one.theme = t;
                const float x = gap + t * (cellW + gap);
                painter.paint(one, m, Matrix3x2F::Scale(scale, scale) * Matrix3x2F::Translation(x, gap));
            }
            check(dc->EndDraw(), "Draw frame");
            check(readback->CopyFromBitmap(nullptr, canvas.Get(), nullptr), "Copy frame");
            D2D1_MAPPED_RECT mapped{};
            check(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "Map frame");
            wchar_t path[600];
            swprintf(path, 600, L"%ls\\frame-%04d.png", folder, f);
            ComPtr<IWICStream> stream;
            check(wic->CreateStream(&stream), "Create stream");
            check(stream->InitializeFromFilename(path, GENERIC_WRITE), "Open PNG");
            ComPtr<IWICBitmapEncoder> enc;
            check(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc), "PNG encoder");
            check(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Init encoder");
            ComPtr<IWICBitmapFrameEncode> frame;
            check(enc->CreateNewFrame(&frame, nullptr), "New frame");
            check(frame->Initialize(nullptr), "Init frame");
            check(frame->SetSize(W, H), "Frame size");
            WICPixelFormatGUID pf = GUID_WICPixelFormat32bppPBGRA;
            check(frame->SetPixelFormat(&pf), "Frame format");
            check(frame->WritePixels(H, mapped.pitch, mapped.pitch * H, mapped.bits), "Write pixels");
            readback->Unmap();
            check(frame->Commit(), "Commit frame");
            check(enc->Commit(), "Commit PNG");
        }
        painter.release();
        return true;
    } catch (const std::exception& e) {
        if (error) *error = e.what();
        return false;
    }
}

}  // namespace speedfx
