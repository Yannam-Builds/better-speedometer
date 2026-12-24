// Tests the design menus with a pretend Kerosene: picking, changing parts, saving, loading and resetting. No game needed.
#include <windows.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include "designs.h"
#include "speedfx.h"

struct Item { std::string label, kind; int menu; bool visible = true; double value = 0; std::vector<std::string> options; void* user = nullptr; void* fn = nullptr; double lo = 0, hi = 0; KeroTextFn text = nullptr; int target = 0; };
static std::vector<Item> items(1);
static std::vector<std::string> menus(1);
static int bad = 0, kind = -1, previews = 0;
static std::shared_ptr<const hud::Design> shown;
namespace speedfx { void setDesign(std::shared_ptr<const hud::Design> d) { shown = d; } }
#define CHECK(x) do { if (!(x)) { ++bad; printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static KeroItem put(Item i) { items.push_back(i); return KeroItem(items.size() - 1); }
static KeroMenu KEROSENE_CALL menu(void*, const char* t) { menus.push_back(t); return KeroMenu(menus.size() - 1); }
static KeroItem KEROSENE_CALL action(void*, KeroMenu m, const char* l, const char* d, KeroActionFn f, void* u) { CHECK(strlen(d) <= KEROSENE_MAX_DESCRIPTION); return put({l, "action", int(m), true, 0, {}, u, (void*)f}); }
static KeroItem KEROSENE_CALL toggle(void*, KeroMenu m, const char* l, const char*, int32_t v, KeroToggleFn f, void* u) { return put({l, "toggle", int(m), true, double(v), {}, u, (void*)f}); }
static KeroItem KEROSENE_CALL number(void*, KeroMenu m, const char* l, const char*, int32_t v, int32_t a, int32_t b, int32_t, const char*, KeroIntFn f, void* u) { return put({l, "int", int(m), true, double(v), {}, u, (void*)f, double(a), double(b)}); }
static KeroItem KEROSENE_CALL real(void*, KeroMenu m, const char* l, const char*, float v, float a, float b, float, const char*, KeroFloatFn f, void* u) { return put({l, "float", int(m), true, v, {}, u, (void*)f, a, b}); }
static KeroItem KEROSENE_CALL list(void*, KeroMenu m, const char* l, const char*, const char* const* o, uint32_t n, int32_t v, KeroIntFn f, void* u) { CHECK(n <= KEROSENE_MAX_OPTIONS); return put({l, "list", int(m), true, double(v), std::vector<std::string>(o, o + n), u, (void*)f}); }
static KeroItem KEROSENE_CALL link(void*, KeroMenu m, const char* l, const char*, KeroMenu t) { Item i{l, "link", int(m)}; i.target = int(t); return put(i); }
static KeroItem KEROSENE_CALL info(void*, KeroMenu m, const char* l, const char*, KeroTextFn f, void* u) { Item i{l, "info", int(m)}; i.text = f; i.user = u; return put(i); }
static KeroItem KEROSENE_CALL header(void*, KeroMenu m, const char* l) { return put({l, "header", int(m)}); }
static int32_t KEROSENE_CALL setLabel(void*, KeroItem i, const char* l) { items[i].label = l; return 0; }
static int32_t KEROSENE_CALL setV(void*, KeroItem i, int32_t v) { items[i].value = v; return 0; }
static int32_t KEROSENE_CALL setF(void*, KeroItem i, float v) { items[i].value = v; return 0; }
static int32_t KEROSENE_CALL setVis(void*, KeroItem i, int32_t v) { items[i].visible = v != 0; return 0; }
static int32_t KEROSENE_CALL saved(void*, KeroItem, int32_t) { return 0; }

static int menuOf(const char* t) { for (size_t i = 1; i < menus.size(); ++i) if (menus[i] == t) return int(i); return 0; }
static int item(int m, const char* l) { for (size_t i = 1; i < items.size(); ++i) if (items[i].menu == m && items[i].label == l) return int(i); printf("no item %s in menu %d\n", l, m); ++bad; return 0; }
static int partPage(const char* name) { const int p = menuOf("Parts"); for (auto& i : items) if (i.menu == p && i.kind == "link" && i.visible && i.label == name) return i.target; printf("no part %s\n", name); ++bad; return 0; }
static void use(int i, double v = 0) {
    Item& t = items[i];
    t.value = v;
    if (t.kind == "action") KeroActionFn(t.fn)(t.user); else if (t.kind == "float") KeroFloatFn(t.fn)(t.user, float(v)); else KeroIntFn(t.fn)(t.user, int(v));
}
static const hud::Json* partNamed(const char* n) { for (auto& e : shown->parts()) if (e.str("name") == n) return &e; return nullptr; }
static KeroseneApiV1 api{};
static std::wstring folder;
static void start() { items.resize(1); menus.resize(1); designs::load(folder, {[](int) { ++previews; }, [] { return kind; }, [](const std::string&) { return false; }, [](const std::string& s) { printf("  says: %s\n", s.c_str()); }}); const KeroMenu m = menu(nullptr, "Better Speedometer"); designs::addMenus(&api, m); designs::tick(); }

int main() {
    api.size = sizeof api;
    api.menu_create = menu; api.add_action = action; api.add_toggle = toggle; api.add_int = number; api.add_float = real; api.add_list = list; api.add_link = link; api.add_info = info; api.add_header = header;
    api.item_set_label = setLabel; api.item_set_toggle = setV; api.item_set_int = setV; api.item_set_list = setV; api.item_set_float = setF; api.item_set_visible = setVis; api.item_set_saved = saved;
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    folder = std::wstring(temp) + L"bs-menu-test-" + std::to_wstring(GetCurrentProcessId()) + L"\\";
    start();
    CHECK(menus.size() <= KEROSENE_MAX_MENUS);
    std::map<int, int> per;
    for (auto& i : items) CHECK(++per[i.menu] <= KEROSENE_MAX_ITEMS_PER_MENU);
    CHECK(shown && shown->name == "Riptide");
    int old = 0, fresh = 0;
    for (auto& i : items) if (i.kind == "action") { old += i.menu == menuOf("Old Designs"); fresh += i.menu == menuOf("1.1 Designs"); }
    CHECK(old == 10 && fresh == 10);

    // Move the speed by tenths, turn the gear into a badge, make the fuel bar round
    int p = partPage("Speed");
    const float x = partNamed("Speed")->num("x");
    use(item(p, "X, Fine"), x + .3); designs::show("1");
    CHECK(std::abs(partNamed("Speed")->num("x") - x - .3f) < .02f && std::abs(items[item(p, "X")].value - x - .3) < .02);
    use(item(p, "Length"), 150); designs::show("1");
    CHECK(std::abs(partNamed("Speed")->num("w") - 176 * 1.5f) < .1f);
    CHECK(!items[item(p, "Bar Shape")].visible && !items[item(p, "Style")].visible && items[item(p, "Color")].visible);
    p = partPage("Gear"); use(item(p, "Style"), 6); use(item(p, "Behind It"), 1); designs::show("1");
    CHECK(partNamed("Gear")->str("style") == "gt" && partNamed("Gear")->str("back") == "shadow");
    p = partPage("Fuel"); CHECK(items[item(p, "Bar Shape")].visible); use(item(p, "Bar Shape"), 2); use(item(p, "Icon"), 1); use(item(p, "Percent"), 1); designs::show("1");
    CHECK(partNamed("Fuel")->str("shape") == "round" && partNamed("Fuel")->num("labelSize") == 9);
    p = partPage("Rev wave"); use(item(p, "Show"), 0); designs::show("1"); CHECK(partNamed("Rev wave")->on("off"));

    // Placement keeps it on the screen, in every corner and size
    const int main1 = 1;
    for (int spot = 1; spot < 8; ++spot) for (int size : {40, 100, 180}) {
        use(item(main1, "Position"), spot); use(item(main1, "Size"), size); designs::show("1");
        const hud::Box b = hud::bounds(*shown); const hud::Json& r = *shown->data.get("root");
        const float z = r.num("s"), l = (b.x - r.num("px")) * z + r.num("px") + r.num("x"), t = (b.y - r.num("py")) * z + r.num("py") + r.num("y");
        if (l < 0 || t < 0 || l + b.w * z > 1921 || t + b.h * z > 1081) { ++bad; printf("spot %d size %d is off the screen: %.0f %.0f %.0f %.0f\n", spot, size, l, t, b.w * z, b.h * z); }
    }
    use(item(main1, "Position"), 0); use(item(main1, "Size"), 100); designs::show("1");
    CHECK(std::abs(shown->data.get("root")->num("s") - .65f) < .001f && std::abs(shown->data.get("root")->num("x") - hud::builtIn()[10].data.get("root")->num("x")) < .2f && items[item(main1, "Position")].value == 0);
    use(item(main1, "Move X, Fine"), 12.3); CHECK(items[item(main1, "Position")].value == 8);

    // A design with a shadow: its numbers go to the corner, the shadow may reach past it
    designs::show("22"); use(item(main1, "Position"), 1); designs::show("22");
    { const hud::Box b = hud::bounds(*shown, false); const hud::Json& r = *shown->data.get("root"); const float z = r.num("s"); CHECK(std::abs((b.x + b.w - r.num("px")) * z + r.num("px") + r.num("x") - 1884) < 1 && hud::bounds(*shown).w > b.w + 50); }
    use(item(main1, "Reset This Design")); designs::show("1");

    // Change another design at once: both must be saved
    kind = designs::Boat;
    use(item(menuOf("1.1 Designs"), "Clearview")); CHECK(designs::choice(designs::Boat) == "21" && designs::choice(designs::Car) == "1");
    designs::show("21"); use(item(partPage("Waypoint"), "Opacity"), 50);
    kind = -1; use(item(menuOf("1.1 Designs"), "Skyline")); CHECK(designs::choice(designs::Plane) == "10");
    designs::close();
    CHECK(std::filesystem::exists(folder + L"edited-1.json") && std::filesystem::exists(folder + L"edited-21.json"));

    // Files: one from Speedo Studio, a broken one, and one that's new
    { std::ofstream(std::filesystem::path(folder + L"mine.json")) << "{\"format\":\"speedo-pack/1\",\"designs\":[{\"n\":\"m1\",\"name\":\"Just Speed\",\"els\":[{\"t\":\"text\",\"text\":\"{speed}\",\"x\":960,\"y\":900,\"h\":90,\"font\":\"Geist\"},{\"t\":\"unknown\",\"x\":5,\"y\":5}]}]}"; }
    { std::ofstream(std::filesystem::path(folder + L"broken.json")) << "{ this is not json"; }
    start();
    CHECK(partNamed("Gear")->str("style") == "gt" && partNamed("Rev wave")->on("off") && shown->data.get("root")->num("x") > 12.2f);
    CHECK(items[item(partPage("Speed"), "Length")].value == 150);
    CHECK(menuOf("My Designs"));
    use(item(menuOf("My Designs"), "Just Speed")); designs::show("m1"); CHECK(shown->name == "Just Speed" && partNamed("text")->num("w") > 90);
    designs::show("1"); use(item(partPage("Gear"), "Reset This Part")); designs::show("1"); CHECK(!partNamed("Gear")->has("style") && partNamed("Rev wave")->on("off"));
    use(item(1, "Reset This Design")); designs::show("1"); CHECK(!partNamed("Rev wave")->on("off") && !std::filesystem::exists(folder + L"edited-1.json"));
    // Changes saved without a place, and 1.0's own size and place
    designs::close();
    { std::ofstream(std::filesystem::path(folder + L"edited-5.json")) << "{\"n\":\"5\",\"name\":\"Katana\",\"els\":[{\"t\":\"text\",\"name\":\"Speed\",\"text\":\"{speed}\",\"x\":1600,\"y\":900,\"h\":90}]}"; }
    start(); designs::show("5"); CHECK(shown->parts().size() == 1 && std::abs(shown->data.get("root")->num("s") - .65f) < .001f);
    designs::close();
    designs::load(folder, {}, {98, 97, 80}); { items.resize(1); menus.resize(1); const KeroMenu m = menu(nullptr, "Better Speedometer"); designs::addMenus(&api, m); }
    designs::show("A1"); CHECK(std::abs(shown->data.get("root")->num("s") - .576f) < .001f);
    designs::show("5"); CHECK(std::abs(shown->data.get("root")->num("s") - .52f) < .001f);
    designs::close();
    std::filesystem::remove(folder + L"edited-5.json");
    start();
    // Every setting of every part of every design, at both ends
    for (auto& i : std::vector<Item>(items)) if (i.menu == menuOf("1.1 Designs") || i.menu == menuOf("Old Designs")) {
        const int at = item(i.menu, i.label.c_str());
        use(at);
        for (int k = 0; k < designs::KindCount; ++k) designs::show(designs::choice(k));
        for (size_t n = 1; n < items.size(); ++n) if (menus[items[n].menu] == "Part" && items[n].kind != "action" && items[n].kind != "header") {
            if (items[n].kind == "list") use(int(n), double(items[n].options.size() - 1)); else if (items[n].kind == "toggle") use(int(n), 1); else { use(int(n), items[n].lo); use(int(n), items[n].hi); }
        }
        designs::show(shown->id);
        for (auto& e : shown->parts()) CHECK(std::isfinite(e.num("x")) && e.num("w") > 0 && e.num("h") > 0);
        use(item(1, "Reset This Design"));
    }
    designs::close();
    std::error_code e;
    std::filesystem::remove_all(folder, e);
    printf("%d menus, %d items, %d failed\n", int(menus.size()) - 1, int(items.size()) - 1, bad);
    return bad;
}
