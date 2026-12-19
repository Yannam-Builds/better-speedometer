// Better Speedometer: a Kerosene add-on. An animated speedometer drawn on the GPU in its own small window over the
// game: four looks (Apex, Night Sprint, Reference, Telemetry), analog or digital, with your car's real gear and
// engine speed on game build 1.0.2.1 (speed alone on anything else, or in a vehicle without a gearbox).
//
// Build with build.bat, then copy BetterSpeedometer.asi next to Kerosene.asi in the mods folder.
#define NOMINMAX
#include <windows.h>
#include "kerosene_addon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>

#include "natives.h"   // ViceHook SDK
#include "gearbox.h"
#include "speedfx.h"

namespace {

const char* const kStyles[] = {"Analog", "Digital"};
const char* const kThemes[] = {"Apex", "Night Sprint", "Reference", "Telemetry"};
const char* const kUnits[] = {"MPH", "KM/H", "M/S"};
const float kPerMps[] = {2.2369363f, 3.6f, 1.f};
const char* const kPlaces[] = {"Bottom Right", "Bottom Centre", "Bottom Left", "Top Right", "Top Left", "Custom"};
const int kPlaceX[] = {97, 50, 3, 97, 3}, kPlaceY[] = {95, 97, 80, 5, 5};
const char* const kDials[] = {"RPM when available", "Always speed"};
const char* const kAccents[] = {"Pink", "Red", "Orange", "Gold", "Lime", "Cyan", "Blue", "Purple", "White"};
const unsigned kAccentRgb[] = {0xFF2D7A, 0xFF3B3B, 0xFF7A1A, 0xFFC531, 0x9BEA3A, 0x29D7FF, 0x4C7DFF, 0xB15CFF, 0xEDEDF2};

const KeroseneApiV1* g_api = nullptr;
bool g_on = true, g_assists = true, g_sweep = true, g_hook = true;
int g_style = 0, g_theme = 0, g_units = 1, g_place = 0, g_x = 97, g_y = 95, g_size = 100, g_dial = 0, g_accent = 0, g_opacity = 100;
KeroItem g_xItem = 0, g_yItem = 0;
bool g_started = false, g_failed = false, g_hookTried = false;
double g_clock = 0, g_previewUntil = 0;
speedfx::State g_last;

void logInfo(const std::string& t) {
    if (!g_api || !g_api->log || t.empty()) return;
    size_t from = 0;
    while (from <= t.size()) {   // one call per line
        const size_t nl = t.find('\n', from);
        const std::string line = t.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
        if (!line.empty()) g_api->log(g_api->context, KEROSENE_LOG_INFO, line.c_str());
        if (nl == std::string::npos) break;
        from = nl + 1;
    }
}
void toast(const char* t) { if (g_api && g_api->notify) g_api->notify(g_api->context, t); }

bool cleanMode() {
    return g_api && KEROSENE_API_HAS(g_api, get_state) && (g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE);
}

// A made-up drive for Preview: launch through four gears with shifts, then ease off.
void previewValues(speedfx::State& s, double t) {
    const double shiftAt[] = {0, 1.4, 2.7, 4.0, 99};
    int gear = 1;
    while (t >= shiftAt[gear]) ++gear;
    const double inGear = (t - shiftAt[gear - 1]) / (shiftAt[gear] - shiftAt[gear - 1]);
    s.hasGear = true;
    s.gear = std::min(gear, 4);
    s.hasRpm = g_dial == 0;
    s.idleRpm = 800; s.limitRpm = 7600; s.redlineRpm = 6800;
    s.rpm = t < 4 ? float(2600 + 5000 * std::min(1.0, inGear)) : float(7400 - 2500 * std::min(1.0, (t - 4) / 1.5));
    s.speed = float(std::min(t, 4.6) * 38) * kPerMps[g_units] / 3.6f;
    s.topSpeed = 240 * kPerMps[g_units] / 3.6f;
}

void KEROSENE_CALL onTick(void*, double dt) {
    g_clock += dt;
    for (auto& line : speedfx::takeLog()) logInfo(line);
    logInfo(gearbox::takeLog());
    if (!g_on || g_failed) {
        if (g_started) { speedfx::State off = g_last; off.show = false; speedfx::update(off); }
        return;
    }
    if (!g_started) {
        g_started = speedfx::start();
        if (!g_started) { g_failed = true; logInfo("better speedometer: the dial couldn't start"); return; }
    }
    if (!speedfx::running()) { g_failed = true; return; }
    if (g_hook && !g_hookTried && gearbox::supported()) {
        // Installing the hook briefly pauses the game's threads: do it off the game's own thread.
        g_hookTried = true;
        std::thread([] { gearbox::attach(); }).detach();
    }

    speedfx::State s;
    s.theme = g_theme; s.style = g_style; s.units = g_units;
    s.x = float(g_x); s.y = float(g_y); s.size = float(g_size);
    s.assists = g_assists; s.sweep = g_sweep;
    s.accent = kAccentRgb[g_accent]; s.opacity = g_opacity / 100.f;

    const bool preview = g_clock < g_previewUntil;
    const Entity ped = PLAYER::PLAYER_PED_ID();
    const bool seated = PED::IS_PED_SITTING_IN_ANY_VEHICLE(ped);
    if (preview) {
        s.show = true;
        previewValues(s, 6 - (g_previewUntil - g_clock));
    } else if (seated && !cleanMode() && !CAM::IS_SCREEN_FADED_OUT() && !STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) {
        const Entity car = PED::GET_VEHICLE_PED_IS_USING(ped, FALSE);
        if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) {
            const float mps = ENTITY::GET_ENTITY_SPEED(car);
            s.show = true;
            s.speed = std::isfinite(mps) && mps > 0 && mps < 500 ? mps * kPerMps[g_units] : 0;
            const float top = VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED(car);
            s.topSpeed = (std::isfinite(top) && top > 5 ? top * 1.1f : 70.f) * kPerMps[g_units];
            const auto r = gearbox::update(&car, std::isfinite(mps) ? mps : 0.f);
            s.hasGear = r.found;
            s.gear = r.gear;
            s.hasRpm = r.hasRpm && g_dial == 0;
            if (s.hasRpm) {
                s.rpm = r.rpm;
                s.idleRpm = r.idleRpm;
                s.limitRpm = r.limitRpm;
                s.redlineRpm = std::round(r.limitRpm * .9f / 250) * 250;   // the red zone: the last tenth
            }
        }
    }
    if (!s.show) gearbox::update(nullptr, 0);
    g_last = s;
    speedfx::update(s);
}

void KEROSENE_CALL onOn(void*, int32_t v) { g_on = v != 0; }
void KEROSENE_CALL onStyle(void*, int32_t v) { g_style = std::clamp(v, 0, 1); }
void KEROSENE_CALL onTheme(void*, int32_t v) { g_theme = std::clamp(v, 0, 3); }
void KEROSENE_CALL onUnits(void*, int32_t v) { g_units = std::clamp(v, 0, 2); }
void KEROSENE_CALL onDial(void*, int32_t v) { g_dial = std::clamp(v, 0, 1); }
void KEROSENE_CALL onAssists(void*, int32_t v) { g_assists = v != 0; }
void KEROSENE_CALL onSweep(void*, int32_t v) { g_sweep = v != 0; }
void KEROSENE_CALL onAccent(void*, int32_t v) { g_accent = std::clamp(v, 0, 8); g_previewUntil = g_clock + 4; }
void KEROSENE_CALL onOpacity(void*, int32_t v) { g_opacity = std::clamp(v, 20, 100); g_previewUntil = g_clock + 3; }
void KEROSENE_CALL onHook(void*, int32_t v) {
    g_hook = v != 0;
    if (!g_hook) { gearbox::detach(); g_hookTried = false; }
}
void KEROSENE_CALL onPlace(void*, int32_t v) {
    g_place = std::clamp(v, 0, 5);
    if (g_place < 5) {
        g_x = kPlaceX[g_place];
        g_y = kPlaceY[g_place];
        if (g_xItem) g_api->item_set_int(g_api->context, g_xItem, g_x);
        if (g_yItem) g_api->item_set_int(g_api->context, g_yItem, g_y);
        g_previewUntil = g_clock + 6;
    }
}
void KEROSENE_CALL onX(void*, int32_t v) { g_x = std::clamp(v, 0, 100); g_previewUntil = g_clock + 3; }
void KEROSENE_CALL onY(void*, int32_t v) { g_y = std::clamp(v, 0, 100); g_previewUntil = g_clock + 3; }
void KEROSENE_CALL onSize(void*, int32_t v) { g_size = std::clamp(v, 50, 200); g_previewUntil = g_clock + 3; }
void KEROSENE_CALL onPreview(void*) { g_previewUntil = g_clock + 6; }
void KEROSENE_CALL txtState(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", g_failed ? "the dial couldn't start (see ViceHook.log)" : gearbox::describe().c_str());
}
void KEROSENE_CALL onEffectsOff(void*, const KeroEventV1*) { g_previewUntil = 0; }

}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof out->id, "local.pranav.better-speedometer");
    snprintf(out->name, sizeof out->name, "Better Speedometer");
    snprintf(out->version, sizeof out->version, "1.0.0-rc2");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->size < sizeof(KeroseneApiV1) || !KEROSENE_API_HAS(api, item_set_saved)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;
    g_started = g_failed = g_hookTried = false;
    api->register_tick(c, onTick, nullptr);
    if (KEROSENE_API_HAS(api, subscribe)) api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);

    const KeroMenu page = api->menu_create(c, "Better Speedometer");
    api->add_header(c, page, "Speedometer");
    api->item_set_saved(c, api->add_toggle(c, page, "Enabled", "Shows the speedometer whenever you're in a vehicle. Windowed or borderless mode: it's drawn in its own window over the game.", 1, onOn, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Style", "Analog: a dial with a needle and the speed beside it. Digital: big numbers and an RPM bar.", kStyles, 2, 0, onStyle, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Theme", "Apex: hairline ticks. Night Sprint: heavy dashes, rings drifting round the gear. Reference: one clean ring. Telemetry: a silver ring that lights up to the needle.", kThemes, 4, 0, onTheme, nullptr), 1);
    DWORD measure = 0;   // 1 = US system: start on MPH there (only until you pick one)
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&measure), 2);
    g_units = measure == 1 ? 0 : 1;
    api->item_set_saved(c, api->add_list(c, page, "Units", "Miles, kilometres per hour, or metres per second.", kUnits, 3, g_units, onUnits, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Dial Shows", "RPM when available: the needle and bar follow the engine (game build 1.0.2.1, vehicles with gears); speed otherwise. Always speed: the needle follows your speed.", kDials, 2, 0, onDial, nullptr), 1);

    api->item_set_saved(c, api->add_list(c, page, "Accent", "The red zone, gear ring and shift arc colour.", kAccents, 9, 0, onAccent, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Opacity", "How solid the speedometer is over the game.", 100, 20, 100, 5, "%d%%", onOpacity, nullptr), 1);

    api->add_header(c, page, "Placement");
    api->item_set_saved(c, api->add_list(c, page, "Position", "Where it sits. Custom keeps your own X and Y below.", kPlaces, 6, 0, onPlace, nullptr), 1);
    g_xItem = api->add_int(c, page, "X", "0% is the left edge, 100% the right. Previews while you adjust.", 97, 0, 100, 1, "%d%%", onX, nullptr);
    api->item_set_saved(c, g_xItem, 1);
    g_yItem = api->add_int(c, page, "Y", "0% is the top, 100% the bottom. Previews while you adjust.", 95, 0, 100, 1, "%d%%", onY, nullptr);
    api->item_set_saved(c, g_yItem, 1);
    api->item_set_saved(c, api->add_int(c, page, "Size", "Scales the speedometer.", 100, 50, 200, 5, "%d%%", onSize, nullptr), 1);
    api->add_action(c, page, "Preview", "Shows it for a few seconds with a pretend launch through the gears, also on foot.", onPreview, nullptr);

    api->add_header(c, page, "Details");
    api->item_set_saved(c, api->add_toggle(c, page, "Ignition Sweep", "The needle sweeps to the top and back when you get in.", 1, onSweep, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Assist Labels", "The small ABS / TCS / STM labels.", 1, onAssists, nullptr), 1);
    api->item_set_saved(c, api->add_toggle(c, page, "Read Engine Speed", "A small hook on the game's gearbox update copies the engine speed (1.0.2.1 only). Off: the gear still shows, the dial follows speed.", 1, onHook, nullptr), 1);
    api->add_info(c, page, "Reading", "What the speedometer gets from your vehicle right now.", txtState, nullptr);
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    gearbox::detach();
    speedfx::stop();
    g_api = nullptr;
}
}
