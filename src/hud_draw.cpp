#define NOMINMAX
#include "hud.h"
#include <d2d1_1helper.h>
#include <d2d1effects.h>
#include <dwrite_3.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <vector>
#include "hud_fonts.h"
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dxguid.lib")

using Microsoft::WRL::ComPtr;
using namespace D2D1;

namespace hud {
namespace {

constexpr float kPi = 3.14159265f, kTau = kPi * 2, kRad = kPi / 180;
float unit(float v) { return std::clamp(v, 0.f, 1.f); }
float mix(float a, float b, float t) { return a + (b - a) * t; }
float smooth(float t) { t = unit(t); return t * t * (3 - 2 * t); }
void must(HRESULT hr, const char* what) { if (FAILED(hr)) throw std::runtime_error(what); }
struct P2 { float x, y; };
P2 polar(float r, float deg) { return {std::sin(deg * kRad) * r, -std::cos(deg * kRad) * r}; }

// ---- text ----------------------------------------------------------------------------------------------------------------
struct FontPick { const char* name; const wchar_t* family; int weight; DWRITE_FONT_STRETCH stretch; bool ours; };
const FontPick kFonts[] = {
    {"Geist", L"Geist", 600, DWRITE_FONT_STRETCH_NORMAL, true}, {"GeistMid", L"Geist", 500, DWRITE_FONT_STRETCH_NORMAL, true}, {"GeistLight", L"Segoe UI", 300, DWRITE_FONT_STRETCH_NORMAL, false},
    {"Bahn", L"Bahnschrift", 600, DWRITE_FONT_STRETCH_SEMI_CONDENSED, false}, {"BahnTight", L"Bahnschrift", 600, DWRITE_FONT_STRETCH_CONDENSED, false}, {"BahnHeavy", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_SEMI_CONDENSED, false},
    {"Light", L"Segoe UI", 200, DWRITE_FONT_STRETCH_NORMAL, false},
    // Speedo Studio's other fonts aren't shipped with the mod: the closest thing Windows has.
    {"Saira", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_CONDENSED, false}, {"SairaBlack", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_CONDENSED, false}, {"Barlow", L"Bahnschrift", 600, DWRITE_FONT_STRETCH_CONDENSED, false},
    {"Sofia", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_CONDENSED, false}, {"Chakra", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_NORMAL, false}, {"Oxanium", L"Bahnschrift", 700, DWRITE_FONT_STRETCH_NORMAL, false},
    {"Michroma", L"Segoe UI", 600, DWRITE_FONT_STRETCH_NORMAL, false}, {"Kanit", L"Segoe UI", 800, DWRITE_FONT_STRETCH_NORMAL, false}, {"Segment", L"Consolas", 700, DWRITE_FONT_STRETCH_NORMAL, false},
};
struct Text { ComPtr<IDWriteTextLayout> layout; float width = 0, base = 0; };

// Text is laid out once with capitals 70 units high and scaled when drawn.
class Letters {
    std::mutex lock;
    ComPtr<IDWriteFactory> write;
    ComPtr<IDWriteFactory5> write5;
    ComPtr<IDWriteInMemoryFontFileLoader> loader;
    ComPtr<IDWriteFontCollection1> ours;
    std::unordered_map<std::string, ComPtr<IDWriteTextFormat>> formats;
    std::unordered_map<std::string, Text> texts;

    void start() {
        if (write) return;
        // A factory of our own: the shared one would outlive the add-on and keep pointing into it.
        must(DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf())), "Create DirectWrite");
        ComPtr<IDWriteFontSetBuilder1> builder;
        ComPtr<IDWriteFontSet> set;
        if (FAILED(write.As(&write5)) || FAILED(write5->CreateInMemoryFontFileLoader(&loader)) || FAILED(write5->RegisterFontFileLoader(loader.Get()))) { loader.Reset(); return; }
        if (FAILED(write5->CreateFontSetBuilder(&builder))) return;
        const std::pair<const unsigned char*, UINT32> files[] = {{kGeistMedium, UINT32(sizeof kGeistMedium)}, {kGeistSemiBold, UINT32(sizeof kGeistSemiBold)}};
        for (const auto& f : files) {
            ComPtr<IDWriteFontFile> file;
            if (FAILED(loader->CreateInMemoryFontFileReference(write5.Get(), f.first, f.second, nullptr, &file)) || FAILED(builder->AddFontFile(file.Get()))) return;
        }
        if (FAILED(builder->CreateFontSet(&set)) || FAILED(write5->CreateFontCollectionFromFontSet(set.Get(), &ours))) ours.Reset();
    }

public:
    ~Letters() { stop(); }
    void stop() {
        std::lock_guard<std::mutex> guard(lock);
        texts.clear(); formats.clear(); ours.Reset();
        if (loader && write5) write5->UnregisterFontFileLoader(loader.Get());
        loader.Reset(); write5.Reset(); write.Reset();
    }
    Text get(const std::string& font, const std::string& utf8, float track, int weight) {
        std::lock_guard<std::mutex> guard(lock);
        start();
        char style[80];
        snprintf(style, sizeof style, "%.40s|%d|", font.c_str(), weight);
        char spacing[24];
        snprintf(spacing, sizeof spacing, "%.3f|", track);
        const std::string key = std::string(style) + spacing + utf8;
        const auto known = texts.find(key);
        if (known != texts.end()) return known->second;
        auto& format = formats[style];
        if (!format) {
            const FontPick* pick = &kFonts[9];
            for (const auto& f : kFonts) if (font == f.name) pick = &f;
            const bool own = pick->ours && ours;
            must(write->CreateTextFormat(pick->ours && !ours ? L"Segoe UI" : pick->family, own ? ours.Get() : nullptr, DWRITE_FONT_WEIGHT(weight ? weight : pick->weight),
                DWRITE_FONT_STYLE_NORMAL, pick->stretch, 100, L"en-us", &format), "Create text format");
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        std::wstring s(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), s.data(), int(s.size()));
        Text t;
        must(write->CreateTextLayout(s.c_str(), UINT32(s.size()), format.Get(), 16384, 512, &t.layout), "Create text layout");
        ComPtr<IDWriteTextLayout1> spaced;
        if (track && SUCCEEDED(t.layout.As(&spaced))) spaced->SetCharacterSpacing(0, track * 70, 0, DWRITE_TEXT_RANGE{0, UINT32(s.size())});
        DWRITE_TEXT_METRICS m{};
        t.layout->GetMetrics(&m);
        DWRITE_LINE_METRICS line{};
        UINT32 lines = 0;
        t.layout->GetLineMetrics(&line, 1, &lines);
        t.width = m.widthIncludingTrailingWhitespace;
        t.base = line.baseline;
        if (texts.size() > 900) texts.clear();                 // numbers that change all the time
        texts.emplace(key, t);
        return t;
    }
};
Letters& letters() { static Letters* all = new Letters; return *all; }   // closed by closeText(), not while the process ends

// ---- colours ---------------------------------------------------------------------------------------------------------------
using Rgb = std::array<float, 3>;
struct Palette { Rgb ink, accent, hot, warm, good, track, panel; };
Rgb rgbOf(unsigned v) { return {float(v >> 16 & 255), float(v >> 8 & 255), float(v & 255)}; }
bool hexOf(const std::string& s, Rgb& out) {
    if (s.size() < 7 || s[0] != '#') return false;
    char* end = nullptr;
    const std::string d = s.substr(1, 6);
    const unsigned long v = std::strtoul(d.c_str(), &end, 16);
    if (end != d.c_str() + 6) return false;
    out = rgbOf(unsigned(v));
    return true;
}
Rgb blend(Rgb a, Rgb b, float t) { t = unit(t); for (int i = 0; i < 3; ++i) a[i] = std::round(mix(a[i], b[i], t)); return a; }
// A colour of a part: one of the palette's ("$accent") or its own ("#rrggbb").
struct Tint {
    Rgb rgb{255, 255, 255};
    bool fixed = true;
};

// ---- a canvas over Direct2D --------------------------------------------------------------------------------------------------
struct Fill {
    D2D1_COLOR_F color = ColorF(1.f, 1.f, 1.f, 1.f);
    int kind = 0;                                           // 0 plain, 1 linear, 2 radial
    P2 a{}, b{};
    float r0 = 0, r1 = 1;
    std::vector<D2D1_GRADIENT_STOP> stops;
    Fill() = default;
    Fill(D2D1_COLOR_F c) : color(c) {}
    Fill& stop(float at, D2D1_COLOR_F c) { stops.push_back({unit(at), c}); return *this; }
};
Fill linear(float x0, float y0, float x1, float y1) { Fill f; f.kind = 1; f.a = {x0, y0}; f.b = {x1, y1}; return f; }
Fill radial(float x0, float y0, float r0, float x1, float y1, float r1) { Fill f; f.kind = 2; f.a = {x0, y0}; f.b = {x1, y1}; f.r0 = r0; f.r1 = r1; return f; }
D2D1_COLOR_F white(float a) { return ColorF(1.f, 1.f, 1.f, unit(a)); }
D2D1_COLOR_F black(float a) { return ColorF(0.f, 0.f, 0.f, unit(a)); }

class Canvas {
    struct State {
        D2D1_MATRIX_3X2_F m = Matrix3x2F::Identity();
        float alpha = 1, width = 1;
        Fill fill, stroke;
        bool round = false;
        std::vector<float> dash;
        D2D1_COLOR_F glow = ColorF(0, 0.f);
        float glowSize = 0;
        int layers = 0;
    } s;
    std::vector<State> stack;
    struct Op { char kind; float v[6]; };                   // M, L, Q, C, Z, and A: centre, radius, from, to
    std::vector<Op> ops;
    P2 pen{};
    int depth = 0;                                          // layers open now: no glow inside

    struct Glow { ComPtr<ID2D1Geometry> shape; ComPtr<IDWriteTextLayout> text; P2 at{}; D2D1_MATRIX_3X2_F m; D2D1_COLOR_F color; float width; bool round; float size; };
    std::vector<Glow> glows;
    std::unordered_map<std::string, ComPtr<ID2D1PathGeometry>> svg;

public:
    ID2D1DeviceContext* dc = nullptr;
    ID2D1Factory1* factory = nullptr;
    ComPtr<ID2D1SolidColorBrush> ink;
    ComPtr<ID2D1StrokeStyle1> roundStyle, flatStyle;

    void init(ID2D1DeviceContext* context, ID2D1Factory1* f) {
        dc = context; factory = f;
        must(dc->CreateSolidColorBrush(white(1), &ink), "Create brush");
        must(f->CreateStrokeStyle(StrokeStyleProperties1(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND), nullptr, 0, &roundStyle), "Create stroke style");
        must(f->CreateStrokeStyle(StrokeStyleProperties1(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND), nullptr, 0, &flatStyle), "Create stroke style");
    }
    void release() { glows.clear(); svg.clear(); ink.Reset(); roundStyle.Reset(); flatStyle.Reset(); stack.clear(); dc = nullptr; factory = nullptr; }

    void reset(const D2D1_MATRIX_3X2_F& m, float alpha) { s = State(); s.m = m; s.alpha = alpha; stack.clear(); depth = 0; }
    void save() { stack.push_back(s); s.layers = 0; }
    void restore() {
        for (; s.layers > 0; --s.layers) { dc->PopLayer(); --depth; }
        if (!stack.empty()) { s = std::move(stack.back()); stack.pop_back(); }
    }
    void unwind() { while (!stack.empty()) restore(); for (; s.layers > 0; --s.layers) { dc->PopLayer(); --depth; } }

    void translate(float x, float y) { s.m = Matrix3x2F::Translation(x, y) * s.m; }
    void scale(float x, float y) { s.m = Matrix3x2F::Scale(x, y) * s.m; }
    void rotate(float deg) { s.m = Matrix3x2F::Rotation(deg) * s.m; }
    void fade(float a) { s.alpha *= a; }
    float alpha() const { return s.alpha; }
    void fillWith(Fill f) { s.fill = std::move(f); }
    void strokeWith(Fill f) { s.stroke = std::move(f); }
    void width(float w) { s.width = w; }
    void round(bool on) { s.round = on; }
    void dash(std::vector<float> d) { s.dash = std::move(d); }
    void glow(D2D1_COLOR_F c, float size) { s.glow = c; s.glowSize = size; }
    void noGlow() { s.glowSize = 0; }

    void begin() { ops.clear(); }
    void move(float x, float y) { ops.push_back({'M', {x, y}}); pen = {x, y}; }
    void line(float x, float y) { if (ops.empty()) return move(x, y); ops.push_back({'L', {x, y}}); pen = {x, y}; }
    void move(P2 p) { move(p.x, p.y); }
    void line(P2 p) { line(p.x, p.y); }
    void quad(float a, float b, float x, float y) { ops.push_back({'Q', {a, b, x, y}}); pen = {x, y}; }
    void cubic(float a, float b, float c, float d, float x, float y) { ops.push_back({'C', {a, b, c, d, x, y}}); pen = {x, y}; }
    void close() { ops.push_back({'Z', {}}); }
    // Degrees, 0 at the top, clockwise; joined to the path so far by a line.
    void arc(float cx, float cy, float r, float from, float to) {
        const P2 a = polar(r, from);
        if (ops.empty() || ops.back().kind == 'Z') move(cx + a.x, cy + a.y); else line(cx + a.x, cy + a.y);
        ops.push_back({'A', {cx, cy, r, from, to}});
        const P2 b = polar(r, to);
        pen = {cx + b.x, cy + b.y};
    }
    void circle(float cx, float cy, float r) { const P2 a = polar(r, 0); move(cx + a.x, cy + a.y); ops.push_back({'A', {cx, cy, r, 0, 360}}); close(); }
    void rect(float x, float y, float w, float h) { move(x, y); line(x + w, y); line(x + w, y + h); line(x, y + h); close(); }
    void roundRect(float x, float y, float w, float h, float r) { box(x, y, w, h, r, 0); }
    // A box with round corners; sl: how far its top leans to the right.
    void box(float x, float y, float w, float h, float r, float sl) {
        const P2 p[4] = {{x + sl, y}, {x + w + sl, y}, {x + w - sl, y + h}, {x - sl, y + h}};
        r = std::max(0.f, std::min({r, std::abs(w) / 2, std::abs(h) / 2}));
        for (int i = 0; i < 4; ++i) {
            const P2 c = p[i], a = p[(i + 3) % 4], b = p[(i + 1) % 4];
            const float la = std::max(.001f, std::hypot(a.x - c.x, a.y - c.y)), lb = std::max(.001f, std::hypot(b.x - c.x, b.y - c.y));
            const P2 s0{c.x + (a.x - c.x) / la * r, c.y + (a.y - c.y) / la * r}, s1{c.x + (b.x - c.x) / lb * r, c.y + (b.y - c.y) / lb * r};
            if (i) line(s0); else move(s0);
            constexpr float k = .5523f;
            if (r > 0) cubic(mix(s0.x, c.x, k), mix(s0.y, c.y, k), mix(s1.x, c.x, k), mix(s1.y, c.y, k), s1.x, s1.y);
        }
        close();
    }
    void ellipse(float cx, float cy, float rx, float ry) {
        constexpr float k = .5523f;
        move(cx + rx, cy);
        cubic(cx + rx, cy + ry * k, cx + rx * k, cy + ry, cx, cy + ry); cubic(cx - rx * k, cy + ry, cx - rx, cy + ry * k, cx - rx, cy);
        cubic(cx - rx, cy - ry * k, cx - rx * k, cy - ry, cx, cy - ry); cubic(cx + rx * k, cy - ry, cx + rx, cy - ry * k, cx + rx, cy);
        close();
    }

    void fill() { paint(shape().Get(), true); }
    void stroke() { paint(shape().Get(), false); }
    void clip() { layer(shape().Get(), nullptr); }
    // Everything up to the matching restore() fades out towards the edge of an ellipse w x h around the origin.
    void fadeOut(float w, float h) {
        Fill f = radial(0, 0, 0, 0, 0, 1);
        f.stop(0, black(1)).stop(.4f, black(.95f)).stop(.55f, black(.82f)).stop(.7f, black(.55f)).stop(.82f, black(.26f)).stop(.92f, black(.07f)).stop(1, black(0));
        ComPtr<ID2D1Brush> b = brush(f, 1);
        if (b) b->SetTransform(Matrix3x2F::Scale(w / 2, h / 2));
        layer(nullptr, b.Get());
    }

    ComPtr<ID2D1PathGeometry> path(const std::string& d) {
        const auto known = svg.find(d);
        if (known != svg.end()) return known->second;
        if (svg.size() > 400) svg.clear();
        return svg[d] = parsePath(d);
    }
    void fill(ID2D1Geometry* g) { paint(g, true); }
    void stroke(ID2D1Geometry* g) { paint(g, false); }

    void write(const Text& t, float x, float scaled) {      // the text's left end on the baseline at the origin
        if (!t.layout) return;
        const auto m = Matrix3x2F::Scale(scaled, scaled) * Matrix3x2F::Translation(x, 0) * s.m;
        const P2 at{0, -t.base};
        if (s.glowSize > 0 && !depth) { D2D1_COLOR_F c = s.glow; c.a *= s.alpha * s.fill.color.a; glows.push_back({nullptr, t.layout, at, m, c, 0, false, s.glowSize}); }
        D2D1_COLOR_F c = s.fill.color;
        c.a *= s.alpha;
        if (c.a <= .003f) return;
        ink->SetColor(c);
        dc->SetTransform(m);
        dc->DrawTextLayout(Point2F(at.x, at.y), t.layout.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    }

    // Draws the collected glows of one softness, plain; the caller blurs them.
    static int softness(float size) { return size <= 6 ? 0 : size <= 10 ? 1 : size <= 16 ? 2 : 3; }
    static constexpr float kSigma[4] = {2.4f, 4.4f, 7.f, 10.5f};
    bool hasGlow(int soft) const { for (const auto& g : glows) if (softness(g.size) == soft) return true; return false; }
    void drawGlow(int soft) {
        for (const auto& g : glows) {
            if (softness(g.size) != soft || g.color.a <= .003f) continue;
            dc->SetTransform(g.m);
            ink->SetColor(g.color);
            if (g.text) dc->DrawTextLayout(Point2F(g.at.x, g.at.y), g.text.Get(), ink.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
            else if (g.width > 0) dc->DrawGeometry(g.shape.Get(), ink.Get(), g.width, g.round ? roundStyle.Get() : flatStyle.Get());
            else dc->FillGeometry(g.shape.Get(), ink.Get());
        }
    }
    void clearGlow() { glows.clear(); }

private:
    void layer(ID2D1Geometry* mask, ID2D1Brush* opacity) {
        dc->SetTransform(s.m);
        dc->PushLayer(LayerParameters1(InfiniteRect(), mask, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, IdentityMatrix(), 1, opacity), nullptr);
        ++s.layers; ++depth;
    }
    ComPtr<ID2D1Brush> brush(const Fill& f, float alpha) {
        if (!f.kind) {
            D2D1_COLOR_F c = f.color;
            c.a *= alpha;
            if (c.a <= .003f) return nullptr;
            ink->SetColor(c);
            return ink;
        }
        std::vector<D2D1_GRADIENT_STOP> stops = f.stops;
        if (stops.empty()) return nullptr;
        if (f.kind == 2) for (auto& q : stops) q.position = (f.r0 + q.position * (f.r1 - f.r0)) / f.r1;
        std::stable_sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.position < b.position; });
        ComPtr<ID2D1GradientStopCollection> all;
        if (FAILED(dc->CreateGradientStopCollection(stops.data(), UINT32(stops.size()), &all))) return nullptr;
        ComPtr<ID2D1Brush> out;
        if (f.kind == 1) {
            ComPtr<ID2D1LinearGradientBrush> b;
            if (FAILED(dc->CreateLinearGradientBrush(LinearGradientBrushProperties(Point2F(f.a.x, f.a.y), Point2F(f.b.x, f.b.y)), BrushProperties(alpha), all.Get(), &b))) return nullptr;
            out = b;
        } else {
            ComPtr<ID2D1RadialGradientBrush> b;
            if (FAILED(dc->CreateRadialGradientBrush(RadialGradientBrushProperties(Point2F(f.b.x, f.b.y), Point2F(f.a.x - f.b.x, f.a.y - f.b.y), f.r1, f.r1), BrushProperties(alpha), all.Get(), &b))) return nullptr;
            out = b;
        }
        return out;
    }
    void paint(ID2D1Geometry* g, bool filled) {
        if (!g) return;
        const Fill& f = filled ? s.fill : s.stroke;
        if (s.glowSize > 0 && !depth) { D2D1_COLOR_F c = s.glow; c.a *= s.alpha * (f.kind ? .75f : f.color.a); glows.push_back({g, nullptr, {}, s.m, c, filled ? 0 : s.width, s.round, s.glowSize}); }
        ComPtr<ID2D1Brush> b = brush(f, s.alpha);
        if (!b) return;
        dc->SetTransform(s.m);
        if (filled) { dc->FillGeometry(g, b.Get()); return; }
        ID2D1StrokeStyle1* style = s.round ? roundStyle.Get() : flatStyle.Get();
        ComPtr<ID2D1StrokeStyle1> dashed;
        if (!s.dash.empty()) {
            std::vector<float> d;
            for (const float v : s.dash) d.push_back(std::max(0.f, v) / std::max(.01f, s.width));
            const auto cap = s.round ? D2D1_CAP_STYLE_ROUND : D2D1_CAP_STYLE_FLAT;
            if (SUCCEEDED(factory->CreateStrokeStyle(StrokeStyleProperties1(cap, cap, cap, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_CUSTOM), d.data(), UINT32(d.size()), &dashed))) style = dashed.Get();
        }
        dc->DrawGeometry(g, b.Get(), s.width, style);
    }
    ComPtr<ID2D1PathGeometry> shape() {
        ComPtr<ID2D1PathGeometry> g;
        ComPtr<ID2D1GeometrySink> sink;
        if (ops.empty() || FAILED(factory->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return nullptr;
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        bool open = false;
        for (const Op& o : ops) {
            const float* v = o.v;
            if (o.kind == 'M') { if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN); sink->BeginFigure(Point2F(v[0], v[1]), D2D1_FIGURE_BEGIN_FILLED); open = true; continue; }
            if (!open) continue;
            switch (o.kind) {
                case 'L': sink->AddLine(Point2F(v[0], v[1])); break;
                case 'Q': sink->AddQuadraticBezier(QuadraticBezierSegment(Point2F(v[0], v[1]), Point2F(v[2], v[3]))); break;
                case 'C': sink->AddBezier(BezierSegment(Point2F(v[0], v[1]), Point2F(v[2], v[3]), Point2F(v[4], v[5]))); break;
                case 'A': {
                    const float span = v[4] - v[3];
                    const int n = std::max(1, int(std::ceil(std::abs(span) / 120)));
                    for (int i = 1; i <= n; ++i) {
                        const P2 q = polar(v[2], v[3] + span * i / n);
                        sink->AddArc(ArcSegment(Point2F(v[0] + q.x, v[1] + q.y), SizeF(v[2], v[2]), 0, span < 0 ? D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE : D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                    }
                    break;
                }
                case 'Z': sink->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; break;
            }
        }
        if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
        return SUCCEEDED(sink->Close()) ? g : nullptr;
    }
    // SVG path data: every command, absolute and relative.
    ComPtr<ID2D1PathGeometry> parsePath(const std::string& d) {
        ComPtr<ID2D1PathGeometry> g;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) return nullptr;
        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        const char* p = d.c_str();
        auto skip = [&] { while (*p == ' ' || *p == ',' || *p == '\n' || *p == '\t' || *p == '\r') ++p; };
        auto number = [&](float& v) {
            skip();
            char buf[32]{};
            size_t n = 0;
            bool dot = false, exp = false;
            while (n < sizeof buf - 1) {
                const char c = *p;
                if (c >= '0' && c <= '9') {}
                else if ((c == '-' || c == '+') && (!n || buf[n - 1] == 'e' || buf[n - 1] == 'E')) {}
                else if (c == '.' && !dot && !exp) dot = true;
                else if ((c == 'e' || c == 'E') && n && !exp) exp = true;
                else break;
                buf[n++] = c; ++p;
            }
            v = std::strtof(buf, nullptr);
            return n > 0 && std::isfinite(v);
        };
        auto flag = [&](float& v) { skip(); if (*p != '0' && *p != '1') return false; v = float(*p++ - '0'); return true; };
        P2 at{}, first{}, ctl{};
        bool open = false;
        char cmd = 0, last = 0;
        auto need = [&] { if (!open) { sink->BeginFigure(Point2F(at.x, at.y), D2D1_FIGURE_BEGIN_FILLED); first = at; open = true; } };
        for (skip(); *p; skip()) {
            if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z')) cmd = *p++;
            else if (cmd == 'M') cmd = 'L';
            else if (cmd == 'm') cmd = 'l';
            const bool rel = cmd >= 'a';
            const char k = char(rel ? cmd - 32 : cmd);
            const float ox = rel ? at.x : 0, oy = rel ? at.y : 0;
            float v[7]{};
            bool ok = true;
            auto read = [&](int n) { for (int i = 0; i < n && ok; ++i) ok = number(v[i]); return ok; };
            if (k == 'M') { if (!read(2)) break; if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN); open = false; at = {ox + v[0], oy + v[1]}; need(); }
            else if (k == 'L') { if (!read(2)) break; need(); at = {ox + v[0], oy + v[1]}; sink->AddLine(Point2F(at.x, at.y)); }
            else if (k == 'H') { if (!read(1)) break; need(); at.x = ox + v[0]; sink->AddLine(Point2F(at.x, at.y)); }
            else if (k == 'V') { if (!read(1)) break; need(); at.y = oy + v[0]; sink->AddLine(Point2F(at.x, at.y)); }
            else if (k == 'C' || k == 'S') {
                P2 c1 = last == 'C' || last == 'S' ? P2{2 * at.x - ctl.x, 2 * at.y - ctl.y} : at;
                if (!read(k == 'C' ? 6 : 4)) break;
                need();
                const float* q = v;
                if (k == 'C') { c1 = {ox + v[0], oy + v[1]}; q = v + 2; }
                ctl = {ox + q[0], oy + q[1]}; at = {ox + q[2], oy + q[3]};
                sink->AddBezier(BezierSegment(Point2F(c1.x, c1.y), Point2F(ctl.x, ctl.y), Point2F(at.x, at.y)));
            } else if (k == 'Q' || k == 'T') {
                const P2 c1 = last == 'Q' || last == 'T' ? P2{2 * at.x - ctl.x, 2 * at.y - ctl.y} : at;
                if (!read(k == 'Q' ? 4 : 2)) break;
                need();
                if (k == 'Q') { ctl = {ox + v[0], oy + v[1]}; at = {ox + v[2], oy + v[3]}; } else { ctl = c1; at = {ox + v[0], oy + v[1]}; }
                sink->AddQuadraticBezier(QuadraticBezierSegment(Point2F(ctl.x, ctl.y), Point2F(at.x, at.y)));
            } else if (k == 'A') {
                ok = number(v[0]) && number(v[1]) && number(v[2]) && flag(v[3]) && flag(v[4]) && number(v[5]) && number(v[6]);
                if (!ok) break;
                need();
                at = {ox + v[5], oy + v[6]};
                sink->AddArc(ArcSegment(Point2F(at.x, at.y), SizeF(std::abs(v[0]), std::abs(v[1])), v[2], v[4] ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, v[3] ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            } else if (k == 'Z') { if (open) { sink->EndFigure(D2D1_FIGURE_END_CLOSED); open = false; at = first; } cmd = 0; }
            else break;
            last = k;
        }
        if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
        return SUCCEEDED(sink->Close()) ? g : nullptr;
    }
};
constexpr float Canvas::kSigma[4];

struct IconArt { const char* name; const char* d; };   // 24 x 24, drawn as lines
const IconArt kIcons[] = {
    {"park", "M12 4a8 8 0 1 0 .01 0M10 16V8h2.6a2.4 2.4 0 0 1 0 4.8H10"}, {"beam", "M10 6c4 0 5 3 5 6s-1 6-5 6zM3 7h4M3 10.3h4M3 13.7h4M3 17h4"}, {"hazard", "M12 4 21 19H3zM12 9.5 16.4 17H7.6z"},
    {"engine", "M4 10v7M4 13.5h3M7 10h3V8h5v2h2l2 2.5h1.5V17H17l-1.5 1.8H9L7 16.5zM10 5.5h5M12.5 5.5V8"}, {"lock", "M6.5 11h11v8h-11zM9 11V8a3 3 0 0 1 6 0v3"},
    {"skid", "M7 11l1.4-4h7.2L17 11v3H7zM8 17c2 1-1 2 1 4M15 17c2 1-1 2 1 4"}, {"trunk", "M3 15h18v-3l-5-1-2-4H8M3 15v-4l5-4M5 18h2M17 18h2"},
    {"hood", "M3 17h18v-3.5l-4-2.2M3 17v-4l5-1.8h4M12.5 11.2 20 4.5M6 19h2M16 19h2"}, {"fuel", "M6 20V5h7v15M4.5 20h10M8 8h3M13 10h2.2l1.3 1.4V17a1.6 1.6 0 0 0 3.2 0V9l-2.7-2.8"},
    {"nos", "M9 8.5h6v11.5H9zM10.5 8.5V6h3v2.5M10 4.5h4M9 12h6M9 16h6"}, {"bolt", "M13 3 6 13.5h5L10 21l8-11h-5.4z"}, {"abs", "M12 5a7 7 0 1 0 .01 0M4 6.5a10 10 0 0 0 0 11M20 6.5a10 10 0 0 1 0 11M12 9v4M12 15.4v.2"},
    {"offroad", "M3 17l5-9 4 6 3-4 6 7zM5 20h14"},
};
const char* const kBlade = "M-7 -13C-13 -23 -29 -33 -31 -51C-32 -66 -19 -77 -3 -77C15 -76 25 -64 24 -49C23 -35 11 -27 8 -13Z";
const char* const kFold = "M-7 -13C-13 -23 -29 -33 -31 -51C-32 -66 -19 -77 -3 -77C-13 -70 -20 -60 -18 -48C-15 -34 -4 -25 -1 -13Z";
const char* const kRidge = "M1 -14C-4 -27 -9 -40 -5 -56C-3 -64 1 -70 5 -73";

}  // namespace

float textWidth(const std::string& font, const std::string& text, float size, float track) {
    try { return letters().get(font, text, track, 0).width * size / 70; } catch (const std::exception&) { return size * float(text.size()) * .8f; }
}

void closeText() { letters().stop(); }

// ---- the parts -----------------------------------------------------------------------------------------------------------------
struct Painter::Impl {
    using Part = const Json&;
    Canvas c;
    ComPtr<ID2D1Effect> blur;
    ComPtr<ID2D1Bitmap1> body, light;                    // the parts, and their glow before it is blurred
    unsigned sizeW = 0, sizeH = 0;
    World S;
    Palette own{}, pal{};                                // the design's colours, and the ones in use
    bool shadowOn = true;

    // ---- colours
    const Rgb& named(char first) const {
        switch (first) {
            case 'a': return pal.accent; case 'h': return pal.hot; case 'w': return pal.warm; case 'g': return pal.good;
            case 't': return pal.track; case 'p': return pal.panel; default: return pal.ink;
        }
    }
    Rgb rgb(const std::string& s) const {
        if (s.size() > 1 && s[0] == '$') return named(s[1]);
        Rgb v{255, 255, 255};
        hexOf(s, v);
        return v;
    }
    D2D1_COLOR_F shade(Rgb v, float a, bool fixed) const {
        if (S.crash > 0) { v[0] = mix(v[0], 255, S.crash * .85f); v[1] = mix(v[1], 40, S.crash * .85f); v[2] = mix(v[2], 50, S.crash * .85f); }
        return ColorF(v[0] / 255, v[1] / 255, v[2] / 255, unit(a));
    }
    D2D1_COLOR_F col(const std::string& s, float a = 1) const { return shade(rgb(s), a, s.empty() || s[0] != '$'); }
    D2D1_COLOR_F col(const Rgb& v, float a = 1) const { return shade(v, a, true); }
    Rgb blendOf(const std::string& a, const std::string& b, float t) const { return blend(rgb(a), rgb(b), t); }
    static std::string hex(const Rgb& v) { char b[8]; snprintf(b, sizeof b, "#%02x%02x%02x", unsigned(v[0]), unsigned(v[1]), unsigned(v[2])); return b; }
    void glow(const std::string& k, float size, float a = 1) { c.glow(col(k, a), size); }
    void shadow(float a, float size) { c.glow(black(S.day ? a * 1.6f : a), size); }   // stronger against a bright sky

    // ---- values
    float val(const std::string& src) const {
        return unit(src == "speed" ? S.speed / std::max(1.f, S.top) : src == "fuel" ? S.fuel : src == "nos" ? S.nos : src == "throttle" ? S.throttle : src == "brake" ? S.brake : src == "health" ? S.health : src == "one" ? 1.f : S.rpm);
    }
    float redOf(Part e, float fallback) const { const std::string src = e.str("src", "rpm"); return src == "rpm" ? (S.hasRpm ? S.red : 1.01f) : e.num("red", fallback); }
    std::string heat(Part e, float t) const {               // green or plain, then amber, then the hot colour near the limit
        const float red = redOf(e, .86f), warm = red - .16f;
        if (e.on("eco") && t >= .32f && t <= .58f) return "$good";
        if (t >= red) return e.str("hot", "$hot");
        if (t >= warm && e.str("warm") != "none") return e.str("warm", "$warm");
        if (e.has("c0") && t < .45f) return hex(blendOf(e.str("c0"), e.str("color", "$ink"), smooth(t / .45f)));
        return e.str("color", "$ink");
    }
    std::string gearName() const { return S.gear < 0 ? "R" : S.gear == 0 ? "N" : std::to_string(S.gear); }
    static float turn360(float d) { return std::fmod(std::fmod(d, 360.f) + 360.f, 360.f); }
    std::string distance(float m) const {
        char b[24];
        if (S.miles) { const float mi = m / 1609.344f; if (mi >= .2f) snprintf(b, sizeof b, "%.1f mi", mi); else snprintf(b, sizeof b, "%d ft", int(std::lround(m * 3.28084f / 50)) * 50); }
        else if (m >= 1000) snprintf(b, sizeof b, "%.1f km", m / 1000);
        else snprintf(b, sizeof b, "%d m", int(std::lround(m / 10)) * 10);
        return b;
    }
    std::string word(const std::string& k) const {
        static const char* const kCompass[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        char b[48] = "";
        auto put = [&](const char* f, auto v) { snprintf(b, sizeof b, f, v); };
        if (k == "speed") put("%d", int(std::lround(S.speed)));
        else if (k == "unit") return S.unit;
        else if (k == "gear") return gearName();
        else if (k == "max") put("%d", int(std::lround(S.best)));
        else if (k == "rpm") put("%d", int(std::lround(S.rpmNow / 50)) * 50);
        else if (k == "krpm") put("%.1f", S.rpmNow / 1000);
        else if (k == "vehicle") return S.vehicle;
        else if (k == "dist") return S.waypoint ? distance(S.waypointDist) : "";
        else if (k == "launch") put("%.2f", S.launch);
        else if (k == "heading") put("%03d", int(std::lround(turn360(S.heading))) % 360);
        else if (k == "compass") return kCompass[int(std::lround(turn360(S.heading) / 45)) % 8];
        else if (k == "alt") put("%d", int(std::lround(S.alt / (S.feet ? 10 : 1))) * (S.feet ? 10 : 1));
        else if (k == "altunit") return S.feet ? "ft" : "m";
        else if (k == "distunit") return S.miles ? "mi" : "km";
        else if (k == "vs") put("%+d", int(std::lround(S.climb)));
        else if (k == "fuel") put("%d", int(std::lround(S.fuel * 100)));
        else if (k == "nos") put("%d", int(std::lround(S.nos * 100)));
        else if (k == "lean") put("%d", int(std::lround(std::abs(S.roll))));
        else if (k == "g") put("%.1f", std::hypot(S.latG, S.lonG));
        else if (k == "grade") put("%+d", int(std::lround(S.grade)));
        else if (k == "incline") put("%d", int(std::lround(std::abs(S.grade))));
        else if (k == "trip") put("%.1f", S.trip);
        else if (k == "avg") put("%d", int(std::lround(S.average)));
        else if (k == "range") put("%d", int(std::lround(S.range / 10)) * 10);
        return b;
    }
    std::string filled(const std::string& s) const {
        std::string out;
        for (size_t i = 0; i < s.size();) {
            const size_t end = s[i] == '{' ? s.find('}', i) : std::string::npos;
            if (end == std::string::npos) { out += s[i++]; continue; }
            out += word(s.substr(i + 1, end - i - 1));
            i = end + 1;
        }
        return out;
    }

    // ---- small helpers
    // Text on the baseline at the origin; size is the height of a capital. align: -1 left, 0 middle, 1 right.
    float text(const std::string& s, float size, const std::string& font, D2D1_COLOR_F color, int align = 0, float track = 0, int weight = 0) {
        const Text t = letters().get(font, s, track, weight);
        const float w = t.width * size / 70;
        c.fillWith(color);
        c.write(t, align > 0 ? -w : align < 0 ? 0 : -w / 2, size / 70);
        return w;
    }
    float wide(const std::string& s, float size, const std::string& font, float track = 0, int weight = 0) { return letters().get(font, s, track, weight).width * size / 70; }
    void arc(float r, float a, float b) { c.begin(); c.arc(0, 0, r, a, b); }
    void disc(float x, float y, float r) { c.begin(); c.circle(x, y, r); c.fill(); }
    void line(P2 a, P2 b) { c.begin(); c.move(a); c.line(b); c.stroke(); }
    void icon(const std::string& name, float size, D2D1_COLOR_F color, float lw = 1.7f) {
        const char* d = kIcons[0].d;
        for (const auto& i : kIcons) if (name == i.name) d = i.d;
        c.save(); c.scale(size / 24, size / 24); c.translate(-12, -12); c.strokeWith(color); c.width(lw); c.round(true); c.stroke(c.path(d).Get()); c.restore();
    }

    // ---- a shadow, a dark plate or a ring behind any part
    // One gradient from the middle out that levels off to nothing, so there's no edge to see anywhere.
    static Fill fading(float r, Rgb v, float a) {
        Fill f = radial(0, 0, 0, 0, 0, r);
        constexpr int kStops = 24;
        for (int i = 0; i <= kStops; ++i) { const float t = float(i) / kStops, left = 1 - t * t; f.stop(t, ColorF(v[0] / 255.f, v[1] / 255.f, v[2] / 255.f, unit(a) * std::pow(left, 2.4f))); }
        return f;
    }
    void softShadow(float w, float h, float strength) {
        c.save(); c.scale(w / 200, h / 200); c.fillWith(fading(100, {0, 0, 0}, std::min(.86f, strength * (S.day ? 1.15f : 1)))); disc(0, 0, 100); c.restore();
    }
    void backing(Part e, const std::string& back) {
        const float ew = e.num("w"), eh = e.num("h"), p = e.num("pad", .3f) * std::min(ew, eh);
        const bool square = ew / eh < 1.35f && eh / ew < 1.35f;
        const float w = square ? std::max(ew, eh) + p * 2 : ew + p * 2, h = square ? w : eh + p * 2, round = e.num("corners", square ? .5f : .32f);
        if (back == "ring") {
            c.begin(); c.roundRect(-w / 2, -h / 2, w, h, round * std::min(w, h));
            const std::string k = e.str("accent", "$accent");
            c.strokeWith(col(k, .9f)); c.width(std::max(1.4f, std::min(w, h) * .03f)); glow(k, 8, .6f); c.stroke(); c.noGlow();
        } else if (back == "dark") {
            c.begin(); c.roundRect(-w / 2, -h / 2, w, h, round * std::min(w, h));
            c.fillWith(col("#07090d", .72f)); c.fill();
        } else softShadow(w * 1.5f + p * 3, h * 1.7f + p * 3, e.num("backTint", .66f));
    }

    // ---- gauges
    void dial(Part e) {
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200);
        const std::string src = e.str("src", "rpm"), st = e.str("style", "fine"), font = e.str("font", "Barlow");
        const float a0 = e.num("from", -130), a1 = e.num("to", 130), v = val(src), red = redOf(e, .86f), B = e.num("band", 9), R = 98;
        auto at = [&](float f) { return mix(a0, a1, f); };
        const bool revs = src == "rpm";
        const float top = revs ? S.dialMax : S.top, step = revs ? S.dialMax / std::max(1, S.dialNumbers) : S.top > 260 ? 40.f : 20.f;
        const int n = std::clamp(int(std::lround(top / step)), 1, 24);
        if (const float f = e.num("face")) {
            const std::string k = e.str("faceColor", "$panel");
            c.fillWith(radial(0, -20, 10, 0, 0, R + 4).stop(0, col(k, .55f * f)).stop(.8f, col("#05070a", .8f * f)).stop(1, col("#05070a", .55f * f)));
            disc(0, 0, R + 3);
        }
        if (st == "blocks" || st == "dots") {
            const int N = std::clamp(int(e.num("n", 44)), 3, 160);
            for (int i = 0; i < N; ++i) {
                const float t = (i + .5f) / N;
                const bool on = t <= v;
                const std::string k = on ? heat(e, t) : t >= red ? "$hot" : "$track";
                if (on && i > v * N - 5) glow(k, 7, .9f); else c.noGlow();
                const float grow = e.on("grow") ? mix(.35f, 1, t) : 1;
                const auto color = col(k, on ? 1 : t >= red ? .3f : .55f);
                if (st == "dots") { const P2 p = polar(R - B / 2, at(t)); c.fillWith(color); disc(p.x, p.y, B * .3f * grow); }
                else { c.strokeWith(color); c.width(B * grow); arc(R - B * grow / 2, at((i + .19f) / N), at((i + .81f) / N)); c.stroke(); }
            }
            c.noGlow();
        } else if (st == "solid") {
            c.width(B); c.round(e.str("cap") == "round"); c.strokeWith(col("$track", .55f)); arc(R - B / 2, a0, a1); c.stroke();
            if (red < 1) { c.strokeWith(col("$hot", .45f)); arc(R - B / 2, at(red), a1); c.stroke(); }
            c.round(false);
            if (v > .004f) {
                constexpr int N = 48;
                for (int i = 0; i < N; ++i) { const float f = v * (i + .5f) / N; c.strokeWith(col(heat(e, f), mix(e.num("fade", .25f), 1, std::pow((i + .5f) / N, 1.4f)))); arc(R - B / 2, at(v * i / N), at(v * (i + 1.04f) / N)); c.stroke(); }
                glow(heat(e, v), 12); c.strokeWith(white(1)); c.width(B + 2); arc(R - B / 2, at(v) - 1.3f, at(v)); c.stroke(); c.noGlow();
            }
        } else {
            c.width(1.1f); c.strokeWith(col("$ink", .35f)); arc(R, a0, a1); c.stroke();
            if (v > .002f) { c.strokeWith(col("$ink", .13f)); c.width(B); arc(R - B / 2, a0, at(v)); c.stroke(); c.strokeWith(col("$ink", .95f)); c.width(1.5f); arc(R, a0, at(v)); c.stroke(); }
            if (red < 1) { c.strokeWith(col("$hot", v >= red ? 1 : .7f)); if (v >= red) glow("$hot", 12); c.width(3); arc(R, at(red), a1); c.stroke(); c.noGlow(); }
            for (int i = 0; i <= n * 5; ++i) {
                const float f = float(i) / (n * 5);
                const bool M = i % 5 == 0;
                c.strokeWith(col(f >= red - .001f ? "$hot" : "$ink", M ? .95f : f <= v ? .7f : .32f)); c.width(M ? 1.9f : .9f);
                line(polar(R - 1.5f, at(f)), polar(R - 1.5f - (M ? B : B * .45f), at(f)));
            }
        }
        if (e.on("nums", true)) for (int i = 0; i <= n; ++i) {
            const float f = float(i) / n, near1 = 1 - unit(std::abs(f - v) * n / 1.2f);
            const P2 p = polar(R - B - e.num("numOff", 10), at(f));
            c.save(); c.translate(p.x, p.y + 3.2f);
            text(std::to_string(int(std::lround(i * step))), mix(6.6f, 8.2f, near1) * e.num("numSize", 1), font, col(f >= red - .001f ? "$hot" : "$ink", mix(.62f, 1, near1))); c.restore();
        }
        const std::string ne = e.str("needle", "none");
        if (ne != "none") {
            const float a = at(v), i0 = e.num("hub", 26), o = R - 3;
            const std::string k = v >= red ? "$hot" : e.str("needleColor", "$ink");
            c.save(); c.rotate(a); glow(k, 9, .9f); c.fillWith(col(k)); c.begin();
            if (ne == "blade") { c.move(-3.2f, -i0); c.line(-.7f, -o); c.line(.7f, -o); c.line(3.2f, -i0); c.close(); }
            else if (ne == "tip") { c.move(-5, -R - 6); c.line(5, -R - 6); c.line(0, -R + B + 4); c.close(); }
            else c.rect(-.9f, -o, 1.8f, o - i0);
            c.fill(); c.noGlow(); c.restore();
            if (ne != "tip" && e.num("trail", 1) != 0) {
                const float span = std::min(34.f, std::abs(a - a0));
                for (int i = 0; i < 12; ++i) { c.strokeWith(col(k, .2f * (i + .5f) / 12)); c.width(R - 2 - i0); arc((R - 2 + i0) / 2, a - span * (12 - i) / 12, a - span * (11 - i) / 12); c.stroke(); }
            }
        }
        c.restore();
    }
    static P2 curve(const std::string& k, float t) {        // centre lines for ribbons, in a 0..1 box
        if (k == "wave") return {t, .84f - .68f * smooth((t - .3f) / .62f) - .05f * std::sin(t * 5)};
        if (k == "rise") return {t, .9f - .8f * std::pow(t, 2.2f)};
        if (k == "arch") return {t, .92f - .84f * std::sin(kPi * t)};
        if (k == "dip") return {t, .1f + .8f * std::sin(kPi * t)};
        if (k == "step") return {t, t < .28f ? .9f - .1f * t : .87f - .77f * smooth((t - .28f) / .5f)};
        if (k == "hook") { if (t < .72f) return {t / .72f * .86f, .88f - .1f * t}; const float q = (t - .72f) / .28f * kPi / 2; return {.86f + .12f * std::sin(q), .808f - .72f * (1 - std::cos(q))}; }
        return {t, .5f};
    }
    void ribbon(Part e) {
        const std::string shape = e.str("curve", "line");
        const float v = val(e.str("src", "rpm")), w = e.num("w"), h = e.num("h"), t0 = e.num("t0", .12f) * h, t1 = e.num("t1", .5f) * h, sl = std::tan(e.num("cut", 18) * kRad), pw = e.num("pow", 1.3f), red = redOf(e, .86f);
        const int n = std::clamp(int(e.num("n", 46)), 0, 200);
        auto P = [&](float t) { const P2 q = curve(shape, t); return P2{(q.x - .5f) * w, (q.y - .5f) * h}; };
        auto H = [&](float t) { return mix(t0, t1, std::pow(std::max(0.f, t), pw)) / 2; };
        auto quad = [&](float a, float b) { const P2 A = P(a), Q = P(b); const float ha = H(a), hb = H(b); c.begin(); c.move(A.x + sl * ha, A.y - ha); c.line(Q.x + sl * hb, Q.y - hb); c.line(Q.x - sl * hb, Q.y + hb); c.line(A.x - sl * ha, A.y + ha); c.close(); c.fill(); };
        auto edge = [&](float a, float b, float up) { c.begin(); for (int i = 0; i <= 60; ++i) { const float t = mix(a, b, i / 60.f), q = H(t) + up; const P2 p = P(t); c.line(p.x + sl * q, p.y - q); } };
        auto run = [&](float a, float b, Fill f) {
            if (b <= a) return;
            c.begin();
            for (int i = 0; i <= 60; ++i) { const float t = mix(a, b, i / 60.f), q = H(t); const P2 p = P(t); c.line(p.x + sl * q, p.y - q); }
            for (int i = 60; i >= 0; --i) { const float t = mix(a, b, i / 60.f), q = H(t); const P2 p = P(t); c.line(p.x - sl * q, p.y + q); }
            c.close(); c.fillWith(std::move(f)); c.fill();
        };
        auto side = [&] {
            if (const float aura = e.num("aura"); aura && v > .02f) {
                const std::string k = e.str("c0", "$accent");
                c.fillWith(linear(-w / 2, 0, -w / 2 + w * v, 0).stop(0, col(k, 0)).stop(.35f, col(k, .02f)).stop(.8f, col(k, .026f)).stop(1, col(k, 0)));
                for (int b = 1; b <= 8; ++b) { c.begin(); for (int i = 0; i <= 50; ++i) c.line(P(v * i / 50)); for (int i = 50; i >= 0; --i) { const P2 p = P(v * i / 50); c.line(p.x, p.y + aura * b / 8); } c.close(); c.fill(); }
            }
            if (const float hair = e.num("hair")) {
                edge(0, 1, hair); c.strokeWith(col("$ink", .2f)); c.width(1); c.stroke();
                if (v > .01f) { edge(0, v, hair); c.strokeWith(linear(-w / 2, 0, -w / 2 + w * v, 0).stop(0, col(heat(e, .02f), .1f)).stop(1, col(heat(e, v)))); c.width(1.8f); glow(heat(e, v), 8, .7f); c.stroke(); c.noGlow(); }
            }
            if (n > 0) for (int i = 0; i < n; ++i) {
                const float a = float(i) / n, t = float(i + 1) / n;
                const bool on = t <= v + .5f / n;
                const std::string k = on ? heat(e, t) : t >= red ? "$hot" : "$track";
                if (on && t > v - 3.2f / n) glow(k, 12, .95f); else c.noGlow();
                c.fillWith(col(k, on ? mix(.72f, 1, t) : t >= red ? .28f : .5f)); quad(a, a + e.num("fillr", .66f) / n);
            } else {
                const float r = std::min(red, 1.f);
                run(std::min(v, r), r, col("$track", .42f)); run(std::max(v, r), 1, col("$hot", .3f));
                if (v > .01f) { Fill f = linear(-w / 2, 0, -w / 2 + w * v, 0); for (int i = 0; i <= 30; ++i) f.stop(i / 30.f, col(heat(e, v * i / 30), mix(.35f, 1, (i / 30.f) * (i / 30.f)))); run(0, v, f); }
                if (e.on("bevel")) {
                    run(0, 1, linear(0, -h * .5f, 0, h * .5f).stop(0, white(.34f)).stop(.49f, white(.04f)).stop(.51f, black(.3f)).stop(1, black(.02f)));
                    edge(0, 1, 0); c.strokeWith(white(.5f)); c.width(1); c.stroke();
                }
                if (v > .01f) { glow(heat(e, v), 18); c.fillWith(white(1)); quad(std::max(0.f, v - .006f), v); }
            }
            c.noGlow();
        };
        if (!e.on("mirror")) { side(); return; }
        c.save(); c.scale(.5f, 1); c.translate(-w / 2, 0); side(); c.restore();
        c.save(); c.scale(-.5f, 1); c.translate(-w / 2, 0); side(); c.restore();
    }
    void rail(Part e) {                                     // a long light: length w, thickness h
        const std::string sh = e.str("shape", "taper"), src = e.str("src", "fuel");
        const bool boxy = sh == "rect", pill = sh == "round", isNos = src == "nos", isFuel = src == "fuel", live = isNos && S.nosOn;
        const float v = val(src), w = e.num("w"), h = e.num("h"), tp = boxy || pill ? 1 : e.num("taper", .3f), f = e.on("flip") ? -1.f : 1.f;
        const std::string k = isFuel && S.fuel < .18f ? "$hot" : e.str("color", "$ink");
        const float cut = boxy || pill ? 0 : e.num("cut", .5f) * h, ha = h * tp / 2, hb = h / 2;
        auto X = [&](float t) { return -w / 2 + w * t; };
        auto Y = [&](float t) { return mix(ha, hb, t); };
        auto shape = [&](float a, float b) {
            c.begin();
            if (pill) { c.roundRect(X(a), -h / 2, std::max(h, X(b) - X(a)), h, h / 2); return; }
            c.move(X(a) + (a ? cut * tp : 0), -Y(a)); c.line(X(b) + cut * .5f, -Y(b)); c.line(X(b) - cut * .5f, Y(b)); c.line(X(a) - (a ? cut * tp : 0), Y(a)); c.close();
        };
        c.save(); c.scale(f, 1);
        c.fillWith(col("$track", .5f)); shape(0, 1); c.fill(); c.strokeWith(col("$ink", .22f)); c.width(1); c.stroke();
        if (v > .005f) {
            const float m = e.num("fade", .16f);
            c.fillWith(linear(X(0), 0, X(v), 0).stop(0, col(k, m)).stop(.55f, col(k, mix(m, 1, .5f))).stop(1, col(blend(rgb(k), {255, 255, 255}, .25f))));
            glow(k, live ? 22.f : 10.f, live ? 1 : .6f);
            shape(0, v); c.fill(); if (live) c.fill(); c.noGlow();
            const int n = std::min(60, int(e.num("n")));
            if (n > 1) { c.strokeWith(black(.7f)); c.width(std::max(1.2f, h * .14f)); for (int i = 1; i < n; ++i) { const float t = float(i) / n; line({X(t) + cut * .5f, -Y(t)}, {X(t) - cut * .5f, Y(t)}); } }
            if (!pill) { c.glow(white(1), 8); c.strokeWith(white(1)); c.width(2.4f); c.round(true); line({X(v) + cut * .5f, -Y(v)}, {X(v) - cut * .5f, Y(v)}); c.round(false); c.noGlow(); }
        }
        c.restore();
        const float ls = e.num("labelSize", 11);
        const std::string label = e.has("label") ? e.str("label") : isNos ? (S.kers ? "KERS" : "N\xE2\x82\x82O") : isFuel ? (S.ev ? "BATTERY" : "FUEL") : "";
        c.save(); shadow(.7f, 4);
        if (ls > 0 && e.on("icon", true) && (isNos || isFuel)) { c.save(); c.translate(-w / 2 - ls * 1.5f, 0); icon(isNos ? (S.kers ? "bolt" : "nos") : S.ev ? "bolt" : "fuel", ls * 2, col(k, .95f)); c.restore(); }
        if (!label.empty() && ls > 0) { c.translate(e.on("flip") ? w / 2 : -w / 2, -h / 2 - ls * .75f); text(label, ls, e.str("font", "Barlow"), col("$ink", .8f), e.on("flip") ? 1 : -1, .06f); }
        c.restore();
        if (e.on("pct")) { const float q = std::max(ls, 7.f); c.save(); c.translate(w / 2 + q * .9f, q * .55f); shadow(.7f, 4); text(std::to_string(int(std::lround(v * 100))), q * 1.15f, e.str("font", "Barlow"), col("$ink", .95f), -1); c.restore(); }
    }

    // ---- text
    void words(Part e) {
        const std::string tpl = e.str("text", "{speed}"), font = e.str("font", "Saira"), s = filled(tpl), al = e.str("align", "center");
        const float w = e.num("w"), h = e.num("h"), track = e.num("track");
        const int weight = int(e.num("weight")), side = al == "right" ? 1 : al == "left" ? -1 : 0;
        const bool top = S.atTop && tpl.find("{speed}") != std::string::npos;
        const float flick = top ? .5f + .5f * float(std::sin(S.t * 41) * std::sin(S.t * 27)) : 0;
        if (top) c.fade(1 - .3f * flick);
        std::string k = e.str("color", "$ink");
        if (e.on("heat") && S.hasRpm && S.rpm >= S.red) k = "$hot";
        const D2D1_COLOR_F color = top ? col(blend(rgb(k), pal.hot, .25f + .75f * flick)) : col(k);
        if (const int n = std::clamp(int(e.num("cells")), 0, 8)) {           // fixed cells, like 1.0.1: leading zeros dimmed or left out
            std::string d;
            for (const char q : s) if (q >= '0' && q <= '9') d += q;
            if (int(d.size()) > n) d = d.substr(d.size() - n);
            const int len = int(d.size());
            const float st = e.num("step", font.compare(0, 5, "Geist") ? 1 : .9f) * wide("0", h, font, 0, weight);
            c.save(); c.translate(w / 2, h / 2); c.scale(w / (n * st), 1);
            auto put = [&](float dx, float dy, D2D1_COLOR_F q) { for (int i = 0; i < len; ++i) { c.save(); c.translate(dx - (i + .5f) * st, dy); text(std::string(1, d[len - 1 - i]), h, font, q, 0, 0, weight); c.restore(); } };
            if (e.on("middle")) c.translate((len - n) * st / 2, 0);
            if (const float z = e.num("zeros")) for (int i = len; i < n; ++i) { c.save(); c.translate(-(i + .5f) * st, 0); text("0", h, font, col("#8a8b92", z), 0, 0, weight); c.restore(); }
            if (e.has("echo")) put(2.2f, .6f, col(e.str("echo"), .3f));
            if (const float g = e.num("glow")) glow(e.str("glowColor", "$accent"), 9 * g, .75f); else shadow(.5f, 5);
            put(0, 0, color); c.noGlow(); c.restore();
            return;
        }
        const float natural = e.num("nat") > 0 ? e.num("nat") * h : wide(e.str("ref", s.c_str()), h, font, track, weight);
        c.save(); c.translate(side > 0 ? w / 2 : side < 0 ? -w / 2 : 0, h / 2); c.scale(w / std::max(1.f, natural), 1);
        if (const float g = e.num("ghost")) text(e.str("ref", s.c_str()), h, font, col("$ink", g), side, track, weight);
        if (const float g = e.num("glow")) glow(k, 14 * g, .9f); else shadow(.6f, 7);
        text(s, h, font, color, side, track, weight); c.noGlow(); c.restore();
    }

    // ---- the gear
    void cracks(float r) {                                   // broken glass, worse with more damage
        const float a = unit(S.damage);
        if (a <= .05f) return;
        const float limit = r * .95f;
        auto in = [&](P2 p) { const float d = std::hypot(p.x, p.y); return d > limit && d > .001f ? P2{p.x / d * limit, p.y / d * limit} : p; };
        auto crack = [&](P2 p, P2 q, float w, float bright) { c.strokeWith(col("#06080c", .68f * bright)); c.width(w * 1.45f); line(p, q); c.strokeWith(ColorF(0xF0F8FF, .92f * bright)); c.width(w); line({p.x + .55f, p.y - .45f}, {q.x + .55f, q.y - .45f}); };
        const float angles[] = {138, 178, 218, 96, 48, 268, 322, 158, 118};
        const int order[] = {0, 7, 1, 2, 5, 6, 4, 3, 8}, rays = a < .35f ? 4 : a < .68f ? 7 : 9;
        const P2 hit{r * .34f, r * .30f};
        auto away = [&](P2 from, float deg, float len) { return in({from.x + std::cos(deg * kRad) * len, from.y - std::sin(deg * kRad) * len}); };
        P2 inner[9]{}, outer[9]{};
        for (int i = 0; i < rays; ++i) {
            const float len = r * (i % 2 ? 1.18f : 1.55f) * mix(.62f, 1.15f, a), kink = i % 2 ? -6.3f : 7.4f, vis = mix(.55f, 1, a);
            inner[i] = away(hit, angles[i] + kink, len * .34f); outer[i] = away(hit, angles[i] - kink * .6f, len * .68f);
            crack(hit, inner[i], 1.05f, vis); crack(inner[i], outer[i], .88f, vis * .92f); crack(outer[i], away(hit, angles[i], len), .7f, vis * .8f);
            if (a > .38f && i < 6) crack(inner[i], away(inner[i], angles[i] + (i % 2 ? -19.5f : 20.6f), r * .52f), .62f, vis * .75f);
        }
        if (a > .36f) for (int i = 1; i < rays; ++i) if (order[i - 1] < rays && order[i] < rays) crack(inner[order[i - 1]], inner[order[i]], .68f, unit((a - .36f) / .35f) * .78f);
        if (a > .68f) for (int i = 1; i < rays; ++i) crack(outer[i - 1], outer[i], .58f, unit((a - .68f) / .32f) * .68f);
        c.fillWith(white(.92f * a)); disc(hit.x, hit.y, 1.8f);
    }
    struct Plate { const char* name; bool hex, halo, inner, back; const char* fill; float fillA, gloss; const char* line; float lineA, width; };
    void plate(const Plate& o, float s, const std::string& font, bool hot, float f) {   // 1.0.1's gear badges: 60 units for a radius of 25
        c.scale(s / 60, s / 60);
        constexpr float r = 25;
        const std::string k = S.perfect > 0 ? "#2ee88a" : S.shiftDir < 0 && !hot ? "#a06bff" : "$hot", rim = hot ? "$hot" : o.line;
        auto shape = [&](float q) { c.begin(); if (!o.hex) { c.circle(0, 0, q); return; } for (int i = 0; i < 6; ++i) c.line(polar(q * 1.12f, i * 60.f)); c.close(); };
        const float flash = S.shiftFlash ? unit(1 - S.shiftAge / .6f) : 0;
        if (o.halo) { shape(r + 2.5f); c.fillWith(col("#08090c", .68f)); c.fill(); }
        shape(r); c.fillWith(col(hot ? "#3d1b2b" : o.fill, o.fillA)); c.fill();
        if (o.gloss > 0) { c.fillWith(radial(-r * .3f, -r * .45f, 1, 0, 0, r).stop(0, white(o.gloss)).stop(1, white(0))); disc(0, 0, r); }
        if (hot || flash > 0) { shape(r); glow(k, 14 * std::max(flash, .3f)); c.strokeWith(col(k, hot ? .3f : .55f * flash)); c.width(6); c.stroke(); c.noGlow(); }
        if (o.back) { c.begin(); c.circle(0, 0, r + 1.5f); c.strokeWith(col(rim, .24f)); c.width(5); c.stroke(); }
        if (o.inner) { c.begin(); c.circle(0, 0, r - 3.2f); c.strokeWith(col("#ffffff", .22f)); c.width(.95f); c.stroke(); }
        shape(r); c.strokeWith(hot ? col(k, o.lineA) : flash > 0 ? col(blend(rgb(o.line), rgb(k), flash), o.lineA) : col(o.line, o.lineA)); c.width(o.width + (1 - f) * .9f); c.stroke();
        cracks(r);
        if (S.shiftFlash && S.shiftAge < .8f) {
            const float q = 1 - std::pow(1 - unit(S.shiftAge / .45f), 3.f), a = -360 * q, len = mix(300, 24, q), d = S.shiftDir < 0 ? -1.f : 1.f;
            c.strokeWith(col(k, (1 - S.shiftAge / .8f) * .95f)); c.width(1.8f); arc(r + 7, d * a, d * (a + len)); c.stroke();
        }
        const float pop = 1 + .38f * std::exp(-7.5f * S.shiftAge) * std::cos(13 * S.shiftAge);
        c.scale(pop, pop); c.translate(0, 9.3f); text(gearName(), 18.6f, font, ColorF(0xF5F6F8));
    }
    void gear(Part e) {
        static const Plate kPlates[] = {
            {"gt", false, false, true, false, "#1d2b33", .96f, .3f, "$hot", .9f, 1.35f}, {"cyber", true, false, false, false, "#101c24", .94f, 0, "$accent", .88f, 1.6f}, {"street", false, true, false, false, "#1d2b33", .96f, .3f, "$hot", .9f, 2.2f},
            {"hollow", false, false, false, false, "#0b0c10", .56f, .18f, "#ffffff", .7f, 1.1f}, {"midnight", false, false, false, true, "#06101c", .78f, .22f, "$accent", .94f, 1.6f}};
        const float w = e.num("w"), h = e.num("h"), s = std::min(w, h), f = std::min(1.f, S.shiftAge / .22f);
        const std::string st = e.str("style", "plain"), font = e.str("font", "Saira"), rim = e.str("accent", "$accent");
        const bool hot = S.hasRpm && S.rpm >= S.red;
        const float flash = S.shiftFlash ? unit(1 - S.shiftAge / .6f) : 0;
        const std::string plain = hot ? "$hot" : e.str("color", "$ink");
        const Rgb flashTo = S.perfect > .3f ? pal.good : S.shiftDir < 0 ? rgbOf(0xA06BFF) : pal.hot;
        const std::string k = flash > 0 ? hex(blend(rgb(plain), flashTo, flash)) : plain;
        c.save(); c.scale(w / s, h / s);
        for (const auto& o : kPlates) if (st == o.name) { plate(o, s, font, hot, f); c.restore(); return; }
        if (st == "ring" || st == "hex" || st == "slab") {
            const float R = s / 2 - 2;
            const std::string face = hot ? "$hot" : "$panel";
            c.begin();
            if (st == "ring") c.circle(0, 0, R); else if (st == "hex") { for (int i = 0; i < 6; ++i) c.line(polar(R, i * 60.f + 30)); c.close(); } else c.box(-R, -R, R * 2, R * 2, s * .14f, s * .07f);
            c.fillWith(radial(0, -R * .5f, 2, 0, 0, R * 1.2f).stop(0, col(face, .95f)).stop(1, col(blend(rgb(face), {0, 0, 0}, .45f), .92f))); c.fill();
            if (f < 1) glow(rim, 24 * (1 - f)); c.strokeWith(col(rim)); c.width(s * .035f); c.stroke(); c.noGlow();
            if (S.perfect > 0) { c.save(); c.fade(S.perfect); glow("#3dff9a", 20); c.strokeWith(col("#3dff9a")); c.stroke(); c.restore(); }
            cracks(R);
            c.translate(0, s * .225f - (1 - smooth(f)) * s * .1f); text(gearName(), s * .45f, font, col("#ffffff"));
        } else if (st == "strip") {
            static const char* const all[] = {"R", "N", "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12"};
            for (int d = -2; d <= 2; ++d) {
                const int i = S.gear + 1 + d;
                if (i < 0 || i > 13) continue;
                c.save(); c.translate((d + (1 - smooth(f)) * .6f) * s * .5f, s * (d ? .13f : .25f)); if (!d) glow(k, 12, .6f); else c.noGlow();
                text(all[i], s * (d ? .26f : .5f), font, d ? col("$ink", .5f - std::abs(d) * .14f) : col(k)); c.restore();
            }
        } else if (st == "gate") {
            const float u = s * .3f;
            c.strokeWith(col("$ink", .4f)); c.width(s * .035f); c.round(true); c.begin(); c.move(-u, 0); c.line(u, 0); for (const float x : {-u, 0.f, u}) { c.move(x, -u); c.line(x, u); } c.stroke();
            if (S.gear > 0) { const int g = std::min(6, S.gear) - 1; glow(k, 14); c.fillWith(col(k)); disc((g / 2 - 1) * u, g % 2 ? u : -u, s * .085f); c.noGlow(); }
        } else {
            if (S.damage > .05f && e.str("back", "none") != "none") cracks(s * .62f);
            c.translate(0, s * .5f - (1 - smooth(f)) * s * .12f);
            const float g = std::max(e.num("glow"), flash * 1.6f);
            if (e.num("glow") > 0 || flash > .05f) glow(k, 14 * g); else shadow(.6f, 7);
            text(gearName(), s, font, col(k)); c.noGlow();
        }
        c.restore();
    }

    // ---- lamps and lights
    void lights(Part e) {
        const int n = std::clamp(int(e.num("n", 7)), 1, 40);
        const float w = e.num("w"), h = e.num("h"), q = S.rpm / std::max(.1f, S.limit), p = unit((q - .62f) / .33f);
        const std::string st = e.str("style", "dot");
        const bool full = q > .965f, off = q > .84f && std::fmod(S.blinkPhase, 1.f) > .55f, mirror = e.on("mirror");   // blinks, faster towards the shift point
        for (int i = 0; i < n; ++i) {
            const float t = (i + .5f) / n, tt = mirror ? 1 - std::abs(t - .5f) * 2 : t, x = (t - .5f) * w;
            const bool on = (full || (p > tt - .5f / n && p > .01f)) && !off;
            const std::string k = full ? "$hot" : tt < .4f ? "$good" : tt < .75f ? "$warm" : "$hot";
            if (on) glow(k, 13); else c.noGlow();
            c.fillWith(on ? col(blend(rgb(k), {255, 255, 255}, .25f)) : col("$track", .6f)); c.begin();
            if (st == "dot") c.circle(x, 0, std::min(h, w / n) * (on ? .4f : .32f));
            else { const float bw = w / n * .78f, up = e.on("arch") ? (t - .5f) * (t - .5f) * 4 * h * .8f : 0; c.box(x - bw / 2, -h / 2 + up, bw, h, std::min(3.f, h * .3f), st == "slash" ? h * .22f : 0); }
            c.fill();
        }
        c.noGlow();
    }
    bool lampOf(const std::string& n, std::string& k) const {
        k = "$warm";
        if (n == "beam") { k = "#58a6ff"; return S.beam; }
        if (n == "park") { k = "$hot"; return S.park; }
        if (n == "hazard") { k = "$hot"; return S.hazard && (S.left || S.right); }
        if (n == "lock") { k = "$ink"; return S.lock; }
        if (n == "trunk") { k = "$ink"; return S.trunk; }
        if (n == "hood") return S.hood;
        if (n == "engine") return S.engine;
        if (n == "skid") return S.skid;
        if (n == "abs") return S.abs;
        if (n == "offroad") return S.offroad;
        if (n == "fuel") return S.hasFuel && S.fuel < .18f;
        return false;
    }
    void lamps(Part e) {
        std::vector<std::string> set;
        if (const Json* list = e.get("set")) for (const Json& j : list->items) if (set.size() < 16) set.push_back(j.text);
        if (set.empty()) set = {"park", "beam", "skid", "engine"};
        const int n = int(set.size());
        const float w = e.num("w"), h = e.num("h");
        const bool v = e.on("vertical"), ringed = e.on("ring");
        const float step = (v ? h : w) / n, s = std::min(v ? w : h, step);
        for (int i = 0; i < n; ++i) {
            std::string k;
            const bool lit = lampOf(set[i], k);
            if (!lit && e.on("hide")) continue;
            const float d = (i + .5f) * step - (v ? h : w) / 2;
            c.save(); c.translate(v ? 0 : d, v ? d : 0);
            if (ringed) { c.begin(); c.circle(0, 0, s * .44f); c.fillWith(lit ? col(k, .22f) : black(.3f)); c.fill(); c.strokeWith(col(lit ? k : "$ink", lit ? .9f : .2f)); c.width(1.2f); c.stroke(); }
            if (lit) glow(k, 10); icon(set[i], s * (ringed ? .56f : .8f), col(lit ? k : "$ink", lit ? 1 : .32f)); c.restore();
        }
    }
    void signals(Part e) {
        const float w = e.num("w"), h = e.num("h");
        for (const float d : {-1.f, 1.f}) {
            const bool on = d < 0 ? S.left : S.right;
            if (!on && e.on("hide")) continue;
            c.save(); c.translate(d * (w / 2 - h * .5f), 0); c.scale(d * h / 24, h / 24); if (on) glow("$good", 14); c.fillWith(col(on ? "$good" : "$ink", on ? 1 : .16f));
            c.begin(); c.move(12, 0); c.line(1, -10); c.line(1, -4.5f); c.line(-11, -4.5f); c.line(-11, 4.5f); c.line(1, 4.5f); c.line(1, 10); c.close(); c.fill(); c.restore();
        }
    }
    void waypoint(Part e) {                                 // an arrow that points at the waypoint, and how far it is
        const float w = e.num("w"), h = e.num("h");
        const std::string k = e.str("color", "$accent"), font = e.str("font", "Barlow");
        c.save(); c.translate(-w / 2 + h * .45f, 0); c.scale(h / 40, h / 40); c.strokeWith(col(k, .3f)); c.width(1.6f); c.begin(); c.circle(0, 0, 18); c.stroke();
        c.rotate(S.waypointTurn); glow(k, 9, .7f); c.fillWith(col(k)); c.begin(); c.move(0, -14); c.line(9.5f, 10); c.line(0, 4.5f); c.line(-9.5f, 10); c.close(); c.fill(); c.restore();
        c.save(); c.translate(-w / 2 + h * 1.1f, h * .02f); shadow(.6f, 6); text(distance(S.waypointDist), h * .36f, font, col("$ink"), -1); c.translate(0, h * .34f); text("to waypoint", h * .19f, font, col("$ink", .72f), -1, 0, 500); c.restore();
    }
    void gforce(Part e) {
        c.save(); c.scale(e.num("w") / 100, e.num("h") / 100); c.strokeWith(col("$ink", .28f)); c.width(1.2f);
        for (const float r : {24.f, 46.f}) { c.begin(); c.circle(0, 0, r); c.stroke(); }
        line({-46, 0}, {46, 0}); line({0, -46}, {0, 46});
        const float x = std::clamp(S.latG / 1.4f, -1.f, 1.f) * 44, y = std::clamp(S.lonG / 1.4f, -1.f, 1.f) * 44;
        const std::string k = e.str("color", "$accent");
        glow(k, 12); c.strokeWith(col(k, .5f)); c.width(3); line({0, 0}, {x, y}); c.fillWith(col(k)); disc(x, y, 6.5f); c.restore();
    }

    // ---- bike, truck and bicycle
    void lean(Part e) {                                     // the rider from behind, tilting inside a lean scale
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200);
        constexpr float R = 92;
        const float roll = std::clamp(S.roll, -70.f, 70.f);
        const std::string k = std::abs(roll) > 45 ? "$hot" : e.str("color", "$accent");
        c.round(true); c.width(2.4f); c.strokeWith(col("$ink", .2f)); arc(R, -60, 60); c.stroke();
        if (std::abs(roll) > .1f) { glow(k, 10); c.width(3.4f); c.strokeWith(col(k)); arc(R, 0, roll); c.stroke(); c.noGlow(); }
        c.round(false);
        for (int a = -60; a <= 60; a += 10) { c.strokeWith(col("$ink", a % 30 ? .35f : .85f)); c.width(a % 30 ? 1 : 1.7f); line(polar(R - 7, float(a)), polar(R - (a % 30 ? 11 : 15), float(a))); }
        for (const float q : {S.leanLeft, S.leanRight}) { c.save(); c.rotate(q); c.fillWith(col("$hot")); c.begin(); c.move(0, -R - 4); c.line(3.6f, -R - 11); c.line(-3.6f, -R - 11); c.close(); c.fill(); c.restore(); }
        c.translate(0, 52); c.strokeWith(col("$ink", .22f)); c.width(1); line({-58, 1}, {58, 1}); c.rotate(roll);
        auto part = [&](float t) { return blend(pal.ink, pal.panel, t); };
        auto down = [&](Rgb a, Rgb b, float y0, float y1) { return linear(0, y0, 0, y1).stop(0, col(a)).stop(1, col(b)); };
        const Rgb light1 = pal.ink, dim = part(.62f), mid = part(.3f);
        const auto seam = black(.45f);
        auto limb = [&](float w, D2D1_COLOR_F q, std::initializer_list<P2> pts) { c.strokeWith(q); c.width(w); c.round(true); for (const float d : {-1.f, 1.f}) { c.begin(); for (const P2& p : pts) c.line(d * p.x, p.y); c.stroke(); } c.round(false); };
        c.fillWith(down(dim, part(.82f), -30, 0)); c.begin(); c.roundRect(-7, -36, 14, 37, 7); c.fill(); c.strokeWith(col(mid, .6f)); c.width(.8f);
        for (int i = 0; i < 4; ++i) { c.begin(); c.move(-5.5f, -5 - i * 6.f); c.line(0, -8 - i * 6.f); c.line(5.5f, -5 - i * 6.f); c.stroke(); }
        limb(2.2f, col(dim), {{10, -66}, {30, -70}}); limb(1.6f, col(dim), {{24, -69}, {29, -79}}); c.fillWith(col(mid));
        for (const float d : {-1.f, 1.f}) { c.save(); c.translate(d * 30, -81); c.rotate(d * 14.3f); c.begin(); c.ellipse(0, 0, 5, 3); c.fill(); c.restore(); }
        limb(10.6f, seam, {{8, -47}, {20, -43}, {13, -25}}); limb(8.6f, col(part(.42f)), {{8, -47}, {20, -43}, {13, -25}});
        c.fillWith(down(mid, dim, -48, -30)); c.begin(); c.move(-9, -49); c.line(9, -49); c.line(6.5f, -33); c.quad(0, -30, -6.5f, -33); c.close(); c.fill(); c.strokeWith(seam); c.width(1); c.stroke();
        glow("$hot", S.brake > .1f ? 16.f : 9.f); c.fillWith(col("$hot")); c.begin(); c.roundRect(-5.5f, -40, 11, 3, 1.5f); c.fill(); c.noGlow();
        limb(9.6f, seam, {{15, -77}, {26, -64}, {22, -58}}); limb(7.6f, col(part(.24f)), {{15, -77}, {26, -64}, {22, -58}});
        c.fillWith(down(light1, mid, -86, -46)); c.begin(); c.move(-10, -47); c.line(-12, -60); c.quad(-21, -72, -18, -79); c.quad(-14, -86, 0, -86); c.quad(14, -86, 18, -79); c.quad(21, -72, 12, -60); c.line(10, -47); c.quad(0, -44, -10, -47); c.close(); c.fill();
        c.strokeWith(seam); c.width(1); c.stroke(); c.fillWith(col(part(.5f))); c.begin(); c.roundRect(-4.5f, -80, 9, 19, 4.5f); c.fill();
        c.fillWith(down(light1, dim, -106, -82)); c.begin(); c.ellipse(0, -93, 9.6f, 11); c.fill(); c.strokeWith(seam); c.width(1); c.stroke(); c.fillWith(col(k)); c.begin(); c.roundRect(-1.6f, -103, 3.2f, 14, 1.6f); c.fill(); c.restore();
    }
    void slope(Part e) {                                    // how steep the road is; a bicycle can ride on it
        c.save(); c.scale(e.num("w") / 120, e.num("h") / 60); c.translate(0, 14);
        const float a = std::clamp(S.grade * 1.7f, -24.f, 24.f);
        const std::string k = std::abs(S.grade) > 6 ? "$warm" : e.str("color", "$accent");
        c.strokeWith(col("$ink", .22f)); c.width(1.2f); c.dash({3, 3}); line({-56, 0}, {56, 0}); c.dash({});
        if (e.str("icon") != "cycle") {                     // the hill itself, up or down
            const float ux = 56 * std::cos(a * kRad), uy = -56 * std::sin(a * kRad);
            c.fillWith(linear(-56, 0, 56, 0).stop(0, col(k, .06f)).stop(1, col(k, .34f)));
            for (const float x : {-1.f, 1.f}) { c.begin(); c.move(0, 0); c.line(56 * x, 0); c.line(ux * x, uy * x); c.close(); c.fill(); }
        }
        c.rotate(-a);
        c.strokeWith(linear(-56, 0, 56, 0).stop(0, col(k, .15f)).stop(1, col(k))); c.width(2.6f); c.round(true); line({-56, 0}, {56, 0}); c.fillWith(col("$ink", .95f)); c.strokeWith(col("$ink", .95f));
        if (e.str("icon") == "cycle") {
            c.width(1.7f); for (const float x : {-13.f, 13.f}) { c.begin(); c.circle(x, -9.5f, 8); c.stroke(); }
            c.begin(); c.move(-13, -9.5f); c.line(-6, -22); c.line(8, -22); c.line(-1, -9.5f); c.close(); c.move(-6, -22); c.line(-1, -9.5f); c.move(13, -9.5f); c.line(7, -26); c.line(12, -27); c.move(-10, -25); c.line(-4, -25); c.stroke();
        }
        c.restore();
    }
    void wheel(Part e) {                                    // a spoked wheel that rolls with the bicycle; the rim fills with speed
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200);
        constexpr float R = 88;
        const float v = val("speed"), a = S.wheelTurn, F = std::clamp(1.25f - v * 1.1f, .28f, 1.f);
        const std::string k = e.str("color", "$accent");
        c.width(6); c.strokeWith(col("$ink", .14f)); c.begin(); c.circle(0, 0, R); c.stroke(); c.width(1.2f); c.strokeWith(col("$ink", .5f)); c.begin(); c.circle(0, 0, R - 6); c.stroke();
        c.strokeWith(col("$ink", .5f * F)); c.width(.9f); c.begin(); for (int i = 0; i < 24; ++i) { const float q = a + i * 15; c.move(polar(9, q + (i % 2 ? 74 : -74))); c.line(polar(R - 6, q)); } c.stroke();
        c.fillWith(col("$ink")); disc(0, 0, 9); c.fillWith(col("$panel")); disc(0, 0, 4); const P2 p = polar(R - 13, a); c.fillWith(col("$warm")); disc(p.x, p.y, 3.2f);
        c.round(true); c.width(6); glow(k, 11); c.strokeWith(col(k)); arc(R, 0, std::max(.5f, 359.9f * v)); c.stroke(); c.restore();
    }

    // ---- aircraft, boats
    void horizon(Part e) {
        if (e.on("soft")) return vision(e);
        const float w = e.num("w"), h = e.num("h"), u = h / 60, a = e.num("solid", .75f), R = w + h;
        const std::string sky = e.str("sky", "#0b3f86"), ground = e.str("ground", "#5a3a22"), mark = e.str("color", "$warm");
        auto frame = [&] { c.begin(); if (e.on("round")) c.ellipse(0, 0, w / 2, h / 2); else c.roundRect(-w / 2, -h / 2, w, h, e.num("radius", 16)); };
        c.save(); c.save(); frame(); c.clip(); c.rotate(-S.roll); c.translate(0, S.pitch * u);
        c.fillWith(linear(0, -h, 0, 0).stop(0, col(sky, a)).stop(1, col(blendOf(sky, "#8fd0ff", .5f), a))); c.begin(); c.rect(-R, -R * 2, R * 2, R * 2); c.fill();
        c.fillWith(linear(0, 0, 0, h).stop(0, col(blendOf(ground, "#ffffff", .12f), a)).stop(1, col(blendOf(ground, "#000000", .5f), a))); c.begin(); c.rect(-R, 0, R * 2, R * 2); c.fill();
        c.strokeWith(white(1)); c.width(2.2f); line({-R, 0}, {R, 0});
        if (e.on("ladder", true)) for (int p = -80; p <= 80; p += 5) {
            if (!p || std::abs(p - S.pitch) > 24) continue;
            const float L = p % 10 ? w * .07f : w * .15f, y = -p * u;
            c.width(1.6f); c.strokeWith(white(.85f)); line({-L, y}, {L, y});
            if (p % 10 == 0) for (const float d : {-1.f, 1.f}) { c.save(); c.translate(d * (L + h * .055f), y + h * .017f); text(std::to_string(std::abs(p)), h * .034f, "Barlow", white(.85f)); c.restore(); }
        }
        c.restore();
        const float q = std::min(w, h) * .13f;
        c.strokeWith(col(mark)); c.fillWith(col(mark)); c.glow(black(1), 5); c.width(std::max(3.f, h * .014f)); c.begin(); c.move(-q * 2.3f, 0); c.line(-q * .8f, 0); c.line(-q * .5f, q * .34f); c.move(q * 2.3f, 0); c.line(q * .8f, 0); c.line(q * .5f, q * .34f); c.stroke(); disc(0, 0, 3.4f); c.noGlow();
        if (e.on("bank", true)) {
            const float B = h * .43f;
            c.width(2); c.strokeWith(white(.9f)); for (const int t : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60}) line(polar(B, float(t)), polar(B - (t % 30 ? 6 : 11), float(t)));
            c.save(); c.rotate(-S.roll); c.fillWith(col(mark)); c.begin(); c.move(0, -B + 12); c.line(7, -B + 24); c.line(-7, -B + 24); c.close(); c.fill(); c.restore();
        }
        c.strokeWith(white(.28f)); c.width(1.3f); frame(); c.stroke(); c.restore();
    }
    void vision(Part e) {                                   // attitude with no box: the picture fades out at its edges
        const float w = e.num("w"), h = e.num("h"), u = h / 52, R = w + h;
        const std::string sky = e.str("sky", "#0a2a55"), ground = e.str("ground", "#0c1118");
        c.save(); c.fadeOut(w, h); c.rotate(-S.roll); c.translate(0, S.pitch * u);
        const Rgb s = rgb(sky);
        c.fillWith(linear(0, -h * .75f, 0, 0).stop(0, col(s, .5f)).stop(.7f, col(blend(s, pal.accent, .35f), .62f)).stop(1, col(blend(s, pal.accent, .8f), .8f))); c.begin(); c.rect(-R, -R * 2, R * 2, R * 2); c.fill();
        c.fillWith(linear(0, 0, 0, h * .8f).stop(0, col(blendOf(ground, "#ffffff", .1f), .8f)).stop(1, col(ground, .62f))); c.begin(); c.rect(-R, 0, R * 2, R * 2); c.fill();
        c.strokeWith(col("$accent", .2f)); c.width(1); c.begin();
        for (int i = -14; i <= 14; ++i) { c.move(i * w * .035f, 0); c.line(i * w * .3f, h * 1.1f); }
        const float mv = float(std::fmod(S.t * .35 * unit(S.speed / 60), 1.));
        for (int i = 0; i < 9; ++i) { const float y = std::pow((i + mv) / 9, 2.4f) * h * 1.1f; c.move(-R, y); c.line(R, y); }
        c.stroke();
        c.strokeWith(col("$accent", .14f)); c.width(15); line({-R, 0}, {R, 0}); c.strokeWith(col("$accent", .22f)); c.width(8); line({-R, 0}, {R, 0}); c.strokeWith(white(1)); c.width(1.6f); line({-R, 0}, {R, 0});
        for (int p = -80; p <= 80; p += 5) {
            if (!p || std::abs(p - S.pitch) > 17) continue;
            const float l = p % 10 ? w * .035f : w * .085f, y = -p * u, gap = w * .045f;
            c.strokeWith(white(p % 10 ? .5f : .85f)); c.width(1.3f); if (p < 0) c.dash({5, 4});
            line({-gap - l, y}, {-gap, y}); line({gap, y}, {gap + l, y}); c.dash({});
            if (p % 10 == 0) { c.save(); c.translate(gap + l + 14, y + 4); text(std::to_string(std::abs(p)), 8, "GeistMid", white(.8f)); c.restore(); }
        }
        c.restore();
        const float B = h * .44f, m = w * .11f;
        if (e.on("bank", true)) {
            c.strokeWith(white(.32f)); c.width(1.2f); arc(B, -60, 60); c.stroke(); c.strokeWith(white(.9f));
            for (const int t : {-60, -45, -30, -20, -10, 10, 20, 30, 45, 60}) { c.width(t % 30 ? 1.1f : 2); line(polar(B, float(t)), polar(B + (t % 30 ? 5 : 9), float(t))); }
            c.save(); c.rotate(-S.roll); glow("$accent", 8); c.fillWith(white(1)); c.begin(); c.move(0, -B + 3); c.line(6, -B + 13); c.line(-6, -B + 13); c.close(); c.fill(); c.restore();
        }
        c.save(); c.strokeWith(col(e.str("color", "$warm"))); c.width(3); c.round(true); c.glow(black(.6f), 5); c.begin(); c.move(-m * 1.5f, 0); c.line(-m * .62f, 0); c.line(-m * .3f, m * .14f); c.line(0, 0); c.line(m * .3f, m * .14f); c.line(m * .62f, 0); c.line(m * 1.5f, 0); c.stroke(); c.restore();
    }
    void tape(Part e) {                                     // speed or height on a moving scale
        const bool alt = e.str("src") == "alt", left = e.str("side") != "right", open = e.on("open");
        const float w = e.num("w"), h = e.num("h"), v = alt ? S.alt : S.speed, major = alt ? 100.f : 20.f;
        const int parts1 = open ? 4 : 5;
        const float minor = major / parts1, px = h / (major * (open ? 4.6f : 5)), d = left ? -1.f : 1.f, E = -d * w / 2;
        const std::string now = std::to_string(alt && S.feet ? int(std::lround(v / 10)) * 10 : int(std::lround(v)));
        c.save();
        if (open) { c.strokeWith(linear(0, -h / 2, 0, h / 2).stop(0, col("$ink", 0)).stop(.5f, col("$ink", .5f)).stop(1, col("$ink", 0))); c.width(1.2f); line({E, -h / 2}, {E, h / 2}); }
        else { c.begin(); c.roundRect(-w / 2, -h / 2, w, h, 10); c.fillWith(col("$panel", .5f)); c.fill(); }
        for (int k = int(std::floor((v - major * 3) / minor)); k * minor < v + major * 3; ++k) {
            const float q = k * minor, y = (v - q) * px, f = open ? 1 - std::pow(std::abs(y) / (h / 2), 2.f) : 1;
            if (q < 0 || f <= 0 || std::abs(y) > h / 2) continue;
            const bool M = k % parts1 == 0;
            c.strokeWith(col("$ink", open ? (M ? .9f : .45f) * f : .75f)); c.width(open ? 1.3f : M ? 2 : 1.1f); line({E, y}, {E + d * (open ? (M ? 12 : 6) : (M ? 14 : 8)), y});
            if (M && std::abs(y) > h * (open ? .1f : .07f) && std::abs(y) < h / 2 - 5) { c.save(); c.translate(E + d * 19, y + (open ? 4.6f : w * .075f)); text(std::to_string(int(std::lround(q))), open ? 9.2f : w * .16f, open ? "GeistMid" : "Barlow", col("$ink", open ? .75f * f : .85f), left ? 1 : -1); c.restore(); }
        }
        if (open) {
            c.save(); c.translate(E + d * 21, 9.5f); c.glow(black(.6f), 8); text(now, 21, "Geist", white(1), left ? 1 : -1); c.restore();
            glow("$accent", 9); c.strokeWith(col("$accent")); c.width(3); line({E, -13}, {E, 13});
        } else {
            const float bh = w * .42f;
            const std::string k = e.str("color", "$accent");
            c.begin(); c.move(E + d * 3, 0); c.line(E + d * 14, -bh / 2); c.line(-E + d * 6, -bh / 2); c.line(-E + d * 6, bh / 2); c.line(E + d * 14, bh / 2); c.close(); c.fillWith(col("#05080c", .94f)); c.fill();
            c.strokeWith(col(k)); c.width(1.8f); glow(k, 8, .7f); c.stroke(); c.noGlow(); c.translate(E + d * 17, w * .12f); text(now, w * .25f, "Barlow", white(1), left ? 1 : -1);
        }
        c.restore();
    }
    void compass(Part e) {
        static const char* const kNames[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        const float w = e.num("w"), h = e.num("h"), span = std::max(20.f, e.num("span", 100)), px = w / span, H = S.heading;
        const std::string k = e.str("color", "$accent");
        c.save(); if (e.on("box", true)) { c.begin(); c.roundRect(-w / 2, -h / 2, w, h, h * .22f); c.fillWith(col("$panel", .45f)); c.fill(); }
        for (int q = int(std::floor((H - span / 2) / 5)) * 5; q < H + span / 2 + 5; q += 5) {
            const float x = (q - H) * px, f = 1 - std::pow(std::abs(x) / (w / 2), 3.f);
            const int n = (q % 360 + 360) % 360;
            if (f <= 0) continue;
            const bool M = q % 15 == 0, card = n % 45 == 0;
            c.strokeWith(col("$ink", .7f * f)); c.width(M ? 2 : 1.1f); line({x, h / 2}, {x, h / 2 - h * (M ? .26f : .15f)});
            if (M) { c.save(); c.translate(x, h * .1f); text(card ? kNames[n / 45] : std::to_string(n), h * (card ? .34f : .22f), "Barlow", col(card && !n ? "$hot" : "$ink", (card ? 1 : .65f) * f)); c.restore(); }
        }
        c.fillWith(col(k)); glow(k, 8); c.begin(); c.move(0, -h / 2 + h * .2f); c.line(h * .13f, -h / 2 - 2); c.line(-h * .13f, -h / 2 - 2); c.close(); c.fill(); c.restore();
    }
    void sea(Part e) {                                      // a porthole: water that tilts with the boat, a turning compass around it
        constexpr float R = 74;
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200); c.save(); c.begin(); c.circle(0, 0, R); c.clip();
        auto part = [&](float t) { return blend(pal.panel, pal.accent, t); };
        c.fillWith(linear(0, -R, 0, R * .3f).stop(0, col(part(.12f), .9f)).stop(1, col(part(.5f), .9f))); c.begin(); c.rect(-R, -R, R * 2, R * 2); c.fill();
        c.rotate(-S.roll);
        for (int i = 0; i < 4; ++i) {
            const float y0 = S.pitch * 1.6f + i * 15 - 2, sp = float(std::fmod(S.t * (1.1 + i * .35), 1000 * kTau)) * (i % 2 ? 1 : -1), am = 4.5f + i * 1.6f;
            auto wave = [&](float x) { return y0 + std::sin(x * .045f + sp + i) * am + std::sin(x * .021f - sp * .6f) * am * .6f; };
            c.begin(); c.move(-130, 140); for (int x = -130; x <= 130; x += 5) c.line(float(x), wave(float(x))); c.line(130, 140); c.close(); c.fillWith(col(blend(pal.accent, pal.panel, .3f + i * .17f), i ? .62f : .5f)); c.fill();
            if (!i) { c.strokeWith(col("#ffffff", .85f)); c.width(1.4f); c.begin(); for (int x = -130; x <= 130; x += 5) c.line(float(x), wave(float(x))); c.stroke(); }
        }
        c.restore();
        c.fillWith(radial(-24, -40, 4, 0, 0, R).stop(0, white(.2f)).stop(.6f, white(0)).stop(1, black(.35f))); disc(0, 0, R);
        c.fillWith(white(1)); c.begin(); c.move(-19, 1); c.line(19, 1); c.quad(15, 13, 0, 15); c.quad(-15, 13, -19, 1); c.close(); c.fill(); c.begin(); c.move(-10, -2); c.line(-7, -11); c.line(7, -11); c.line(10, -2); c.close(); c.fill();
        c.width(1); c.strokeWith(white(.35f)); c.begin(); c.circle(0, 0, R); c.stroke();
        for (int a = 0; a < 360; a += 10) {
            const float q = a - S.heading, f = .28f + .72f * std::pow(unit(std::cos(q * kRad) * .5f + .5f), 1.5f);
            if (a % 90) { c.strokeWith(col("$ink", (a % 30 ? .4f : .85f) * f)); c.width(a % 30 ? 1 : 1.6f); line(polar(82, q), polar(a % 30 ? 86.f : 89.f, q)); }
            else { const P2 p = polar(86.5f, q); c.save(); c.translate(p.x, p.y + 4); text(std::string(1, "NESW"[a / 90]), 8.2f, "Geist", col(a ? "$ink" : "$hot", a ? f : 1)); c.restore(); }
        }
        glow("$accent", 8); c.fillWith(col("$accent")); c.begin(); c.move(0, -R - 1); c.line(5, -R + 9); c.line(-5, -R + 9); c.close(); c.fill(); c.restore();
    }
    void rotorBlades(Part e) {                              // a helicopter's main rotor from above: long thin blades on a hub
        constexpr float R = 80;
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200);
        const float v = val(e.str("src", "rpm")), red = redOf(e, .92f), spin = S.spin;
        const int n = std::clamp(int(e.num("n", 4)), 2, 6);
        const std::string k = v >= red ? "$hot" : "$accent";
        const auto blade = c.path("M-2.6 -13L-3.6 -20L-3.6 -72L-1.2 -79.5L2.6 -78L3.2 -72L3.2 -20L2.4 -13Z");
        c.fillWith(fading(R + 26, {6, 10, 15}, .85f)); disc(0, 0, R + 26);
        c.strokeWith(white(.10f)); c.width(1); for (const float r : {40.f, 80.f}) { c.begin(); c.circle(0, 0, r); c.stroke(); }
        const float smear = 14 + 34 * v;                   // the air each blade has just swept, longer with more revs
        for (int i = 0; i < n; ++i) for (int t = 0; t < 10; ++t) { const float a = spin + i * 360.f / n; c.strokeWith(white(.15f * (1 - t / 10.f))); c.width(R - 18); arc((R + 18) / 2, a - smear * (t + 1) / 10, a - smear * t / 10); c.stroke(); }
        for (int i = 0; i < n; ++i) {
            const float a = spin + i * 360.f / n, L = .5f + .5f * std::cos((a + 40) * kRad);
            c.save(); c.rotate(a);
            c.save(); c.translate(1.6f, 1.6f); c.fillWith(black(.4f)); c.fill(blade.Get()); c.restore();
            c.fillWith(linear(-3.6f, 0, 3.2f, 0).stop(0, col(blend(rgbOf(0x9AA5B1), rgbOf(0xFFFFFF), .75f * L))).stop(.35f, col(blend(rgbOf(0x59636F), rgbOf(0xB9C3CD), L))).stop(1, col(blend(rgbOf(0x252B33), rgbOf(0x59636F), L)))); c.fill(blade.Get());
            c.fillWith(col("$accent")); c.begin(); c.move(-3.6f, -66); c.line(3.2f, -66); c.line(3.2f, -70.5f); c.line(-3.6f, -70.5f); c.close(); c.fill();       // painted tip
            c.fillWith(col("#8a95a1")); c.begin(); c.roundRect(-3.4f, -19, 6.8f, 11, 2); c.fill(); c.strokeWith(black(.5f)); c.width(.8f); c.stroke();         // the grip
            c.restore();
        }
        c.fillWith(radial(-3, -4, 1, 0, 0, 11).stop(0, col("#e8eef4")).stop(.5f, col("#8b96a2")).stop(1, col("#2c333c"))); c.begin(); c.circle(0, 0, 10); c.fill(); c.strokeWith(black(.55f)); c.width(1); c.stroke();
        c.fillWith(col("#1b2027")); disc(0, 0, 3.6f); c.fillWith(col("#aab4be")); disc(0, 0, 1.6f);
        constexpr float G = R + 11;
        c.round(true); c.width(3); c.strokeWith(col("$ink", .16f)); arc(G, -140, 140); c.stroke();
        if (red < 1) { c.strokeWith(col("$hot", .55f)); arc(G, mix(-140, 140, red), 140); c.stroke(); }
        if (v > .003f) { glow(k, 9); c.strokeWith(col(k)); arc(G, -140, mix(-140, 140, v)); c.stroke(); }
        c.restore();
    }
    void rotor(Part e) {                                    // a cast ship propeller seen from behind, bronze in a fixed light
        if (e.str("look") == "blades") return rotorBlades(e);
        constexpr float R = 80;
        c.save(); c.scale(e.num("w") / 200, e.num("h") / 200);
        const float v = val(e.str("src", "rpm")), red = redOf(e, .92f), spin = S.spin;
        const int n = std::clamp(int(e.num("n", 4)), 2, 6);
        const std::string k = v >= red ? "$hot" : "$accent";
        const Rgb base = rgb(e.str("metal", "#c98a3c"));
        auto metal = [&](float t) { return t > 0 ? blend(base, rgbOf(0xFFF3D2), t) : blend(base, rgbOf(0x1D0F05), -t); };
        const auto blade = c.path(kBlade), fold = c.path(kFold), ridge = c.path(kRidge);
        c.fillWith(fading(R + 26, {6, 10, 15}, .85f)); disc(0, 0, R + 26);
        const float smear = 3 + 13 * v;                    // a short smear behind each blade, longer with more revs
        for (int i = 0; i < n; ++i) for (int t = 5; t > 0; --t) { c.save(); c.rotate(spin + i * 360.f / n - smear * t / 2.4f); c.fade(.1f * (1 - t / 7.f)); c.fillWith(col(metal(.1f))); c.fill(blade.Get()); c.restore(); }
        for (int i = 0; i < n; ++i) {
            const float a = spin + i * 360.f / n, L = std::cos((a + 40) * kRad);   // the light comes from the upper left, whatever way the blade points
            c.save(); c.rotate(a);
            c.save(); c.translate(1.5f, 1.5f); c.fillWith(black(.35f)); c.fill(blade.Get()); c.restore();
            c.fillWith(linear(-30, -40, 25, -56).stop(0, col(metal(-.35f + L * .2f))).stop(.42f, col(metal(.12f + L * .42f))).stop(.62f, col(metal(.02f + L * .3f))).stop(1, col(metal(-.55f + L * .15f)))); c.fill(blade.Get());
            c.fillWith(linear(-32, -52, -4, -46).stop(0, col(metal(.5f + L * .35f), .85f)).stop(1, col(metal(L * .3f), 0))); c.fill(fold.Get());
            c.fillWith(linear(0, -78, 0, -12).stop(0, white(.14f)).stop(.5f, black(0)).stop(1, black(.55f))); c.fill(blade.Get());
            c.strokeWith(col("#fff3d2", .16f + .3f * std::max(0.f, L))); c.width(2.2f); c.round(true); c.stroke(ridge.Get()); c.round(false); c.strokeWith(col(metal(.45f + L * .4f), .75f)); c.width(.9f); c.stroke(blade.Get()); c.restore();
        }
        c.fillWith(radial(-5, -6, 1, 0, 0, 17).stop(0, col(metal(.75f))).stop(.45f, col(metal(.12f))).stop(1, col(metal(-.62f)))); c.begin(); c.circle(0, 0, 16.5f); c.fill(); c.strokeWith(black(.55f)); c.width(1); c.stroke();
        for (int i = 0; i < 6; ++i) { const P2 p = polar(11.6f, spin + i * 60); c.fillWith(col(metal(-.72f))); disc(p.x, p.y, 1.5f); c.fillWith(col(metal(.4f))); disc(p.x - .4f, p.y - .4f, .6f); }
        c.fillWith(radial(-2.6f, -3, .5f, 0, 0, 7.5f).stop(0, ColorF(0xFFF6DF)).stop(.4f, col(metal(.3f))).stop(1, col(metal(-.5f)))); disc(0, 0, 7.2f);
        constexpr float G = R + 11;
        c.round(true); c.width(3); c.strokeWith(col("$ink", .16f)); arc(G, -140, 140); c.stroke();
        if (red < 1) { c.strokeWith(col("$hot", .55f)); arc(G, mix(-140, 140, red), 140); c.stroke(); }
        if (v > .003f) { glow(k, 9); c.strokeWith(col(k)); arc(G, -140, mix(-140, 140, v)); c.stroke(); }
        c.restore();
    }
    void art(Part e) {                                      // free drawing: SVG paths in a box of their own, tied to the vehicle's data
        const Json* size = e.get("vb");
        const Json* shapes = e.get("shapes");
        const float vw = std::max(1.f, size ? size->at(0, 100) : 100), vh = std::max(1.f, size ? size->at(1, 100) : 100);
        if (!shapes) return;
        c.save(); c.scale(e.num("w") / vw, e.num("h") / vh); c.translate(-vw / 2, -vh / 2);
        for (const Json& s : shapes->items) {
            if (const Json* w = s.get("when")) { const float q = val(w->str("src", "rpm")); if (q < w->num("min", 0) || q > w->num("max", 1)) continue; }
            const auto g = c.path(s.str("d"));
            if (!g) continue;
            c.save(); c.fade(s.num("a", 1));
            if (const Json* t = s.get("turn")) { c.translate(t->num("cx"), t->num("cy")); c.rotate(mix(t->num("from"), t->num("to"), val(t->str("src", "rpm")))); c.translate(-t->num("cx"), -t->num("cy")); }
            if (const Json* t = s.get("slide")) { const float q = val(t->str("src", "rpm")); c.translate(t->num("dx") * q, t->num("dy") * q); }
            const Json* show = s.get("reveal");
            if (show) {
                const std::string dir = show->str("dir", "right");
                const float q = val(show->str("src", "rpm"));
                const Json* b = show->get("box");
                const float x = b ? b->at(0) : 0, y = b ? b->at(1) : 0, w = b ? b->at(2) : vw, h = b ? b->at(3) : vh;
                c.begin(); if (dir == "right") c.rect(x, y, w * q, h); else if (dir == "left") c.rect(x + w * (1 - q), y, w * q, h); else if (dir == "up") c.rect(x, y + h * (1 - q), w, h * q); else c.rect(x, y, w, h * q);
                c.clip();
            }
            const std::string shownBy = show ? show->str("src", "rpm") : "rpm";
            const bool hot = s.has("hotAt") && val(shownBy) >= (shownBy == "rpm" ? (S.hasRpm ? S.red : 1.01f) : s.num("hotAt"));
            const std::string fill = s.str("fill"), stroke = s.str("stroke");
            if (const float q = s.num("glow")) glow(hot ? "$hot" : !fill.empty() ? fill : !stroke.empty() ? stroke : "$ink", q);
            const Json* grad = s.get("grad");
            if (grad || !fill.empty()) {
                Fill f = col(hot ? "$hot" : fill, hot ? 1 : s.num("fillA", 1));
                const Json* at = grad ? grad->get("line") : nullptr;
                const Json* stops = grad ? grad->get("stops") : nullptr;
                if (!hot && at && stops) { f = linear(at->at(0), at->at(1), at->at(2), at->at(3)); for (const Json& q : stops->items) f.stop(q.at(0), col(q.items.size() > 1 ? q.items[1].text : "$ink", q.at(2, 1))); }
                c.fillWith(std::move(f)); c.fill(g.Get());
            }
            if (!stroke.empty()) {
                c.strokeWith(col(hot ? "$hot" : stroke, hot ? 1 : s.num("strokeA", 1))); c.width(s.num("sw", 1)); c.round(s.str("cap") == "round");
                if (const Json* d = s.get("dash")) { std::vector<float> all; for (size_t i = 0; i < d->items.size() && i < 8; ++i) all.push_back(d->at(i)); c.dash(all); }
                bool any = true;
                if (const Json* d = s.get("draw")) { const float len = d->num("len", 100), q = val(d->str("src", "rpm")); any = q > .001f; c.dash({len * q, len * 2}); }
                if (any) c.stroke(g.Get());
            }
            c.restore();
        }
        c.restore();
    }

    // ---- the 1.0.1 dials; the box is 300 units, the dial's radius 134
    struct Look { const char* name; float majorL, majorW, majorA, minorL, minorW, minorA, outer, outerW, outerA, inner, innerW, innerA, redAt, redW; };
    void meter(Part e) {
        static const Look kLooks[] = {{"gt", 13, 2.2f, .95f, 6, 1.1f, .44f, 4, 1.8f, .34f, -20, 1, .16f, 4, 3.2f}, {"cyber", 13, 2.4f, .95f, 5, 1.1f, .4f, 6, 1.8f, .32f, -18, 1, .18f, 6, 2.8f}, {"street", 16, 3.6f, .98f, 7, 1.3f, .42f, 6, 1.4f, .24f, 0, 0, 0, 7, 3.4f},
            {"minimal", 9, 1.6f, .88f, 0, 0, 0, 0, 2, .26f, 0, 0, 0, 0, 2.8f}, {"midnight", 15, 3, .98f, 7, 1.4f, .55f, 0, 0, 0, 0, 0, 0, 0, 0}};
        const std::string th = e.str("look", "gt");
        const Look* found = &kLooks[0];
        for (const auto& q : kLooks) if (th == q.name) found = &q;
        const Look& o = *found;
        const bool night = th == "midnight", cyber = th == "cyber", street = th == "street", minimal = th == "minimal";
        const float R = night ? 132.f : 134.f, v = val("rpm"), red = redOf(e, .875f), r1 = std::min(red, 1.f);
        const bool hot = v >= red;
        const int n = std::clamp(S.dialNumbers, 1, 24);
        const std::string caption = S.hasRpm ? "RPM \xC3\x97" "1000" : S.unit;
        auto at = [](float f) { return mix(-125, 125, f); };
        auto number = [&](int i) { return std::to_string(int(std::lround(S.dialMax * i / n))); };
        auto bar = [&](P2 a, P2 b, float w, const std::string& k, float al, bool rounded = true) { c.strokeWith(col(k, al)); c.width(w); c.round(rounded); line(a, b); c.round(false); };
        auto ring = [&](float r, float a, float b, float w, const std::string& k, float al) { if (b - a < .05f) return; c.strokeWith(col(k, al)); c.width(w); arc(r, a, b); c.stroke(); };
        c.save(); c.scale(e.num("w") / 300, e.num("h") / 300);
        if (const float q = e.num("shade", 1)) { c.fillWith(fading(196, {0, 0, 0}, .66f * q)); disc(0, 0, 196); }
        if (night) {
            for (int i = 0; i <= n * 5; ++i) {
                const float f = float(i) / (n * 5), near1 = unit(1 - std::abs(v - f) * 14);
                const bool M = i % 5 == 0, h = f >= red - .001f;
                const P2 p = polar(R, at(f)), q = polar(R - (M ? o.majorL : o.minorL), at(f));
                const float w = M ? o.majorW : o.minorW;
                bar(p, q, w * 3.4f, h || near1 > .1f ? "$hot" : "$accent", M ? .32f : .16f); bar(p, q, w, h ? "#ff6ea3" : "#eaf7ff", M ? .98f : .74f);
            }
            for (int i = 0; i <= n; ++i) { const float f = float(i) / n; const bool h = f >= red - .001f; const P2 p = polar(R - o.majorL - 17, at(f)); c.save(); c.translate(p.x, p.y + 5); glow(h ? "$hot" : "$accent", 7, .9f); text(number(i), n > 12 || S.dialMax > 99 ? 8.4f : 10.5f, "BahnHeavy", col(h ? "#ff5c97" : "#e2f6ff")); c.restore(); }
            c.save(); c.translate(0, -55); text(caption, 6.2f, "Bahn", col("$accent", .72f), 0, .12f); c.restore();
            const P2 b = polar(-28, at(v)), t = polar(R - 4, at(v));
            bar(b, t, 11, "$hot", .22f); bar(b, t, 5.5f, "$hot", .52f); bar(b, t, 2.2f, "#ffd0e0", .98f);
            c.fillWith(col("#0a0e16", .85f)); disc(0, 0, 10.5f); ring(13, 0, 360, 5.5f, "$hot", .28f); ring(13, 0, 360, 2.4f, "#ff6ea3", .96f); c.restore();
            return;
        }
        if (th == "gt" && v > .005f) { const float w = r1 * .78f; ring(R - 8, at(0), at(std::min(v, w)), 15, "#c9cbd3", .15f); if (v > w) ring(R - 8, at(w), at(std::min(v, r1)), 15, "$warm", .2f); if (hot) ring(R - 8, at(r1), at(v), 16, "$hot", .28f); }
        if (cyber) {
            const float b = R + 16;
            for (const float d : {-1.f, 1.f}) { c.strokeWith(col("$accent", .42f)); c.width(1.4f); c.begin(); c.move(d * b * .82f, -b * .64f); c.line(d * b * .65f, -b * .81f); c.line(d * b * .45f, -b * .81f); c.stroke(); }
            for (int i = 0; i < 24; ++i) { const float f = i / 24.f; const bool h = f >= red, on = v >= f && v > .004f; ring(R + 6, at(f), at(f + .72f / 24), on ? 3.2f : 1.8f, h ? "$hot" : "$accent", on ? (h ? .92f : .72f) : h ? .22f : .14f); }
        } else {
            ring(R + o.outer, at(0), at(r1), o.outerW, "#c9cbd3", o.outerA); ring(R + o.outer, at(0), at(std::min(v, r1)), o.outerW + (minimal ? .8f : .3f), minimal ? "#ffffff" : "#c9cbd3", .9f);
            if (red < 1) { if (hot) { ring(R + o.redAt, at(red), at(1), o.redW * 6, "$hot", .07f); ring(R + o.redAt, at(red), at(1), o.redW * 3, "$hot", .16f); } ring(R + o.redAt, at(red), at(1), o.redW + (hot ? 1.2f : 0), "$hot", hot ? 1 : .56f); }
        }
        if (o.innerW > 0) ring(R + o.inner, at(0), at(1), o.innerW, "#ffffff", o.innerA);
        if (street) { bar({-R - 14, 72}, {-R - 2, 52}, 2.2f, "$hot", hot ? .95f : .6f, false); bar({-R - 20, 68}, {-R - 11, 53}, 1.2f, "#ffffff", .28f, false); }
        for (int i = 0; i <= n * 5; ++i) {
            const float f = float(i) / (n * 5);
            const bool M = i % 5 == 0, h = f >= red - .001f, on = v >= f - .004f;
            if (minimal && !M) continue;
            const float l = (M ? o.majorL : o.minorL) * (street ? .65f + .55f * f : 1), w = (M ? o.majorW : o.minorW) * (street && M ? .75f + .45f * f : 1), a = h ? (M ? .9f : .6f) : (M ? o.majorA : o.minorA) * (on ? 1 : .55f);
            bar(polar(R, at(f)), polar(R - l, at(f)), w, h ? "$hot" : cyber && on ? "$accent" : "$ink", a, false);
        }
        for (int i = 0; i <= n; ++i) {
            const float f = float(i) / n;
            const bool h = f >= red - .001f;
            const P2 p = polar(R - o.majorL - (minimal ? 14 : 15), at(f));
            c.save(); c.translate(p.x, p.y + 4); text(number(i), 8.6f, minimal ? "Light" : "Bahn", col(h ? "$hot" : "$ink", h ? .85f : .6f + .3f * unit(1 - std::abs(v - f) * 8)), 0, 0, 400); c.restore();
        }
        c.save(); c.translate(0, -55); text(caption, 6.2f, "Bahn", col("$ink", .44f), 0, .12f); c.restore();
        if (hot) { const P2 p = polar(R * .62f, at((red + 1) / 2)); c.fillWith(radial(p.x, p.y, 2, p.x, p.y, 72).stop(0, col("$hot", .22f)).stop(1, col("$hot", 0))); disc(p.x, p.y, 72); }
        const float a = at(v);
        const P2 t = polar(R - 4, a);
        if (minimal) bar(polar(R - 26, a), t, 2.5f, "#ffffff", .96f);
        else {
            c.save(); c.rotate(a); c.strokeWith(col(hot ? "$hot" : "#ffffff", .12f)); c.width(8.5f); c.round(true); line({0, -27}, {0, -R + 4}); c.round(false);
            c.fillWith(col("#ffffff", .98f)); c.begin(); c.move(-1.95f, -27); c.line(-.6f, -R + 4); c.line(.6f, -R + 4); c.line(1.95f, -27); c.close(); c.fill(); c.restore();
        }
        c.fillWith(white(1)); if (hot) glow("$hot", 12); disc(t.x, t.y, minimal ? 2.4f : 1.8f); c.restore();
    }
    void revbar(Part e) {                                   // the 1.0.1 digital rev bars, 30 blocks
        const float w = e.num("w"), h = e.num("h"), v = val(e.str("src", "rpm")), red = redOf(e, .875f);
        const std::string st = e.str("look", "gt");
        constexpr int N = 30;
        if (st == "minimal") {
            const float b = h * .42f;
            auto run = [&](float a, float z, const std::string& k, float al) { if (z <= a) return; c.fillWith(col(k, al)); c.begin(); c.roundRect(-w / 2 + w * a, -b / 2, w * (z - a), b, b / 2); c.fill(); };
            run(0, 1, "#ffffff", .16f); run(red, 1, "$hot", .42f);
            if (v > .01f) { run(0, std::min(v, red), "$ink", .94f); run(red, v, "$hot", 1); glow(v >= red ? "$hot" : "$ink", 9); c.fillWith(white(1)); disc(-w / 2 + w * v, 0, b * .62f); c.noGlow(); }
            return;
        }
        const bool cyber = st == "cyber";
        const float G = cyber ? 9.f : 0, gap = 3.2f * w / 402, sw = (w - G * 5 - gap * (N - 1)) / N;
        for (int i = 0; i < N; ++i) {
            const float f = (i + .5f) / N, on = unit(v * N - i), x = -w / 2 + i * (sw + gap) + int(i / 5) * G, H = st == "street" ? h * mix(.65f, 1.55f, i / (N - 1.f)) : h, y = h / 2 - H, q = H * .42f;
            const std::string k = f >= red ? "$hot" : st == "gt" && f >= red * .78f ? "$warm" : cyber || st == "midnight" ? "$accent" : "$ink";
            c.fillWith(col(k, mix(f >= red ? .34f : .2f, .96f, on)));
            if (on > .5f && f >= red) glow(k, 8, .8f); else c.noGlow();
            c.begin();
            if (cyber) { c.move(x, y); c.line(x + sw, y); c.line(x + sw + q, y + H / 2); c.line(x + sw, y + H); c.line(x, y + H); c.line(x + q, y + H / 2); }
            else { c.move(x + q, y); c.line(x + sw + q, y); c.line(x + sw, y + H); c.line(x, y + H); }
            c.close(); c.fill();
        }
        c.noGlow();
    }

    // ---- everything together
    bool shown(Part e) const {
        if (e.on("off")) return false;
        const std::string t = e.str("t"), src = e.str("src");
        if (t == "rail") return src == "nos" ? S.hasNos : src == "throttle" || src == "speed" || S.hasFuel;
        if (t == "gear") return S.hasGear;
        if (t == "text") { if (e.str("name") == "Gear label") return S.hasGear; if (e.str("text").find("{range}") != std::string::npos) return S.hasFuel && S.range > 0; if (e.str("text").find("rpm}") != std::string::npos) return S.hasRpm; }
        if (t == "lights") return S.shiftLights && S.hasRpm;
        if (t == "lamps") return S.carLamps;
        if (t == "turn") return S.waypoint;
        return true;
    }
    void draw(Part e) {
        const std::string t = e.str("t");
        if (t == "text") words(e); else if (t == "rail") rail(e); else if (t == "gear") gear(e); else if (t == "ribbon") ribbon(e); else if (t == "dial") dial(e); else if (t == "meter") meter(e); else if (t == "revbar") revbar(e);
        else if (t == "lights") lights(e); else if (t == "lamps") lamps(e); else if (t == "signals") signals(e); else if (t == "turn") waypoint(e); else if (t == "gforce") gforce(e); else if (t == "lean") lean(e); else if (t == "slope") slope(e);
        else if (t == "wheel") wheel(e); else if (t == "horizon") horizon(e); else if (t == "tape") tape(e); else if (t == "compass") compass(e); else if (t == "sea") sea(e); else if (t == "rotor") rotor(e); else if (t == "art") art(e);
    }
    static D2D1_MATRIX_3X2_F place(Part e) {
        const float k = std::tan(std::clamp(e.num("lean"), -60.f, 60.f) * kRad);
        return Matrix3x2F(1, 0, -k, 1, 0, 0) * Matrix3x2F::Rotation(e.num("r")) * Matrix3x2F::Translation(e.num("x"), e.num("y"));
    }
    void target(unsigned w, unsigned h) {
        if (body && sizeW == w && sizeH == h) return;
        body.Reset(); light.Reset();
        const auto props = BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        must(c.dc->CreateBitmap(SizeU(w, h), nullptr, 0, &props, &body), "Create layer");
        must(c.dc->CreateBitmap(SizeU(w, h), nullptr, 0, &props, &light), "Create glow layer");
        sizeW = w; sizeH = h;
    }
    void paint(const Design& design, const World& world, const D2D1_MATRIX_3X2_F& view, unsigned w, unsigned h, float alpha) {
        S = world;
        auto pick = [&](const char* k, unsigned fallback) { Rgb v = rgbOf(fallback); if (const Json* p = design.data.get("pal")) hexOf(p->str(k), v); return v; };
        own = {pick("ink", 0xF2F2F5), pick("accent", 0xFF2D7A), pick("hot", 0xFF2D7A), pick("warm", 0xFFB830), pick("good", 0x2EE88A), pick("track", 0x5B5E68), pick("panel", 0x1D2B33)};
        if (world.accent) { if (own.accent == own.hot || design.classic) { if (own.accent == own.hot) own.accent = rgbOf(world.accent); own.hot = rgbOf(world.accent); } else own.accent = rgbOf(world.accent); }
        shadowOn = design.data.on("glass", true) && design.data.on("shadow", true);
        const Json* root = design.data.get("root");
        D2D1_MATRIX_3X2_F all = view;
        float zoom = 1;
        if (root) { zoom = std::clamp(root->num("s", 1), .1f, 8.f); const float px = root->num("px"), py = root->num("py"); all = Matrix3x2F::Translation(-px, -py) * Matrix3x2F::Scale(zoom, zoom) * Matrix3x2F::Translation(px + root->num("x"), py + root->num("y")) * view; }
        const float pixels = std::hypot(view._11, view._12) * zoom;
        const auto& parts = design.parts();
        auto ready = [&](Part e) {
            pal = own;
            c.reset(place(e) * all, unit(e.num("a", 1)) * alpha);
        };
        target(w, h);
        ComPtr<ID2D1Image> screen;
        c.dc->GetTarget(&screen);
        c.clearGlow();
        // 1. shadows and what's behind the parts, straight to the screen
        for (Part e : parts) {
            const std::string back = e.str("back", "none");
            const bool panel = isShadow(e);
            if (!shown(e) || (!panel && back == "none") || (panel && !shadowOn)) continue;
            ready(e);
            if (panel) softShadow(e.num("w"), e.num("h"), e.num("tint", .6f)); else backing(e, back);
            c.unwind();
        }
        // 2. the parts, on a layer of their own, noting down what glows
        c.dc->SetTarget(body.Get());
        c.dc->SetTransform(Matrix3x2F::Identity());
        c.dc->Clear(ColorF(0, 0.f));
        for (Part e : parts) {
            if (!shown(e) || isShadow(e)) continue;
            ready(e);
            draw(e);
            c.unwind();
        }
        // 3. the glow, blurred, under the parts
        for (int soft = 0; soft < 4; ++soft) {
            if (!c.hasGlow(soft)) continue;
            c.dc->SetTarget(light.Get());
            c.dc->SetTransform(Matrix3x2F::Identity());
            c.dc->Clear(ColorF(0, 0.f));
            c.drawGlow(soft);
            c.dc->SetTarget(screen.Get());
            c.dc->SetTransform(Matrix3x2F::Identity());
            if (!blur) { if (FAILED(c.dc->CreateEffect(CLSID_D2D1GaussianBlur, &blur))) break; blur->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED); }
            blur->SetInput(0, light.Get());
            blur->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, Canvas::kSigma[soft] * pixels);
            c.dc->DrawImage(blur.Get());
        }
        c.dc->SetTarget(screen.Get());
        c.dc->SetTransform(Matrix3x2F::Identity());
        c.dc->DrawBitmap(body.Get());
        if (blur) blur->SetInput(0, nullptr);
        c.clearGlow();
    }
};

Painter::Painter() : p(std::make_unique<Impl>()) {}
Painter::~Painter() = default;
void Painter::init(ID2D1DeviceContext* dc, ID2D1Factory1* factory) { p->c.init(dc, factory); }
void Painter::release() { p->blur.Reset(); p->body.Reset(); p->light.Reset(); p->sizeW = p->sizeH = 0; p->c.release(); }
void Painter::paint(const Design& design, const World& world, const D2D1_MATRIX_3X2_F& toPixels, unsigned width, unsigned height, float alpha) { p->paint(design, world, toPixels, width, height, alpha); }
// The vehicle's name and the launch time: the old digital speed's slanted figures, bare, with only a soft dark halo.
void Painter::banner(const std::string& text, float x, float y, float room, const D2D1_MATRIX_3X2_F& toPixels, float alpha) {
    if (text.empty() || alpha <= .01f) return;
    auto& c = p->c;
    const char* const font = "BahnHeavy";
    const float size = std::min(25.f, 25 * room / std::max(1.f, p->wide(text, 25, font, .02f)));
    c.reset(Matrix3x2F(1, 0, -std::tan(12 * kRad), 1, x, y) * toPixels, alpha);
    for (const float r : {4.f, 2.8f, 1.5f}) for (int i = 0; i < 12; ++i) {
        const P2 o = polar(r, i * 30.f);
        c.save(); c.translate(o.x, o.y + 1); p->text(text, size, font, black(.045f * alpha * alpha), -1, .02f); c.restore();
    }
    p->text(text, size, font, white(1), -1, .02f);
    c.unwind(); c.clearGlow();
    c.dc->SetTransform(Matrix3x2F::Identity());
}

}  // namespace hud
