#include "hud_design.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "hud_designs.h"

namespace hud {
namespace {

struct Reader {
    const char* p;
    const char* end;
    int depth = 0;
    void space() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p; }
    static void utf8(std::string& s, unsigned c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    bool hex4(unsigned& v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = *p++;
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return false;
            v = v * 16 + unsigned(digit);
        }
        return true;
    }
    bool string(std::string& s) {
        if (p >= end || *p != '"') return false;
        for (++p; p < end && *p != '"';) {
            if (*p != '\\') { s += *p++; continue; }
            if (++p >= end) return false;
            const char c = *p++;
            switch (c) {
                case 'n': s += '\n'; break;
                case 't': s += '\t'; break;
                case 'r': s += '\r'; break;
                case 'b': case 'f': break;
                case 'u': {
                    unsigned v, w;
                    if (!hex4(v)) return false;
                    if (v >= 0xD800 && v < 0xDC00 && end - p > 6 && p[0] == '\\' && p[1] == 'u') { p += 2; if (!hex4(w) || w < 0xDC00 || w > 0xDFFF) return false; v = 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00); }
                    utf8(s, v);
                    break;
                }
                default: s += c;
            }
        }
        return p < end && *p++ == '"';
    }
    bool word(const char* w) { const size_t n = std::strlen(w); if (size_t(end - p) < n || std::strncmp(p, w, n)) return false; p += n; return true; }
    bool value(Json& j) {
        space();
        if (p >= end || depth > 24) return false;
        if (*p == '"') { j.kind = Json::String; return string(j.text); }
        if (*p == '{' || *p == '[') {
            const bool object = *p++ == '{';
            const char close = object ? '}' : ']';
            j.kind = object ? Json::Object : Json::Array;
            ++depth;
            space();
            if (p < end && *p == close) { ++p; --depth; return true; }
            while (p < end) {
                space();
                if (object) {
                    std::string key;
                    if (!string(key)) return false;
                    space();
                    if (p >= end || *p++ != ':') return false;
                    j.fields.emplace_back(std::move(key), Json());
                    if (!value(j.fields.back().second)) return false;
                } else {
                    j.items.emplace_back();
                    if (!value(j.items.back())) return false;
                }
                space();
                if (p >= end) return false;
                if (*p == close) { ++p; --depth; return true; }
                if (*p++ != ',') return false;
            }
            return false;
        }
        if (word("true")) { j = Json::boolean(true); return true; }
        if (word("false")) { j = Json::boolean(false); return true; }
        if (word("null")) return true;
        char buf[40]{};
        size_t n = 0;
        while (p < end && n < sizeof buf - 1 && std::strchr("+-.eE0123456789", *p)) buf[n++] = *p++;
        char* stop = nullptr;
        j.kind = Json::Number;
        j.number = std::strtod(buf, &stop);
        return n && stop == buf + n && std::isfinite(j.number);
    }
};

void quote(std::string& out, const std::string& s) {
    out += '"';
    for (const char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) < 32) out += ' ';
        else out += c;
    }
    out += '"';
}
void write(std::string& out, const Json& j) {
    char buf[40];
    switch (j.kind) {
        case Json::Null: out += "null"; break;
        case Json::Bool: out += j.number ? "true" : "false"; break;
        case Json::Number: snprintf(buf, sizeof buf, "%.7g", j.number); out += buf; break;
        case Json::String: quote(out, j.text); break;
        case Json::Array: out += '['; for (size_t i = 0; i < j.items.size(); ++i) { if (i) out += ','; write(out, j.items[i]); } out += ']'; break;
        case Json::Object: out += '{'; for (size_t i = 0; i < j.fields.size(); ++i) { if (i) out += ','; quote(out, j.fields[i].first); out += ':'; write(out, j.fields[i].second); } out += '}'; break;
    }
}

// What a text shows while its width is measured, the same values Speedo Studio uses.
std::string sample(const std::string& s) {
    static const char* const kWords[][2] = {
        {"{speed}", "148"}, {"{unit}", "km/h"}, {"{gear}", "4"}, {"{max}", "190"}, {"{rpm}", "3200"}, {"{krpm}", "3.2"}, {"{vehicle}", "Corsair GT"},
        {"{street}", "Ocean Drive"}, {"{dist}", "240 m"}, {"{launch}", "3.42"}, {"{heading}", "040"}, {"{compass}", "NE"}, {"{alt}", "1240"}, {"{vs}", "+0"},
        {"{fuel}", "72"}, {"{nos}", "80"}, {"{lean}", "0"}, {"{g}", "0.0"}, {"{grade}", "+2"}, {"{trip}", "4.2"}, {"{avg}", "21"}, {"{range}", "450"}, {"{altunit}", "ft"}, {"{distunit}", "km"}};
    std::string out = s;
    for (const auto& w : kWords) for (size_t at; (at = out.find(w[0])) != std::string::npos;) out.replace(at, std::strlen(w[0]), w[1]);
    return out;
}

}  // namespace

bool parseJson(const std::string& text, Json& out) {
    Reader r{text.data(), text.data() + text.size()};
    if (text.size() >= 3 && !text.compare(0, 3, "\xEF\xBB\xBF")) r.p += 3;
    out = Json();
    if (!r.value(out)) return false;
    r.space();
    return r.p == r.end;
}
std::string writeJson(const Json& j) { std::string s; write(s, j); return s; }

bool isShadow(const Json& part) { const std::string t = part.str("t"); return t == "shadow" || t == "glass"; }

Box bounds(const Design& d, bool shadows) {
    float a = 1e9f, b = 1e9f, x = -1e9f, y = -1e9f;
    constexpr float rad = 3.14159265f / 180;
    for (const Json& e : d.parts()) {
        if (e.on("off") || (!shadows && isShadow(e))) continue;
        const float w = e.num("w", 40) / 2, h = e.num("h", 20) / 2, r = e.num("r") * rad, k = std::tan(std::clamp(e.num("lean"), -60.f, 60.f) * rad);
        for (int i = 0; i < 4; ++i) {
            const float py = i < 2 ? -h : h, px = (i == 1 || i == 2 ? w : -w) - k * py;
            const float qx = e.num("x") + px * std::cos(r) - py * std::sin(r), qy = e.num("y") + px * std::sin(r) + py * std::cos(r);
            a = std::min(a, qx); b = std::min(b, qy); x = std::max(x, qx); y = std::max(y, qy);
        }
    }
    return a > x ? Box{960, 540, 1, 1} : Box{a, b, x - a, y - b};
}

bool prepare(Json data, Design& out) {
    const Json* els = data.get("els");
    if (!els || els->kind != Json::Array || els->items.empty() || els->items.size() > 64) return false;
    Design d;
    d.data = std::move(data);
    const Json* n = d.data.get("n");
    d.id = !n ? "" : n->kind == Json::String ? n->text : writeJson(*n);
    d.name = d.data.str("name", "Speedometer").substr(0, 40);
    d.kind = d.data.str("kind", "car");
    d.classic = d.data.str("by") == "original";
    if (d.id.empty()) d.id = d.name;
    for (Json& e : d.parts()) {
        if (e.kind != Json::Object || !e.has("t")) return false;
        for (const char* k : {"x", "y", "w", "h", "r", "lean"}) if (e.has(k)) e.set(k, Json(std::clamp(double(e.num(k)), -4000., 4000.)));
        if (!e.has("name")) e.set("name", Json(e.str("t")));
        if (e.str("t") == "text") {
            const float h = std::clamp(e.num("h", 20), 2.f, 600.f);
            if (!e.has("nat")) e.set("nat", Json(double(textWidth(e.str("font", "Saira"), sample(e.str("ref", e.str("text", "{speed}").c_str())), 100, e.num("track")) / 100)));
            if (!e.has("w")) {
                const float w = std::ceil(e.num("nat") * h);
                e.set("w", Json(double(w)));
                if (e.str("align") == "left") e.set("x", Json(double(e.num("x") + w / 2)));
            }
        }
        if (e.num("w") <= 0) e.set("w", Json(60.));
        if (e.num("h") <= 0) e.set("h", Json(40.));
    }
    if (!d.data.has("root")) {
        const Box b = bounds(d);
        Json root;
        root.set("x", Json(0.)); root.set("y", Json(0.)); root.set("s", Json(1.));
        root.set("px", Json(double(b.x + b.w / 2))); root.set("py", Json(double(b.y + b.h / 2)));
        d.data.set("root", root);
    }
    out = std::move(d);
    return true;
}

// 1.0 kept a box of 500 x 380 units (digital: 580 x 250), drawn at 72%, at a percentage of the free screen.
void placeLikeBefore(Design& d, float xPercent, float yPercent, float size) {
    const float fx = std::clamp(xPercent, 0.f, 100.f) / 100, fy = std::clamp(yPercent, 0.f, 100.f) / 100, z = .72f * std::clamp(size, 50.f, 200.f) / 100;
    const Json* made = d.data.get("root");
    Json root = made ? *made : Json();
    const float px = root.num("px"), py = root.num("py");
    const float left = (1920 - 500 * z) * fx, top = (1080 - 380 * z) * fy;
    float s = z, x, y;
    if (d.classic) {                                    // the very same place: these designs still have the old box's corner
        const bool digital = !d.id.compare(0, 1, "D");
        const float cornerX = digital ? 1420.f : 1392.f, cornerY = digital ? 828.f : 726.f;
        x = (digital ? (1920 - 580 * z) * fx : left) - (cornerX - px) * s - px;
        y = (digital ? (1080 - 250 * z) * fy : top) - (cornerY - py) * s - py;
    } else {                                            // the new ones end where the old numbers and bars ended
        s = .65f * std::clamp(size, 50.f, 200.f) / 100;
        const Box b = bounds(d, false);                 // its shadow may reach further than the old numbers did
        const float w = b.w * s, h = b.h * s, oldLeft = left + 50 * z, oldRight = left + 481 * z, oldTop = top + 15 * z, oldBottom = top + 300 * z;
        const float atX = fx > .66f ? oldRight - w : fx < .34f ? oldLeft : (oldLeft + oldRight - w) / 2;
        const float atY = fy > .5f ? oldBottom - h : oldTop;
        x = std::clamp(atX, 8.f, std::max(8.f, 1912 - w)) - (b.x - px) * s - px;
        y = std::clamp(atY, 8.f, std::max(8.f, 1072 - h)) - (b.y - py) * s - py;
    }
    root.set("s", Json(double(s)));
    root.set("x", Json(double(std::round(x * 10) / 10)));
    root.set("y", Json(double(std::round(y * 10) / 10)));
    d.data.set("root", root);
}

std::vector<Design> builtIn() {
    std::vector<Design> all;
    for (const char* text : kDesignJson) {
        Json j;
        Design d;
        if (parseJson(text, j) && prepare(std::move(j), d)) {
            placeLikeBefore(d, 97, 95, 100);
            all.push_back(std::move(d));
        }
    }
    return all;
}

}  // namespace hud
