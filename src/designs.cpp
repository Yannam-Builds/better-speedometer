#define NOMINMAX
#include <windows.h>
#include "designs.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>
#include "hud_design.h"
#include "speedfx.h"

namespace designs {
namespace {

using hud::Design;
using hud::Json;
namespace fs = std::filesystem;

struct Entry { Design now, original; };                    // with the player's changes, and without
std::vector<Entry> g_all;
std::wstring g_folder;
Host g_host{};
const KeroseneApiV1* g_api = nullptr;

const char* const kKindNames[KindCount] = {"Cars", "Motorcycles", "Trucks", "Bicycles", "Boats", "Planes", "Helicopters"};
const char* const kKindDefault[KindCount] = {"1", "8", "22", "23", "9", "10", "20"};
int g_choice[KindCount]{};
KeroItem g_choiceItem[KindCount]{};

int g_at = -1;                                             // the design on screen, and whether it has to be sent again
bool g_changed = true;
ULONGLONG g_saveAt = 0;
int g_saveIndex = -1;

// ---- menus
constexpr int kSlots = 14;                                 // part pages; parts that belong together share one
struct Slot {
    KeroMenu page = 0;
    KeroItem link = 0, title = 0, show = 0, gear = 0, shape = 0, icon = 0, percent = 0, behind = 0, tone = 0, x = 0, xFine = 0, y = 0, yFine = 0, length = 0, thickness = 0, turn = 0, lean = 0, solid = 0;
    std::vector<int> parts;
} g_slot[kSlots];
KeroItem g_nameItem = 0, g_moveX = 0, g_moveXFine = 0, g_moveY = 0, g_moveYFine = 0, g_size = 0, g_place = 0;

const char* const kPlaces[] = {"As Designed", "Bottom Right", "Bottom Centre", "Bottom Left", "Top Right", "Top Centre", "Top Left", "Centre", "My Own Spot"};
constexpr int kOwnSpot = 8;
const char* const kGearLooks[] = {"Number Only", "Ring", "Hexagon", "Slab", "Strip", "Shift Gate", "Gran Turismo Badge", "Cyber Badge", "Street Badge", "Minimal Badge", "Midnight Badge"};
const char* const kGearKeys[] = {"plain", "ring", "hex", "slab", "strip", "gate", "gt", "cyber", "street", "hollow", "midnight"};
const char* const kShapes[] = {"Tapered", "Rectangle", "Rounded"};
const char* const kShapeKeys[] = {"taper", "rect", "round"};
const char* const kBehind[] = {"Nothing", "Shadow", "Dark Plate", "Ring"};
const char* const kBehindKeys[] = {"none", "shadow", "dark", "ring"};
const char* const kTones[] = {"The Design's Own", "Main", "Accent", "Red Zone", "Warning", "Good"};
const char* const kToneKeys[] = {"", "$ink", "$accent", "$hot", "$warm", "$good"};

template <size_t N> int indexOf(const char* const (&keys)[N], const std::string& v) {
    for (size_t i = 0; i < N; ++i) if (v == keys[i]) return int(i);
    return 0;
}
std::string title(const Design& d) { return (d.own ? "My: " : d.classic ? "Old: " : "1.1: ") + d.name; }
int find(const std::string& id) {
    for (size_t i = 0; i < g_all.size(); ++i) if (g_all[i].now.id == id) return int(i);
    return -1;
}
// Parts with these names move together.
std::string groupOf(const std::string& name) {
    if (!name.compare(0, 5, "Mark ") || name == "Marks") return "Marks";
    if (name == "Left wing" || name == "Right wing") return "Wings";
    return name;
}
bool canColor(const std::string& t) { return t == "text" || t == "rail" || t == "gear" || t == "ribbon" || t == "turn" || t == "lean" || t == "slope" || t == "wheel" || t == "compass"; }

Json* part(int slot, size_t n = 0) {
    if (g_at < 0 || slot < 0 || slot >= kSlots || n >= g_slot[slot].parts.size()) return nullptr;
    auto& parts = g_all[g_at].now.parts();
    const size_t i = size_t(g_slot[slot].parts[n]);
    return i < parts.size() ? &parts[i] : nullptr;
}
const Json* originalPart(int slot, size_t n = 0) {
    if (g_at < 0 || n >= g_slot[slot].parts.size()) return nullptr;
    const auto& parts = g_all[g_at].original.parts();
    const size_t i = size_t(g_slot[slot].parts[n]);
    return i < parts.size() ? &parts[i] : nullptr;
}
Json rootOf(const Design& d) { const Json* r = d.data.get("root"); return r ? *r : Json(); }
Json root() { return rootOf(g_all[g_at].now); }
Json rootAsMade() { return rootOf(g_all[g_at].original); }

void saveNow();
void touched() {                                          // redraw now, save in a moment
    g_changed = true;
    if (g_saveIndex >= 0 && g_saveIndex != g_at) saveNow();
    g_saveIndex = g_at;
    g_saveAt = GetTickCount64() + 1500;
    if (g_host.preview) g_host.preview(-1);
}

void showItem(KeroItem item, bool on) { if (item) g_api->item_set_visible(g_api->context, item, on); }
void setFloat(KeroItem item, double v) { if (item) g_api->item_set_float(g_api->context, item, float(v)); }
void setInt(KeroItem item, double v) { if (item) g_api->item_set_int(g_api->context, item, int(std::lround(v))); }
void setList(KeroItem item, int v) { if (item) g_api->item_set_list(g_api->context, item, v); }
void setToggle(KeroItem item, bool v) { if (item) g_api->item_set_toggle(g_api->context, item, v); }

void syncSlot(int i) {
    Slot& s = g_slot[i];
    const Json* e = part(i);
    showItem(s.link, e != nullptr);
    if (!e) return;
    const Json* o = originalPart(i);
    const std::string t = e->str("t"), name = groupOf(e->str("name"));
    g_api->item_set_label(g_api->context, s.link, name.c_str());
    g_api->item_set_label(g_api->context, s.title, name.c_str());
    showItem(s.gear, t == "gear"); showItem(s.shape, t == "rail");
    showItem(s.icon, t == "rail" && (e->str("src") == "fuel" || e->str("src") == "nos")); showItem(s.percent, t == "rail");
    showItem(s.behind, !hud::isShadow(*e)); showItem(s.tone, canColor(t));
    setToggle(s.show, !e->on("off"));
    setList(s.gear, indexOf(kGearKeys, e->str("style", "plain")));
    setList(s.shape, indexOf(kShapeKeys, e->str("shape", "taper")));
    setToggle(s.icon, e->on("icon", true) && e->num("labelSize", 11) > 0);
    setToggle(s.percent, e->on("pct"));
    setList(s.behind, indexOf(kBehindKeys, e->str("back", "none")));
    setList(s.tone, o && o->str("color") == e->str("color") ? 0 : indexOf(kToneKeys, e->str("color")));
    setFloat(s.x, e->num("x")); setFloat(s.xFine, e->num("x")); setFloat(s.y, e->num("y")); setFloat(s.yFine, e->num("y"));
    setInt(s.length, o ? 100 * e->num("w") / std::max(.1f, o->num("w")) : 100);
    setInt(s.thickness, o ? 100 * e->num("h") / std::max(.1f, o->num("h")) : 100);
    setFloat(s.turn, e->num("r")); setFloat(s.lean, e->num("lean")); setInt(s.solid, 100 * e->num("a", 1));
}
void syncLayout() {
    const Json r = root();
    setFloat(g_moveX, r.num("x")); setFloat(g_moveXFine, r.num("x")); setFloat(g_moveY, r.num("y")); setFloat(g_moveYFine, r.num("y"));
    setInt(g_size, 100 * r.num("s", 1) / std::max(.05f, rootAsMade().num("s", 1)));
}
int spotNow() {
    const Json* kept = g_all[g_at].now.data.get("spot");
    if (kept) return std::clamp(int(kept->number), 0, kOwnSpot);
    const Json r = root(), o = rootAsMade();
    return r.num("x") == o.num("x") && r.num("y") == o.num("y") ? 0 : kOwnSpot;
}
void syncAll() {
    if (g_at < 0 || !g_api) return;
    std::vector<std::string> groups;
    for (auto& s : g_slot) s.parts.clear();
    const auto& parts = g_all[g_at].now.parts();
    for (size_t i = 0; i < parts.size(); ++i) {
        const std::string name = groupOf(parts[i].str("name"));
        size_t k = 0;
        while (k < groups.size() && groups[k] != name) ++k;
        if (k == groups.size()) { if (k == kSlots) k = kSlots - 1; else groups.push_back(name); }
        g_slot[k].parts.push_back(int(i));
    }
    for (int i = 0; i < kSlots; ++i) syncSlot(i);
    syncLayout();
    setList(g_place, spotNow());
}

// ---- where the whole design sits
hud::Box boxNow() {
    const hud::Box b = hud::bounds(g_all[g_at].now, false);     // what you see; a shadow may reach over the edge
    const Json r = root();
    const float z = r.num("s", 1), px = r.num("px"), py = r.num("py");
    return {(b.x - px) * z + px + r.num("x"), (b.y - py) * z + py + r.num("y"), b.w * z, b.h * z};
}
void setRoot(const char* key, double v) { Json r = root(); r.set(key, Json(v)); g_all[g_at].now.data.set("root", r); }
// Changes the size around the screen edge the design is nearest to, so it doesn't drift away from its corner.
void resize(float s) {
    const hud::Box a = boxNow();
    setRoot("s", s);
    const hud::Box b = boxNow();
    const float mid = a.x + a.w / 2, dx = mid > 1200 ? a.x + a.w - b.x - b.w : mid < 720 ? a.x - b.x : 0, dy = a.y + a.h / 2 > 540 ? a.y + a.h - b.y - b.h : a.y - b.y;
    const Json r = root();
    setRoot("x", std::round((r.num("x") + dx) * 10) / 10); setRoot("y", std::round((r.num("y") + dy) * 10) / 10);
}
void moveTo(int place) {
    if (!place) {
        const Json o = rootAsMade();
        const float s = root().num("s", 1);
        for (const char* k : {"x", "y", "s"}) setRoot(k, o.num(k, *k == 's' ? 1.f : 0.f));
        resize(s);
        return;
    }
    if (place == kOwnSpot) return;
    const hud::Box b = boxNow();
    constexpr float gap = 36;
    const bool right = place == 1 || place == 4, left = place == 3 || place == 6, top = place >= 4 && place <= 6;
    const float x = right ? 1920 - gap - b.w : left ? gap : 960 - b.w / 2, y = place == 7 ? 540 - b.h / 2 : top ? gap : 1080 - (place == 2 ? 158 : gap) - b.h;   // in the middle: over the subtitles
    const Json r = root();
    setRoot("x", r.num("x") + x - b.x); setRoot("y", r.num("y") + y - b.y);
}
void keepSpot(int place) { g_all[g_at].now.data.set("spot", Json(double(place))); }

// ---- files
std::wstring fileOf(const Design& d) {
    std::wstring name = L"edited-";
    for (const char c : d.id.substr(0, 40)) name += (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ? wchar_t(c) : L'_';
    return g_folder + name + L".json";
}
void saveNow() {
    if (g_saveIndex < 0 || g_folder.empty()) { g_saveIndex = -1; g_saveAt = 0; return; }
    const Design& d = g_all[size_t(g_saveIndex)].now;
    g_saveIndex = -1; g_saveAt = 0;
    std::error_code e;
    fs::create_directories(g_folder, e);
    Json pack;
    pack.set("format", Json("speedo-pack/1"));
    Json list;
    list.kind = Json::Array;
    list.items.push_back(d.data);
    pack.set("designs", list);
    const std::wstring path = fileOf(d), fresh = path + L".new";
    { std::ofstream out(fs::path(fresh), std::ios::binary | std::ios::trunc); out << hud::writeJson(pack); if (!out) { if (g_host.say) g_host.say("couldn't save your changes to a design"); return; } }
    fs::rename(fs::path(fresh), fs::path(path), e);
    if (e && g_host.say) g_host.say("couldn't save your changes to a design");
}
void take(const Json& j, bool edited) {
    Design d;
    if (!hud::prepare(j, d)) return;
    const int known = find(d.id);
    if (known >= 0) {                                    // no place of its own, or the one everything has in Speedo Studio
        const Json* r = j.get("root");
        if (!r || (!edited && r->num("s", 1) == 1 && !r->num("x") && !r->num("y"))) d.data.set("root", rootOf(g_all[known].original));
    }
    if (edited) { if (known >= 0) { d.classic = g_all[known].now.classic; d.own = g_all[known].now.own; g_all[known].now = std::move(d); } return; }
    d.own = true;
    if (known >= 0) {                                    // a design saved in Speedo Studio takes the place of the one it started from
        if (!g_all[known].now.own) { d.own = false; d.classic = g_all[known].now.classic; }
        g_all[known] = {d, d};
    } else if (g_all.size() < 80) g_all.push_back({d, d});
}
void readFolder(bool edited) {
    std::error_code e;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(g_folder, e), end; !e && it != end && files.size() < 200; it.increment(e)) {
        const std::wstring name = it->path().filename().wstring();
        if (it->path().extension() == L".json" && (name.compare(0, 7, L"edited-") == 0) == edited) files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
    for (const auto& path : files) {
        std::error_code sizeError;
        if (fs::file_size(path, sizeError) > 4000000 || sizeError) continue;
        std::ifstream in(path, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Json j;
        if (!hud::parseJson(text, j)) { if (g_host.say) g_host.say("a design file isn't readable and was left out: " + path.filename().u8string()); continue; }
        if (const Json* list = j.get("designs")) for (const Json& one : list->items) take(one, edited);
        else take(j, edited);
    }
}

// ---- callbacks; user: the slot, or the design's place in the list
int slotOf(void* user) { return int(reinterpret_cast<intptr_t>(user)); }
template <class F> void each(void* user, F&& f) {
    const int i = slotOf(user);
    for (size_t n = 0; n < g_slot[i].parts.size(); ++n) { Json* e = part(i, n); const Json* o = originalPart(i, n); if (e) f(*e, o ? *o : *e); }
    touched();
}
void KEROSENE_CALL onPartShow(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { if (v) e.remove("off"); else e.set("off", Json(1.)); }); }
void KEROSENE_CALL onPartGear(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { if (e.str("t") == "gear") e.set("style", Json(kGearKeys[std::clamp(v, 0, 10)])); }); }
void KEROSENE_CALL onPartShape(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { if (e.str("t") == "rail") e.set("shape", Json(kShapeKeys[std::clamp(v, 0, 2)])); }); }
void KEROSENE_CALL onPartIcon(void* u, int32_t v) {
    each(u, [&](Json& e, const Json& o) { if (e.str("t") != "rail") return; e.set("icon", Json::boolean(v != 0)); if (v && e.num("labelSize", 11) <= 0) { e.set("labelSize", Json(9.)); if (!e.has("label")) e.set("label", Json("")); } (void)o; });
}
void KEROSENE_CALL onPartPercent(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { if (e.str("t") == "rail") e.set("pct", Json(v ? 1. : 0.)); }); }
void KEROSENE_CALL onPartBehind(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { e.set("back", Json(kBehindKeys[std::clamp(v, 0, 3)])); }); }
void KEROSENE_CALL onPartTone(void* u, int32_t v) {
    each(u, [&](Json& e, const Json& o) { if (v > 0 && v < 6) e.set("color", Json(kToneKeys[v])); else if (o.has("color")) e.set("color", Json(o.str("color"))); else e.remove("color"); });
}
void shift(void* u, const char* key, float v) {
    const Json* first = part(slotOf(u));
    if (!first) return;
    const double by = v - first->num(key);
    each(u, [&](Json& e, const Json&) { e.set(key, Json(std::round((e.num(key) + by) * 10) / 10)); });
}
void KEROSENE_CALL onPartX(void* u, float v) { shift(u, "x", v); const int i = slotOf(u); setFloat(g_slot[i].x, v); setFloat(g_slot[i].xFine, v); }
void KEROSENE_CALL onPartY(void* u, float v) { shift(u, "y", v); const int i = slotOf(u); setFloat(g_slot[i].y, v); setFloat(g_slot[i].yFine, v); }
void KEROSENE_CALL onPartLength(void* u, int32_t v) { each(u, [&](Json& e, const Json& o) { e.set("w", Json(o.num("w") * v / 100.)); }); }
void KEROSENE_CALL onPartThickness(void* u, int32_t v) {
    each(u, [&](Json& e, const Json& o) { e.set("h", Json(o.num("h") * v / 100.)); });
}
void KEROSENE_CALL onPartTurn(void* u, float v) { each(u, [&](Json& e, const Json&) { e.set("r", Json(double(v))); }); }
void KEROSENE_CALL onPartLean(void* u, float v) { each(u, [&](Json& e, const Json&) { e.set("lean", Json(double(v))); }); }
void KEROSENE_CALL onPartSolid(void* u, int32_t v) { each(u, [&](Json& e, const Json&) { e.set("a", Json(v / 100.)); }); }
void KEROSENE_CALL onPartReset(void* u) { each(u, [](Json& e, const Json& o) { const Json copy = o; e = copy; }); syncSlot(slotOf(u)); }

void KEROSENE_CALL onPlace(void*, int32_t v) { if (g_at < 0) return; moveTo(v); keepSpot(v); syncLayout(); touched(); }
void moved(const char* key, float v) { if (g_at < 0) return; setRoot(key, v); keepSpot(kOwnSpot); syncLayout(); setList(g_place, spotNow()); touched(); }
void KEROSENE_CALL onMoveX(void*, float v) { moved("x", v); }
void KEROSENE_CALL onMoveY(void*, float v) { moved("y", v); }
void KEROSENE_CALL onSize(void*, int32_t v) {
    if (g_at < 0) return;
    const int spot = spotNow();
    resize(v / 100.f * rootAsMade().num("s", 1));
    if (spot > 0 && spot < kOwnSpot) moveTo(spot);
    keepSpot(spot);
    syncLayout();
    touched();
}
void KEROSENE_CALL onReset(void*) {
    if (g_at < 0) return;
    g_all[g_at].now = g_all[g_at].original;
    syncAll();
    g_changed = true;
    if (g_saveIndex == g_at) { g_saveIndex = -1; g_saveAt = 0; }
    if (!g_folder.empty()) DeleteFileW(fileOf(g_all[g_at].now).c_str());   // only the file this menu wrote
    if (g_host.preview) g_host.preview(-1);
}
void KEROSENE_CALL onPick(void* user) {
    const int i = slotOf(user);
    if (i < 0 || i >= int(g_all.size())) return;
    int kind = g_host.kindNow ? g_host.kindNow() : -1;
    if (kind < 0) {                                        // on foot: what the design was made for
        static const char* const kMade[] = {"car", "bike", "truck", "cycle", "boat", "air", "heli"};
        kind = indexOf(kMade, g_all[i].now.kind);
    }
    if (!g_host.keepForVehicle || !g_host.keepForVehicle(g_all[i].now.id)) { g_choice[kind] = i; setList(g_choiceItem[kind], i); }
    if (g_host.preview) g_host.preview(kind);
}
void KEROSENE_CALL onChoice(void* user, int32_t v) {
    const int kind = slotOf(user);
    g_choice[kind] = std::clamp(v, 0, int(g_all.size()) - 1);
    if (g_host.preview) g_host.preview(kind);
}
void KEROSENE_CALL nameNow(void*, char* out, uint32_t cap) { snprintf(out, cap, "%s", g_at < 0 ? "" : title(g_all[g_at].now).c_str()); }
void* slotUser(int i) { return reinterpret_cast<void*>(intptr_t(i)); }

}  // namespace

void load(const std::wstring& folder, const Host& host, const Before& before) {
    g_host = host;
    g_folder = folder;
    g_all.clear();
    for (Design& d : hud::builtIn()) {
        hud::placeLikeBefore(d, before.x, before.y, before.size);
        if (d.classic) for (Json& e : d.parts()) {
            const std::string t = e.str("t"), name = e.str("name");
            const float by = t == "meter" || t == "revbar" ? before.dial : name == "Speed" || name == "Unit" ? before.speed : t == "gear" ? before.gear : t == "lamps" ? before.lamps : 100.f;
            if (by != 100) { e.set("w", Json(e.num("w") * by / 100.)); e.set("h", Json(e.num("h") * by / 100.)); }
        }
        g_all.push_back({d, d});
    }
    g_at = -1;
    g_changed = true;
    g_saveIndex = -1; g_saveAt = 0;
    if (!g_folder.empty()) { readFolder(false); readFolder(true); }
    for (int k = 0; k < KindCount; ++k) g_choice[k] = std::max(0, find(kKindDefault[k]));
}

void addMenus(const KeroseneApiV1* api, KeroMenu page) {
    g_api = api;
    void* c = api->context;
    for (auto& s : g_slot) s = Slot();
    const KeroMenu fresh = api->menu_create(c, "1.1 Designs"), old = api->menu_create(c, "Old Designs");
    const bool any = std::any_of(g_all.begin(), g_all.end(), [](const Entry& e) { return e.now.own; });
    const KeroMenu mine = any ? api->menu_create(c, "My Designs") : 0;
    const KeroMenu kinds = api->menu_create(c, "Design for Each Vehicle"), parts = api->menu_create(c, "Parts");
    api->add_header(c, page, "Design");
    g_nameItem = api->add_info(c, page, "Now", "The design on screen, or the last one that was. The settings below change this one.", nameNow, nullptr);
    api->add_link(c, page, "1.1", "The new designs: for cars, motorcycles, trucks, bicycles, boats, planes and helicopters.", fresh);
    api->add_link(c, page, "Old", "The looks from 1.0, analog and digital, with the new fuel and boost bars.", old);
    if (mine) api->add_link(c, page, "My Designs", "Designs from your own files.", mine);
    api->add_link(c, page, "Design for Each Vehicle", "Which design cars, motorcycles, trucks, bicycles, boats, planes and helicopters use.", kinds);
    api->add_link(c, page, "Parts", "Every part of this design has its own page: move it, stretch it, turn it, change its style or hide it.", parts);

    std::vector<std::string> names;
    std::vector<const char*> options;
    for (const Entry& e : g_all) names.push_back(title(e.now));
    for (const auto& n : names) options.push_back(n.c_str());
    for (size_t i = 0; i < g_all.size(); ++i) {
        const Design& d = g_all[i].now;
        const std::string about = d.data.str("note") + (d.data.has("note") ? " " : "") + "Used for the kind of vehicle you're in; on foot, for the kind it was made for.";
        api->add_action(c, d.own ? mine : d.classic ? old : fresh, d.name.c_str(), about.c_str(), onPick, slotUser(int(i)));
    }
    for (int k = 0; k < KindCount; ++k) {
        g_choiceItem[k] = api->add_list(c, kinds, kKindNames[k], "Shows it for a few seconds while you're on foot.", options.data(), uint32_t(options.size()), g_choice[k], onChoice, slotUser(k));
        api->item_set_saved(c, g_choiceItem[k], 1);
    }

    api->add_header(c, page, "Place and Size");
    g_place = api->add_list(c, page, "Position", "Where this design sits. Each design keeps its own.", kPlaces, uint32_t(std::size(kPlaces)), 0, onPlace, nullptr);
    g_moveX = api->add_float(c, page, "Move X", "Left and right, on a screen 1920 wide.", 0, -1920, 1920, 5, "%.1f", onMoveX, nullptr);
    g_moveXFine = api->add_float(c, page, "Move X, Fine", "The same in tenths.", 0, -1920, 1920, .1f, "%.1f", onMoveX, nullptr);
    g_moveY = api->add_float(c, page, "Move Y", "Up and down, on a screen 1080 high.", 0, -1080, 1080, 5, "%.1f", onMoveY, nullptr);
    g_moveYFine = api->add_float(c, page, "Move Y, Fine", "The same in tenths.", 0, -1080, 1080, .1f, "%.1f", onMoveY, nullptr);
    g_size = api->add_int(c, page, "Size", "The whole design. 100% is the size it comes with.", 100, 40, 250, 1, "%d%%", onSize, nullptr);
    api->add_action(c, page, "Reset This Design", "Undoes every change you made to it, its parts included.", onReset, nullptr);

    for (int i = 0; i < kSlots; ++i) {
        Slot& s = g_slot[i];
        void* u = slotUser(i);
        s.page = api->menu_create(c, "Part");
        if (!s.page) break;
        s.link = api->add_link(c, parts, "Part", "Change this part.", s.page);
        s.title = api->add_header(c, s.page, "Part");
        s.show = api->add_toggle(c, s.page, "Show", "Hides it without losing its settings.", 1, onPartShow, u);
        s.gear = api->add_list(c, s.page, "Style", "From a plain number to a badge.", kGearLooks, uint32_t(std::size(kGearLooks)), 0, onPartGear, u);
        s.shape = api->add_list(c, s.page, "Bar Shape", "Thin to thick, an even rectangle, or with round ends.", kShapes, 3, 0, onPartShape, u);
        s.icon = api->add_toggle(c, s.page, "Icon", "The fuel pump or bottle beside the bar.", 1, onPartIcon, u);
        s.percent = api->add_toggle(c, s.page, "Percent", "The number beside the bar.", 0, onPartPercent, u);
        s.behind = api->add_list(c, s.page, "Behind It", "A soft shadow, a dark plate or a ring behind this part.", kBehind, 4, 0, onPartBehind, u);
        s.tone = api->add_list(c, s.page, "Color", "One of this design's colors.", kTones, 6, 0, onPartTone, u);
        s.x = api->add_float(c, s.page, "X", "The middle of the part, on a screen 1920 wide.", 0, -400, 2320, 2, "%.1f", onPartX, u);
        s.xFine = api->add_float(c, s.page, "X, Fine", "The same in tenths.", 0, -400, 2320, .1f, "%.1f", onPartX, u);
        s.y = api->add_float(c, s.page, "Y", "The middle of the part, on a screen 1080 high.", 0, -400, 1480, 2, "%.1f", onPartY, u);
        s.yFine = api->add_float(c, s.page, "Y, Fine", "The same in tenths.", 0, -400, 1480, .1f, "%.1f", onPartY, u);
        s.length = api->add_int(c, s.page, "Length", "Side to side.", 100, 10, 500, 1, "%d%%", onPartLength, u);
        s.thickness = api->add_int(c, s.page, "Thickness", "Top to bottom.", 100, 10, 500, 1, "%d%%", onPartThickness, u);
        s.turn = api->add_float(c, s.page, "Turn", "Degrees, clockwise.", 0, -180, 180, 1, "%.0f\xC2\xB0", onPartTurn, u);
        s.lean = api->add_float(c, s.page, "Lean", "Slants it like italic type.", 0, -45, 45, 1, "%.0f\xC2\xB0", onPartLean, u);
        s.solid = api->add_int(c, s.page, "Opacity", "How solid it is.", 100, 5, 100, 5, "%d%%", onPartSolid, u);
        api->add_action(c, s.page, "Reset This Part", "Puts it back the way the design had it.", onPartReset, u);
    }
}

std::string choice(int kind) { const int i = g_choice[std::clamp(kind, 0, KindCount - 1)]; return i < int(g_all.size()) ? g_all[i].now.id : ""; }

void show(const std::string& id) {
    int i = g_at >= 0 && g_all[g_at].now.id == id ? g_at : find(id);
    if (i < 0) i = g_choice[Car];
    if (i < 0 || i >= int(g_all.size())) return;
    if (i != g_at) { g_at = i; g_changed = true; syncAll(); }
    if (!g_changed) return;
    g_changed = false;
    speedfx::setDesign(std::make_shared<const Design>(g_all[i].now));
}

void tick() {
    if (g_at < 0 && !g_all.empty()) show(choice(Car));     // so the menu has something to change before the first drive
    if (g_saveAt && GetTickCount64() >= g_saveAt) saveNow();
}
void close() { if (g_saveAt) saveNow(); g_api = nullptr; g_at = -1; }

}  // namespace designs
