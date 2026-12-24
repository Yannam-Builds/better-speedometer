// A speedometer design: a list of parts in the format Speedo Studio reads and writes ("speedo-pack/1").
#pragma once
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hud {

// Just enough JSON. Objects keep their order, so a saved design reads like the one that was loaded.
struct Json {
    enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
    double number = 0;                                  // Bool: 0 or 1
    std::string text;
    std::vector<Json> items;                            // Array
    std::vector<std::pair<std::string, Json>> fields;   // Object

    Json() = default;
    Json(double v) : kind(Number), number(v) {}
    Json(const char* s) : kind(String), text(s) {}
    Json(const std::string& s) : kind(String), text(s) {}
    static Json boolean(bool b) { Json j; j.kind = Bool; j.number = b; return j; }

    const Json* get(const char* key) const {
        for (const auto& f : fields) if (f.first == key) return &f.second;
        return nullptr;
    }
    bool has(const char* key) const { return get(key) != nullptr; }
    void set(const char* key, Json v) {
        for (auto& f : fields) if (f.first == key) { f.second = std::move(v); return; }
        kind = Object;
        fields.emplace_back(key, std::move(v));
    }
    void remove(const char* key) {
        for (size_t i = 0; i < fields.size(); ++i) if (fields[i].first == key) { fields.erase(fields.begin() + i); return; }
    }
    float num(const char* key, float fallback = 0) const {
        const Json* j = get(key);
        return j && (j->kind == Number || j->kind == Bool) ? float(j->number) : fallback;
    }
    bool on(const char* key, bool fallback = false) const {
        const Json* j = get(key);
        return !j ? fallback : j->kind == String ? !j->text.empty() : j->kind == Null ? false : j->number != 0;
    }
    std::string str(const char* key, const char* fallback = "") const {
        const Json* j = get(key);
        return j && j->kind == String ? j->text : std::string(fallback);
    }
    float at(size_t i, float fallback = 0) const { return i < items.size() && items[i].kind == Number ? float(items[i].number) : fallback; }
};

bool parseJson(const std::string& text, Json& out);
std::string writeJson(const Json& j);

struct Design {
    std::string id, name, kind;   // kind: car, bike, truck, cycle, boat, air, heli
    bool classic = false;         // one of the 1.0.1 looks
    bool own = false;             // from a file of the player's
    Json data;                    // the whole design; parts are in data "els"
    const std::vector<Json>& parts() const { static const std::vector<Json> none; const Json* e = data.get("els"); return e ? e->items : none; }
    std::vector<Json>& parts() { return const_cast<std::vector<Json>&>(static_cast<const Design*>(this)->parts()); }
};

struct Box { float x = 0, y = 0, w = 0, h = 0; };

// Checks a design and fills in what may be left out (text widths, the point it is scaled around). False: not usable.
bool prepare(Json data, Design& out);
bool isShadow(const Json& part);           // a soft dark shadow behind the parts; files from before 1.1 call it glass
Box bounds(const Design& d, bool shadows = true);              // on the 1920 x 1080 screen, before the design's own move and size
void placeLikeBefore(Design& d, float xPercent, float yPercent, float size);   // 1.0's X, Y and Size settings
std::vector<Design> builtIn();            // the 1.0.1 looks first, then the new ones
float textWidth(const std::string& font, const std::string& text, float size, float track);   // hud_draw.cpp

}  // namespace hud
