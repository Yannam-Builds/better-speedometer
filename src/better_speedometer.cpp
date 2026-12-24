// Better Speedometer: a Kerosene add-on. Animated speedometers drawn on the GPU in their own small window over the game,
// with your vehicle's real gear, engine speed, lights, fuel and boost. Twenty designs, for cars, bikes, trucks, bicycles,
// boats, planes and helicopters; every part of them can be moved, sized and switched off in the menu.
//
// Build with build.bat, then copy BetterSpeedometer.asi next to Kerosene.asi in the mods folder.
#define NOMINMAX
#include <windows.h>
#include <xinput.h>
#include "kerosene_addon.h"

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "natives.h"   // ViceHook SDK
#include "designs.h"
#include "gearbox.h"
#include "speedfx.h"
#include "vise.h"

namespace {

const char* const kUnits[] = {"MPH", "KM/H", "M/S", "KT"};
const float kPerMps[] = {2.2369363f, 3.6f, 1.f, 1.9438445f};
const char* const kDials[] = {"RPM when available", "Always speed"};
const char* const kSpeedSources[] = {"Ground Speed", "Wheel Speed"};
const char* const kColors[] = {"The Design's Own", "Pink", "Red", "Orange", "Gold", "Lime", "Cyan", "Blue", "Purple", "White"};
const unsigned kColorRgb[] = {0, 0xFF2D7A, 0xFF3B3B, 0xFF7A1A, 0xFFC531, 0x9BEA3A, 0x29D7FF, 0x4C7DFF, 0xB15CFF, 0xEDEDF2};
const char* const kHideKeys[] = {"Off", "F6", "F7", "F8", "F9", "F10", "F11", "Home", "End"};
const int kHideCodes[] = {0, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_HOME, VK_END};

const KeroseneApiV1* g_api = nullptr;
bool g_on = true, g_assists = true, g_sweep = true, g_shiftLights = true, g_perfectShift = true;
bool g_dayShadow = true, g_turnSignals = true, g_showFuel = true, g_showNos = true, g_nosBoost = true;
bool g_vehBanner = true, g_autoKnots = true;
bool g_launchTimer = true, g_perVehicleLooks = false;
bool g_parkFade = true, g_firstPersonHide = false, g_crashFlash = true, g_topFlicker = true, g_showWaypoint = true;
int g_units = 1;
int g_gforceStrength = 100;
int g_dial = 0, g_speedSource = 0, g_color = 0, g_opacity = 100, g_hideKey = 0;
bool g_started = false, g_failed = false;
double g_clock = 0, g_previewUntil = 0, g_previewFrom = 0;
int g_previewKind = 0;
double g_nextLogDrain = 0, g_nextVehicleCheck = 0;
speedfx::State g_last;

// Per-vehicle live telemetry trackers (reset on car change)
Entity g_car{};
Vector3 g_prevLocalVel{};
bool g_hasPrevVel = false;
float g_latG = 0, g_lonG = 0;
float g_prevEngHealth = 1.0f;
bool g_hasPrevEng = false;
double g_crashConfirmAt = 0;
float g_pendingDamage = 0.f;
float g_gearDamage = 0.f;
float g_fuel = 1.0f;
bool g_hasFuel = false;
float g_nos = 1.0f;
float g_cachedTopMps = 70.f;
float g_cachedHealth = 1.0f;
uint64_t g_modelKey = 0;
bool g_modelIsElectric = false;
bool g_modelIsBicycle = false;
bool g_modelIsAirOrSea = false;
bool g_modelIsAircraft = false;
bool g_modelIsHelicopter = false;
int g_modelKind = 0;                       // what it is, for the design: see designs::Kind
std::string g_modelTitle;
double g_titleUntil = 0;
// 0-100 km/h (0-60 mph) launch timer state
int g_launchState = 0; // 0: idle, 1: armed at standstill, 2: timing
double g_launchStart = 0, g_launchResultUntil = 0;
float g_launchLastSec = 0;
bool g_launchWasMph = false;
// Aircraft attitude & altitude telemetry
float g_altMeters = 0.f, g_vsMps = 0.f;
float g_pitchDeg = 0.f, g_rollDeg = 0.f, g_headingDeg = 0.f;
float g_driftX = 0.f, g_driftY = 0.f;
double g_nextFlightCheck = 0;
// Lamps, first person, waypoint, bike lean, trip
struct Lamps { bool beam = false, locked = false, hood = false, trunk = false; } g_lampState;
bool g_firstPerson = false, g_hiddenByKey = false, g_hideKeyDown = false;
bool g_waypoint = false;
Vector3 g_waypointAt{};
float g_leanLeft = 0, g_leanRight = 0, g_grade = 0;
double g_tripMetres = 0, g_tripSeconds = 0, g_fuelFromMetres = 0, g_rangeMetres = 0;
float g_fuelFrom = -1, g_bestSpeed = 0;
double g_hazardUntil = 0;
bool g_moveAside = true;
int g_aside = 0;
double g_asideUntil = 0, g_nextAsideCheck = 0;
double g_topSince = 0, g_parkedSince = 0, g_nextLampCheck = 0, g_nextWaypointCheck = 0;
int g_crashes = 0;
bool g_offroad = false;
bool g_blinkL = false, g_blinkR = false;
float g_daylight = 0.5f;
double g_nextRoadCheck = 0, g_nextClockCheck = 0, g_nextFuelCheck = 0, g_nextHealthCheck = 0, g_nextBlinkCheck = 0;
double g_nextPadRetry = 0;

// Exact VC native from Kerosene fuel.cpp / VISE: _GET_VEHICLE_PETROL_CAPACITY_AND_LEVEL
constexpr uint64_t kReadFuelNative = 0x9D3825FF88C2ACF0ull;
// Exact VC 1.0.2.1 light-group state query native & indicator hashes (verified in VISE vehicle-paints-cosmetics-1.0.2.1.md)
constexpr uint64_t kGetLightsStateNative = 0x67AB7A0838693A63ull;
constexpr uint32_t kLightIndicatorLeft   = 0xE91D4563u;
constexpr uint32_t kLightIndicatorRight  = 0xF9C8D7FCu;
constexpr uint32_t kLightFullbeam        = 0xE3A0BAC9u;

// Exact VC 1.0.2.1 model key: low 64 bits of MurmurHash3_x64_128 (seed 0) of lower-case model name (matches Kerosene util.cpp)
static inline uint64_t rotl64(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
static inline uint64_t fmix64(uint64_t k) {
    k ^= k >> 33; k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33; return k;
}
uint64_t modelKey64(const std::string& name) {
    std::string s;
    s.reserve(name.size());
    for (unsigned char c : name) s.push_back(char(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c));
    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size(), nblocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ULL, c2 = 0x4cf5ad432745937fULL;
    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1, k2;
        std::memcpy(&k1, data + i * 16, 8);
        std::memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
    case 15: k2 ^= uint64_t(tail[14]) << 48; [[fallthrough]];
    case 14: k2 ^= uint64_t(tail[13]) << 40; [[fallthrough]];
    case 13: k2 ^= uint64_t(tail[12]) << 32; [[fallthrough]];
    case 12: k2 ^= uint64_t(tail[11]) << 24; [[fallthrough]];
    case 11: k2 ^= uint64_t(tail[10]) << 16; [[fallthrough]];
    case 10: k2 ^= uint64_t(tail[9]) << 8; [[fallthrough]];
    case 9:  k2 ^= uint64_t(tail[8]); k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2; [[fallthrough]];
    case 8:  k1 ^= uint64_t(tail[7]) << 56; [[fallthrough]];
    case 7:  k1 ^= uint64_t(tail[6]) << 48; [[fallthrough]];
    case 6:  k1 ^= uint64_t(tail[5]) << 40; [[fallthrough]];
    case 5:  k1 ^= uint64_t(tail[4]) << 32; [[fallthrough]];
    case 4:  k1 ^= uint64_t(tail[3]) << 24; [[fallthrough]];
    case 3:  k1 ^= uint64_t(tail[2]) << 16; [[fallthrough]];
    case 2:  k1 ^= uint64_t(tail[1]) << 8; [[fallthrough]];
    case 1:  k1 ^= uint64_t(tail[0]); k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1; break;
    default: break;
    }
    h1 ^= len; h2 ^= len; h1 += h2; h2 += h1;
    h1 = fmix64(h1); h2 = fmix64(h2); h1 += h2;
    return h1;
}

struct VehicleIndexEntry {
    std::string title;
    bool isElectric = false;
    bool isBicycle = false;
    bool isAirOrSea = false;
    bool isAircraft = false;
    bool isHelicopter = false;
    int kind = 0;
};
std::unordered_map<uint64_t, VehicleIndexEntry> g_vehIndex;
std::unordered_map<uint64_t, std::string> g_savedLooks;   // model key -> design
std::unordered_set<uint64_t> g_evKeys, g_bikeKeys;
std::wstring g_keroseneDir;
bool g_indexLoaded = false;

void savePerVehicleLooks() {
    if (g_keroseneDir.empty()) return;
    std::ofstream out(g_keroseneDir + L"better_speedometer_cars.ini", std::ios::trunc);
    if (!out.is_open()) return;
    out << "# Better Speedometer: the design of each vehicle (model key=design)\n";
    for (const auto& kv : g_savedLooks) {
        char buf[24];
        snprintf(buf, sizeof buf, "0x%016llX", static_cast<unsigned long long>(kv.first));
        out << buf << '=' << kv.second << '\n';
    }
}

void loadVehicleIndex() {
    if (g_indexLoaded) return;
    g_indexLoaded = true;
    static const char* const kEvNames[] = {
        "neon", "raiden", "vivanite", "caddy", "caddy2", "caddy3", "airtug", "eboost", "mobilityscooter", "lectro",
        "cyclone", "cyclone2", "voltic", "voltic2", "surge", "dilettante", "dilettante2", "khamelion", "tezeract",
        "imorgon", "virtue", "omnisegt", "iwagen", "powersurge", "buffalo5", "coureur", "pipistrello", "envisage", "rcbandito"
    };
    static const char* const kBikeNames[] = {"bmx", "cruiser", "scorcher", "tribike", "wheelchair", "fixter"};
    for (const char* n : kEvNames) g_evKeys.insert(modelKey64(n));
    for (const char* n : kBikeNames) g_bikeKeys.insert(modelKey64(n));

    // Locate <mods>\Kerosene\ next to this ASI
    HMODULE selfMod = nullptr;
    wchar_t modPath[MAX_PATH]{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&loadVehicleIndex), &selfMod) ||
        !GetModuleFileNameW(selfMod, modPath, MAX_PATH)) return;
    std::wstring dir(modPath);
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return;
    dir.resize(slash + 1);
    g_keroseneDir = dir + L"Kerosene\\";

    // Load per-vehicle saved looks if present
    {
        std::ifstream lf(g_keroseneDir + L"better_speedometer_cars.ini");
        std::string l;
        while (std::getline(lf, l)) {
            if (l.empty() || l[0] == '#') continue;
            const size_t eq = l.find('=');
            if (eq == std::string::npos) continue;
            try {
                const uint64_t k = std::stoull(l.substr(0, eq), nullptr, 16);
                std::string id = l.substr(eq + 1);
                while (!id.empty() && (id.back() == '\r' || id.back() == ' ')) id.pop_back();
                int st = 0, th = 0, ac = 0;
                if (std::sscanf(id.c_str(), "%d,%d,%d", &st, &th, &ac) == 3)   // 1.0: style, theme, accent
                    id = std::string(st ? "D" : "A") + std::to_string(std::clamp(th, 0, 4) + 1);
                if (!id.empty()) g_savedLooks[k] = id;
            } catch (...) {}
        }
    }

    std::ifstream f(g_keroseneDir + L"vehicles.txt");
    if (!f.is_open()) return;

    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        // Format: category|model|[optional 0xHEX]|[title=...;name=...]
        const size_t p1 = line.find('|');
        if (p1 == std::string::npos) continue;
        const size_t p2 = line.find('|', p1 + 1);
        const std::string cat = line.substr(0, p1);
        const std::string model = p2 == std::string::npos ? line.substr(p1 + 1) : line.substr(p1 + 1, p2 - p1 - 1);
        if (model.empty()) continue;
        uint64_t key = modelKey64(model);
        std::string meta;
        if (p2 != std::string::npos) {
            const size_t p3 = line.find('|', p2 + 1);
            const std::string hexStr = p3 == std::string::npos ? line.substr(p2 + 1) : line.substr(p2 + 1, p3 - p2 - 1);
            if (hexStr.size() > 2 && hexStr[0] == '0' && (hexStr[1] == 'x' || hexStr[1] == 'X')) {
                try { key = std::stoull(hexStr, nullptr, 16); } catch (...) {}
            }
            if (p3 != std::string::npos) meta = line.substr(p3 + 1);
        }
        std::string title = model;
        auto pullField = [&](const char* prefix) {
            const size_t pos = meta.find(prefix);
            if (pos == std::string::npos) return false;
            const size_t start = pos + std::strlen(prefix);
            const size_t end = meta.find(';', start);
            const std::string v = meta.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!v.empty()) { title = v; return true; }
            return false;
        };
        if (!pullField("name=")) pullField("title=");

        VehicleIndexEntry e;
        e.title = title;
        e.isElectric = g_evKeys.count(key) != 0 || g_evKeys.count(modelKey64(model)) != 0;
        e.isBicycle = g_bikeKeys.count(key) != 0 || g_bikeKeys.count(modelKey64(model)) != 0;
        // The list keeps police and military ones apart from the rest of their kind.
        auto named = [&](std::initializer_list<const char*> all) { return std::any_of(all.begin(), all.end(), [&](const char* n) { return model == n; }); };
        e.isHelicopter = cat == "Helicopters" || named({"buzzard", "cargobob", "polmav", "valkyrie"});
        e.isAircraft = e.isHelicopter || cat == "Planes" || model == "lazer";
        const bool boat = cat == "Boats" || named({"coastguard", "dinghy", "lurepredator", "rhode"});
        e.isAirOrSea = e.isAircraft || boat;
        const bool cart = model == "caddy" || model == "caddy2" || model == "airtug" || model == "golfcarthotrod" || model == "forklift";
        e.kind = e.isHelicopter ? designs::Heli : e.isAircraft ? designs::Plane : boat ? designs::Boat : e.isBicycle ? designs::Bicycle
            : cat == "Motorcycles & Bicycles" && model != "mobilityscooter" ? designs::Bike : (cat == "Industrial & Utility" && !cart) || named({"airbus", "bus2", "coach", "rentalbus", "firetruk2"}) ? designs::Truck : designs::Car;
        g_vehIndex.emplace(key, std::move(e));
    }
}

bool readVehicleFuelRaw(Entity car, float* cap, float* lvl) {
    __try {
        vh::invoke<void>(kReadFuelNative, car, cap, lvl);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool readVehicleFuel(Entity car, float& outFill) {
    alignas(16) float cap[4] = {}, lvl[4] = {};
    if (!readVehicleFuelRaw(car, cap, lvl)) return false;
    if (!std::isfinite(cap[0]) || !std::isfinite(lvl[0]) || cap[0] <= 0.f || lvl[0] < 0.f || lvl[0] > cap[0] * 1.01f) {
        return false;
    }
    outFill = std::clamp(lvl[0] / cap[0], 0.f, 1.f);
    return true;
}
// The game's angles are radians: pitch up, roll right, heading counter-clockwise from north. Out come degrees, with the
// heading clockwise (0 north, 90 east).
bool readAircraftAttitude(Entity car, float& outPitch, float& outRoll, float& outHeading) {
    constexpr float kDeg = 57.2957795f;
    __try {
        const Vector3 rot = ENTITY::GET_ENTITY_ROTATION(car, 2);
        const float hdg = ENTITY::GET_ENTITY_HEADING(car);
        if (std::isfinite(rot.x)) outPitch = std::clamp(rot.x * kDeg, -89.f, 89.f);
        if (std::isfinite(rot.y)) outRoll = std::remainder(rot.y * kDeg, 360.f);
        if (std::isfinite(hdg)) {
            const float cw = std::remainder(-hdg * kDeg, 360.f);
            outHeading = cw < 0 ? cw + 360.f : cw;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool readVehicleLamps(Entity car, Lamps& out) {
    __try {
        Lamps now;
        now.beam = vh::invoke<BOOL>(kGetLightsStateNative, car, kLightFullbeam) != 0;
        now.locked = VEHICLE::GET_VEHICLE_DOOR_LOCK_STATUS(car) >= 2;
        now.hood = vh::invoke<float>(0x098A5D55219FEBD4ull, car, 4) > .05f;    // how far a door is open: 4 hood, 5 trunk
        now.trunk = vh::invoke<float>(0x098A5D55219FEBD4ull, car, 5) > .05f;
        out = now;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool readFirstPerson() {   // also while a car's phone is held up to the camera
    __try { return CAM::IS_FIRST_PERSON_CAMERA_ACTIVE(TRUE, TRUE, TRUE) != 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool readWaypoint(Vector3& at) {
    __try {
        if (!HUD::IS_WAYPOINT_ACTIVE()) return false;
        at = MAP::_GET_WAYPOINT_COORDS();
        return std::isfinite(at.x) && std::isfinite(at.y);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Whether the game shows a phone call's card, or the phone itself, in the lower right corner.
bool readTalking(Entity me, Entity car) {
    __try {
        // Someone to talk to in the car: then only talking on the phone counts.
        bool company = false;
        for (int seat = -1; seat < 4 && !company; ++seat) { const Entity p = VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, seat); company = p.valid() && std::memcmp(&p, &me, sizeof p) != 0; }
        const bool talking = vh::invoke<BOOL>(0xEE263907AB4E780Eull, me, FALSE) || vh::invoke<BOOL>(0xEE263907AB4E780Eull, me, TRUE);
        return talking && (!company || PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#ifdef UI_PROBE
// A test build only: writes down what the game says of its prompts, calls and the phone, whenever that changes.
void logInfo(const std::string& t);
constexpr int kProbeHandles = 512;
bool readPrompt(int handle, bool& valid, bool& enabled) {
    __try {
        valid = vh::invoke<BOOL>(0x22EA7656CB8B9604ull, handle) != 0;
        enabled = valid && vh::invoke<BOOL>(0x4A7480D7F2FF1220ull, handle) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool readTalk(Entity me, bool& any, bool& own, bool& phoneTask) {
    __try {
        any = vh::invoke<BOOL>(0xEE263907AB4E780Eull, me, FALSE) != 0;
        own = vh::invoke<BOOL>(0xEE263907AB4E780Eull, me, TRUE) != 0;
        phoneTask = PED::IS_PED_RUNNING_MOBILE_PHONE_TASK(me, FALSE) != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void probe() {
    static double next = 0;
    static std::string before;
    static int lines = 0;
    static bool off = false;
    if (off || g_clock < next || lines > 1500) return;
    next = g_clock + .25;
    static double nextAngles = 0;
    if (g_last.show && g_clock >= nextAngles) {
        nextAngles = g_clock + 3;
        char line[160];
        snprintf(line, sizeof line, "angles: pitch %.0f roll %.0f heading %.0f slope %.0f waypoint %d turn %.0f distance %.0f", g_last.pitch, g_last.roll, g_last.heading, g_last.grade, int(g_last.waypoint), g_last.waypointTurn, g_last.waypointDist);
        logInfo(line);
    }
    std::string now;
    int count = 0;
    for (int h = 0; h < kProbeHandles; ++h) {
        bool valid = false, enabled = false;
        if (!readPrompt(h, valid, enabled)) { off = true; logInfo("ui probe: reading a prompt failed, stopped"); return; }
        if (valid && ++count <= 40) now += " " + std::to_string(h) + (enabled ? "+" : "-");
    }
    bool any = false, own = false, phoneTask = false;
    readTalk(PLAYER::PLAYER_PED_ID(), any, own, phoneTask);
    bool connected = false;
    const int callUp = vise::callScreen(connected);
    using OpenFn = BOOL (*)();
    static const OpenFn open = [] { HMODULE hook = GetModuleHandleW(L"ViceHook.dll"); return hook ? reinterpret_cast<OpenFn>(GetProcAddress(hook, "phoneScreenOpen")) : nullptr; }();
    now = "talk=" + std::to_string(any) + std::to_string(own) + " phoneTask=" + std::to_string(phoneTask) + " phoneOpen=" + (open ? std::to_string(open() != FALSE) : "?") + " callScreen=" + std::to_string(callUp) + (connected ? "c" : "") + " firstPerson=" + std::to_string(readFirstPerson()) + " inCar=" + std::to_string(g_last.show) + " prompts(" + std::to_string(count) + "):" + now;
    if (now == before) return;
    before = now;
    ++lines;
    logInfo("ui probe: " + now);
}
#endif

constexpr int kHideForPhone = 100;                          // no way around it: gone while it lasts
int readAside(Entity me, Entity car) {
    // ViceHook's own answers, from the copy that runs this add-on; older ones can't tell of a call.
    struct Call { int state; int rest[12]; };
    using CallFn = int (*)(Call*);
    using OpenFn = BOOL (*)();
    static CallFn call = nullptr;
    static OpenFn open = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        if (HMODULE hook = GetModuleHandleW(L"ViceHook.dll")) { call = reinterpret_cast<CallFn>(GetProcAddress(hook, "phoneCall")); open = reinterpret_cast<OpenFn>(GetProcAddress(hook, "phoneScreenOpen")); }
    }
    const bool phone = open && open();
    if (phone && readFirstPerson()) return kHideForPhone;    // the phone fills the middle of the screen there
    Call now{};
    bool connected = false;
    int told = call ? call(&now) : -1;
    if (told <= 0) told = std::max(told, vise::callScreen(connected));
    if (told > 0 || (told < 0 && readTalking(me, car))) return speedfx::ForCall;
    return phone ? speedfx::ForPhone : speedfx::Stay;
}

bool readVehicleIndicators(Entity car, bool& outLeft, bool& outRight) {
    __try {
        const BOOL lState = vh::invoke<BOOL>(kGetLightsStateNative, car, kLightIndicatorLeft);
        const BOOL rState = vh::invoke<BOOL>(kGetLightsStateNative, car, kLightIndicatorRight);
        outLeft = lState != 0;
        outRight = rState != 0;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void maybePreview(double seconds) {
    if (g_clock <= 0.5 || (g_last.show && g_clock >= g_previewUntil)) return;   // in a vehicle the real thing is on screen
    if (g_clock >= g_previewUntil) g_previewFrom = g_clock;
    g_previewUntil = std::max(g_previewUntil, g_clock + seconds);
}

bool gameHasFocus() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

bool readPad(XINPUT_GAMEPAD& out) {
    if (g_clock < g_nextPadRetry) return false;
    using Fn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static Fn fn = []() -> Fn {
        HMODULE m = LoadLibraryW(L"xinput1_4.dll");
        if (!m) m = LoadLibraryW(L"xinput9_1_0.dll");
        return m ? reinterpret_cast<Fn>(GetProcAddress(m, "XInputGetState")) : nullptr;
    }();
    if (!fn) { g_nextPadRetry = g_clock + 60.0; return false; }
    XINPUT_STATE st{};
    if (fn(0, &st) != ERROR_SUCCESS) {
        // Back off for 2s when no controller is connected so XInput doesn't stall the game tick!
        g_nextPadRetry = g_clock + 2.0;
        return false;
    }
    out = st.Gamepad;
    return true;
}

void logInfo(const std::string& t) {
    if (!g_api || !g_api->log || t.empty()) return;
    size_t from = 0;
    while (from <= t.size()) {
        const size_t nl = t.find('\n', from);
        const std::string line = t.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
        if (!line.empty()) g_api->log(g_api->context, KEROSENE_LOG_INFO, line.c_str());
        if (nl == std::string::npos) break;
        from = nl + 1;
    }
}

bool cleanMode() {
    return g_api && KEROSENE_API_HAS(g_api, get_state) && (g_api->get_state(g_api->context) & KEROSENE_STATE_CLEAN_MODE);
}

// The game's own class of a vehicle, 0 to 29; -1 when it can't be read.
int readVehicleClass(Entity car) {
    __try { const int c = vh::invoke<int>(0xB9A1D69F41F0839Eull, car); return c >= 0 && c < 30 ? c : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}
void resetVehicleState(Entity car) {
    g_car = car;
    g_hasPrevVel = false;
    g_latG = g_lonG = 0.f;
    g_prevEngHealth = 1.0f;
    g_hasPrevEng = false;
    g_crashConfirmAt = 0;
    g_pendingDamage = 0.f;
    g_gearDamage = 0.f;
    g_fuel = 1.0f;
    g_hasFuel = false;
    g_nos = 1.0f;
    g_cachedTopMps = 70.f;
    g_cachedHealth = 1.0f;
    g_modelKey = 0;
    g_modelIsElectric = false;
    g_modelIsBicycle = false;
    g_modelIsAirOrSea = false;
    g_modelIsAircraft = false;
    g_modelIsHelicopter = false;
    g_modelKind = designs::Car;
    g_modelTitle.clear();
    g_titleUntil = 0;
    g_launchState = 0;
    g_launchStart = 0;
    g_launchResultUntil = 0;
    g_launchLastSec = 0;
    g_altMeters = 0.f; g_vsMps = 0.f;
    g_pitchDeg = 0.f; g_rollDeg = 0.f; g_headingDeg = 0.f;
    g_driftX = g_driftY = 0.f;
    g_nextFlightCheck = 0;
    g_offroad = false;
    g_blinkL = g_blinkR = false;
    g_lampState = {};
    g_leanLeft = g_leanRight = g_grade = 0;
    g_tripMetres = g_tripSeconds = g_fuelFromMetres = g_rangeMetres = 0;
    g_fuelFrom = -1;
    g_bestSpeed = 0;
    g_topSince = g_parkedSince = 0;
    g_nextLampCheck = 0;
    g_nextRoadCheck = 0;
    g_nextFuelCheck = 0;
    g_nextHealthCheck = 0;
    g_nextBlinkCheck = 0;
    if (car.valid()) {
        const float top = VEHICLE::GET_VEHICLE_ESTIMATED_MAX_SPEED(car);
        if (std::isfinite(top) && top > 5.f) g_cachedTopMps = top * 1.1f;
        // The SDK's GET_ENTITY_MODEL returns a 32-bit Hash; model keys here are 64-bit, so read the whole value.
        g_modelKey = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car);
        auto it = g_vehIndex.find(g_modelKey);
        if (it != g_vehIndex.end()) {
            g_modelTitle = it->second.title;
            g_modelIsElectric = it->second.isElectric;
            g_modelIsBicycle = it->second.isBicycle;
            g_modelIsAirOrSea = it->second.isAirOrSea;
            g_modelIsAircraft = it->second.isAircraft;
            g_modelIsHelicopter = it->second.isHelicopter;
            g_modelKind = it->second.kind;
        } else {
            g_modelIsElectric = g_evKeys.count(g_modelKey) != 0;
            g_modelIsBicycle = g_bikeKeys.count(g_modelKey) != 0;
            if (g_modelIsBicycle) g_modelKind = designs::Bicycle;
        }
        // The game knows best what flies and what floats. Its other classes only fill in for vehicles the list doesn't have.
        const int kind = readVehicleClass(car);
        const bool listed = it != g_vehIndex.end();
        if (kind == 14 || kind == 15 || kind == 16) {
            g_modelIsHelicopter = kind == 15;
            g_modelIsAircraft = kind != 14;
            g_modelIsAirOrSea = true;
            g_modelIsBicycle = false;
            g_modelKind = kind == 15 ? designs::Heli : kind == 16 ? designs::Plane : designs::Boat;
        } else if (!listed && !g_modelIsBicycle) {
            if (kind == 13) { g_modelIsBicycle = true; g_modelKind = designs::Bicycle; }
            else if (kind == 8) g_modelKind = designs::Bike;
            else if (kind == 10 || kind == 20) g_modelKind = designs::Truck;
        }
        static const char* const kNames[] = {"car", "motorcycle", "truck", "bicycle", "boat", "plane", "helicopter"};
        logInfo("better speedometer: " + (g_modelTitle.empty() ? std::string("this vehicle") : g_modelTitle) + " counts as a " + kNames[std::clamp(g_modelKind, 0, 6)] + " (the game's class " + std::to_string(kind) + (listed ? ")" : ", not in vehicles.txt)"));
        if (g_vehBanner && !g_modelTitle.empty()) g_titleUntil = g_clock + 3.2;
    }
}

// A made-up drive for Preview: launch through four gears with shifts, N2O burst, and G-force sway.
void previewValues(speedfx::State& s, double t, int kind) {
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
    s.nosActive = t > 1.8 && t < 3.6;
    s.nos = float(std::clamp(1.0 - std::max(0.0, t - 1.8) * 0.25, 0.25, 1.0));
    s.fuel = 0.78f;
    s.skid = t < 1.1;
    s.highBeam = true;
    s.throttle = t < 4.6 ? 1.f : 0.f; s.brake = t < 4.6 ? 0.f : 1.f;
    s.range = 450; s.trip = 4.2f; s.average = 62; s.best = s.speed;
    s.waypoint = g_showWaypoint; s.waypointTurn = float(std::sin(t) * 60); s.waypointDist = float(900 - t * 60);
    s.abs = t > 4.4;
    s.latG = float(std::sin(t * 2.0) * 0.65);
    s.lonG = t < 4.0 ? 0.65f : -0.7f;
    if (kind == designs::Bike) { s.roll = float(std::sin(t * 1.3) * 42); s.leanLeft = -38; s.leanRight = 41; }
    if (kind == designs::Bicycle) { s.hasGear = s.hasRpm = s.showFuel = s.showNos = false; s.speed *= .15f; s.topSpeed *= .2f; }
    if (kind == designs::Truck) { s.speed *= .5f; s.topSpeed *= .5f; }
    s.grade = float(std::sin(t) * 6);
    if (kind == designs::Boat || kind == designs::Plane || kind == designs::Heli) {
        s.hasGear = s.showNos = s.lamps = false;
        s.units = 3; s.speed = float(std::min(t, 4.6) * (kind == designs::Boat ? 10 : 32)); s.topSpeed = kind == designs::Boat ? 60.f : 200.f;
        s.pitch = float(std::sin(t) * 8); s.roll = float(std::sin(t * .8) * (kind == designs::Boat ? 7 : 22)); s.heading = float(40 + t * 6); s.altitude = float(400 + t * 22); s.climb = 22;
    }
}

void KEROSENE_CALL onTick(void*, double dt) {
    g_clock += dt;
    if (g_clock >= g_nextLogDrain) {
        g_nextLogDrain = g_clock + .25;
        for (auto& line : speedfx::takeLog()) logInfo(line);
        logInfo(gearbox::takeLog());
    }
    designs::tick();
#ifdef UI_PROBE
    probe();
#endif
    if (!g_on || g_failed) {
        if (g_last.show) {
            g_last.show = false;
            speedfx::update(g_last);
            gearbox::update(nullptr, 0);
            g_hasPrevVel = false;
        }
        return;
    }
    if (g_started && !speedfx::running()) { g_failed = true; return; }
    const bool preview = g_clock < g_previewUntil;
    // Keep in-vehicle telemetry on the game tick. Search for entry at 10 Hz while hidden.
    if (!preview && !g_last.show && g_clock < g_nextVehicleCheck) return;

    speedfx::State s;
    s.units = g_units;
    s.sweep = g_sweep; s.shiftLights = g_shiftLights; s.perfectShift = g_perfectShift;
    s.sway = g_gforceStrength / 100.f;
    s.daylight = g_dayShadow && g_daylight > .6f;
    s.showFuel = g_showFuel; s.showNos = g_showNos; s.lamps = g_assists;
    s.accent = kColorRgb[g_color]; s.opacity = g_opacity / 100.f;

    // The hide key, for photos and videos
    if (const int key = kHideCodes[g_hideKey]) {
        const bool down = (GetAsyncKeyState(key) & 0x8000) != 0 && gameHasFocus();
        if (down && !g_hideKeyDown) g_hiddenByKey = !g_hiddenByKey;
        g_hideKeyDown = down;
    } else g_hiddenByKey = false;

    int kind = g_previewKind;
    std::string wanted;
    const Entity ped = preview ? Entity{} : PLAYER::PLAYER_PED_ID();
    const bool seated = !preview && PED::IS_PED_SITTING_IN_ANY_VEHICLE(ped);

    if (preview) {
        s.show = true;
        previewValues(s, std::fmod(std::max(0.0, g_clock - g_previewFrom), 6.0), kind);
    } else if (seated && !cleanMode() && !CAM::IS_SCREEN_FADED_OUT() && !STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS()) {
        const Entity car = PED::GET_VEHICLE_PED_IS_USING(ped, FALSE);
        if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) {
            if (std::memcmp(&car, &g_car, sizeof(Entity)) != 0) resetVehicleState(car);
            const float groundMps = ENTITY::GET_ENTITY_SPEED(car);
            const float safeGround = std::isfinite(groundMps) && groundMps > 0 && groundMps < 500 ? groundMps : 0.f;
            s.show = true;
            const int effUnits = (g_autoKnots && g_modelIsAirOrSea) ? 3 : g_units;
            s.units = effUnits;
            kind = g_modelKind;
            if (g_perVehicleLooks && g_modelKey) {
                const auto own = g_savedLooks.find(g_modelKey);
                if (own != g_savedLooks.end()) wanted = own->second;
            }
            s.topSpeed = g_cachedTopMps * kPerMps[effUnits];

            // Vehicle entry title banner (slides in, holds, fades out over 0.75s)
            if (g_vehBanner && !g_modelTitle.empty() && g_clock < g_titleUntil) {
                const double rem = g_titleUntil - g_clock;
                s.vehicleNameAlpha = float(std::clamp(rem / 0.75, 0.0, 1.0));
                snprintf(s.vehicleName, sizeof s.vehicleName, "%s", g_modelTitle.c_str());
            }

            // Which way it points, for every vehicle: a plane's attitude, a bike's lean, a boat's rocking, the road's slope
            const float fdt = float(std::clamp(dt, 0.001, 0.1));
            if (g_clock >= g_nextFlightCheck) {
                g_nextFlightCheck = g_clock + 0.016;
                readAircraftAttitude(car, g_pitchDeg, g_rollDeg, g_headingDeg);
                if (g_modelIsAircraft) {
                    const Vector3 pos = ENTITY::GET_ENTITY_COORDS(car, TRUE);
                    const Vector3 wv = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, car, FALSE);
                    if (std::isfinite(pos.z)) g_altMeters = std::max(0.f, pos.z);
                    if (std::isfinite(wv.z)) g_vsMps = wv.z;
                }
                if (g_modelIsHelicopter) {
                    const Vector3 lv = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, car, TRUE);
                    if (std::isfinite(lv.x) && std::isfinite(lv.y)) { g_driftX = std::clamp(lv.x / 12.f, -1.f, 1.f); g_driftY = std::clamp(lv.y / 12.f, -1.f, 1.f); }
                }
            }
            s.feet = g_units == 0;
            s.altitude = s.feet ? g_altMeters * 3.28084f : g_altMeters;
            s.climb = s.feet ? g_vsMps * 3.28084f : g_vsMps;
            s.pitch = g_pitchDeg; s.roll = g_rollDeg; s.heading = g_headingDeg; s.driftX = g_driftX; s.driftY = g_driftY;
            const float slope = std::tan(std::clamp(g_pitchDeg, -35.f, 35.f) * 3.14159265f / 180) * 100;
            g_grade += (slope - g_grade) * std::min(1.f, fdt * 3);
            s.grade = g_grade;
            if (kind == designs::Bike && safeGround > 4 && std::abs(g_rollDeg) < 70) { g_leanLeft = std::min(g_leanLeft, g_rollDeg); g_leanRight = std::max(g_leanRight, g_rollDeg); }
            s.leanLeft = g_leanLeft; s.leanRight = g_leanRight;

            // Trip, average and the fuel's range, worked out from what's been driven since getting in
            const double perUnit = effUnits == 0 ? 1609.344 : 1000.0;
            g_tripMetres += safeGround * fdt;
            if (safeGround > .5f) g_tripSeconds += fdt;
            s.trip = float(g_tripMetres / perUnit);
            s.average = g_tripSeconds > 1 ? float(g_tripMetres / g_tripSeconds * kPerMps[effUnits]) : 0.f;
            s.range = float(g_rangeMetres / perUnit);
            g_bestSpeed = std::max(g_bestSpeed, safeGround);
            s.best = g_bestSpeed * kPerMps[effUnits];
            s.launch = g_launchLastSec;

            if (g_clock >= g_nextWaypointCheck) { g_nextWaypointCheck = g_clock + .25; g_waypoint = g_showWaypoint && readWaypoint(g_waypointAt); }
            if (g_waypoint) {
                const Vector3 pos = ENTITY::GET_ENTITY_COORDS(car, TRUE);
                const float dx = g_waypointAt.x - pos.x, dy = g_waypointAt.y - pos.y;
                s.waypoint = true;
                s.waypointDist = std::hypot(dx, dy);
                s.waypointTurn = std::remainder(std::atan2(dx, dy) * 57.29578f - g_headingDeg, 360.f);
            }

            if (g_moveAside && g_clock >= g_nextAsideCheck) {
                g_nextAsideCheck = g_clock + .1;
                const int now = readAside(ped, car);
                if (now != speedfx::Stay) {
                    if (now != g_aside) logInfo(now == speedfx::ForCall ? "better speedometer: moved up for a call" : now == speedfx::ForPhone ? "better speedometer: moved aside for the phone" : "better speedometer: hidden while the phone is up in first person");
                    g_aside = now;
                    g_asideUntil = g_clock + (now == speedfx::ForCall ? 3.5 : .3);   // a call's card stays a moment after it ends
                }
                else if (g_clock >= g_asideUntil) g_aside = speedfx::Stay;
            }
            s.aside = g_moveAside && g_aside != kHideForPhone ? g_aside : int(speedfx::Stay);

            // It gets out of the way: half gone when parked for a moment, gone in first person if you like
            if (safeGround > .8f) g_parkedSince = 0; else if (g_parkedSince == 0) g_parkedSince = g_clock;
            if (g_parkFade && g_parkedSince > 0 && g_clock - g_parkedSince > 4) s.dim = .45f;
            if (g_clock >= g_nextLampCheck) {
                g_nextLampCheck = g_clock + .15;
                if (g_assists && !g_modelIsAirOrSea && !g_modelIsBicycle && !readVehicleLamps(car, g_lampState)) g_lampState = {};
                g_firstPerson = g_firstPersonHide && readFirstPerson();
            }
            s.highBeam = g_lampState.beam; s.locked = g_lampState.locked; s.hood = g_lampState.hood; s.trunk = g_lampState.trunk;
            if (g_firstPerson || (g_moveAside && g_aside == kHideForPhone)) s.dim = 0;

            if (g_launchTimer && !g_modelIsAirOrSea && !g_modelIsBicycle) {
                const bool mphMode = (effUnits == 0);
                const float targetMps = mphMode ? 26.8224f : 27.7778f; // 60 mph or 100 km/h
                if (safeGround < 0.35f) {
                    g_launchState = 1; // armed
                } else if (g_launchState == 1 && safeGround >= 0.6f) {
                    g_launchState = 2; // timing!
                    g_launchStart = g_clock;
                    g_launchWasMph = mphMode;
                } else if (g_launchState == 2) {
                    const double elapsed = g_clock - g_launchStart;
                    if (elapsed > 20.0) {
                        g_launchState = 0;
                    } else if (safeGround >= targetMps) {
                        g_launchLastSec = float(elapsed);
                        g_launchResultUntil = g_clock + 4.5;
                        g_launchState = 0;
                    }
                }
                if (g_clock < g_launchResultUntil && g_launchLastSec > 0.f) {
                    const double rem = g_launchResultUntil - g_clock;
                    s.resultAlpha = float(std::clamp(rem / 0.75, 0.0, 1.0));
                    snprintf(s.result, sizeof s.result, "%s   %.2f s", g_launchWasMph ? "0-60" : "0-100", g_launchLastSec);
                }
            }

            const auto r = gearbox::update(&car, safeGround, g_modelKey);
            s.hasGear = r.found && !g_modelIsBicycle && !g_modelIsAirOrSea;
            s.gear = r.gear;
            s.electric = r.isElectric || g_modelIsElectric;
            s.hasRpm = r.hasRpm && g_dial == 0 && !g_modelIsBicycle;
            if (s.hasRpm) {
                s.rpm = r.rpm;
                s.idleRpm = r.idleRpm;
                s.limitRpm = r.limitRpm;
                s.redlineRpm = std::round(r.limitRpm * .9f / 250) * 250;
            }
            // Smart category filtering: hide car-only assist lamps on boats/planes/helicopters/bicycles
            if (g_modelIsAirOrSea || g_modelIsBicycle) s.lamps = false;

            // Ground Speed vs Wheel Speed (shows real wheelspin on launch/burnouts)
            const bool useWheel = g_speedSource == 1 && !g_modelIsAirOrSea && !g_modelIsBicycle && r.wheelSpeedMps >= 0.f && std::isfinite(r.wheelSpeedMps);
            const float dispMps = useWheel ? std::min(r.wheelSpeedMps, 500.f) : safeGround;
            s.speed = dispMps * kPerMps[effUnits];

            // Only sample inputs and velocity for features that use them on this vehicle.
            const bool showAssists = s.lamps;
            const bool boostFallback = g_nosBoost && !r.hasNativeNos && !r.hasKers && !g_modelIsBicycle;
            const bool needVelocity = showAssists || boostFallback || (!g_modelIsAircraft && s.sway > .01f);
            const Vector3 lv = needVelocity ? vh::invoke<Vector3>(0x95BE623A0D24F67Eull, car, TRUE) : Vector3{};
            const bool validVelocity = needVelocity && std::isfinite(lv.x) && std::isfinite(lv.y);
            if (g_hasPrevVel && validVelocity) {
                const float rawLatG = (lv.x - g_prevLocalVel.x) / (fdt * 9.81f);
                const float rawLonG = (lv.y - g_prevLocalVel.y) / (fdt * 9.81f);
                // Ignore teleport spikes
                if (std::abs(rawLatG) < 12.f && std::abs(rawLonG) < 12.f) {
                    const float smooth = std::min(1.f, fdt * 10.f);
                    g_latG += (std::clamp(rawLatG, -3.f, 3.f) - g_latG) * smooth;
                    g_lonG += (std::clamp(rawLonG, -3.f, 3.f) - g_lonG) * smooth;
                }
            }
            if (validVelocity) g_prevLocalVel = lv;
            else if (!needVelocity) g_latG = g_lonG = 0.f;
            g_hasPrevVel = validVelocity;
            if (g_modelIsAircraft) g_latG = g_lonG = 0.f;
            s.latG = g_latG;
            s.lonG = g_lonG;

            // Inputs for Handbrake (P), Brake (ABS), and N2O Boost (Left Shift / LB)
            const bool needThrottle = g_modelIsAirOrSea;
            const bool focused = (showAssists || boostFallback || needThrottle) && gameHasFocus();
            XINPUT_GAMEPAD pad{};
            const bool hasPad = focused && readPad(pad);
            const bool handbrakeKey = showAssists && focused && ((GetAsyncKeyState(VK_SPACE) & 0x8000) != 0 || (hasPad && (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0));
            const bool brakeKey = focused && ((GetAsyncKeyState('S') & 0x8000) != 0 || (hasPad && pad.bLeftTrigger > 35));
            const bool nosKey = focused && boostFallback && ((GetAsyncKeyState(VK_LSHIFT) & 0x8000) != 0 || (hasPad && (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0));

            s.throttle = focused ? std::max((GetAsyncKeyState('W') & 0x8000) != 0 ? 1.f : 0.f, hasPad ? pad.bRightTrigger / 255.f : 0.f) : 0.f;
            s.brake = brakeKey ? 1.f : 0.f;
            s.handbrake = handbrakeKey;
            s.abs = (brakeKey && lv.y > 1.5f) || g_lonG < -0.50f;
            const bool wheelSpin = r.wheelSpeedMps > safeGround * 1.18f && r.wheelSpeedMps > 4.5f;
            const bool sideSlip = std::abs(lv.x) > 2.2f && safeGround > 5.0f;
            s.skid = wheelSpin || sideSlip;

            // Adaptive day/night contrast from VC's in-game clock (~1 Hz)
            if (g_dayShadow && g_clock >= g_nextClockCheck) {
                g_nextClockCheck = g_clock + 1.0;
                const int hr = CLOCK::GET_CLOCK_HOURS();
                const int mn = CLOCK::GET_CLOCK_MINUTES();
                const float h = float(std::clamp(hr, 0, 23)) + float(std::clamp(mn, 0, 59)) / 60.f;
                // Smooth daylight curve: 0.0 at night (21:00..05:00), ramps 05:00..09:30 and 16:30..21:00, 1.0 midday
                if (h < 5.f || h >= 21.f) g_daylight = 0.f;
                else if (h < 9.5f) g_daylight = (h - 5.f) / 4.5f;
                else if (h <= 16.5f) g_daylight = 1.f;
                else g_daylight = (21.f - h) / 4.5f;
            }

            // Turn Signals — read-only sync with the car's REAL native indicator bulbs (D-pad / game / external mods)
            // Reads live indicator bulb state (C1C + 0x20: 0xE91D4563 left, 0xF9C8D7FC right) at 50 Hz.
            if (g_turnSignals && g_clock >= g_nextBlinkCheck) {
                g_nextBlinkCheck = g_clock + 0.02;
                bool realBlinkL = false, realBlinkR = false;
                if (readVehicleIndicators(car, realBlinkL, realBlinkR)) {
                    g_blinkL = realBlinkL;
                    g_blinkR = realBlinkR;
                } else {
                    g_blinkL = g_blinkR = false;
                }
            }
            s.blinkLeft = g_turnSignals && g_blinkL;
            s.blinkRight = g_turnSignals && g_blinkR;
            if (g_blinkL && g_blinkR) g_hazardUntil = g_clock + .9;   // both at once: the hazard lights
            s.hazard = g_clock < g_hazardUntil;

            // Off-road surface detection (~2.5 Hz, same native as VehicleAdditionals)
            if (showAssists && g_clock >= g_nextRoadCheck) {
                g_nextRoadCheck = g_clock + 0.40;
                const Vector3 pos = ENTITY::GET_ENTITY_COORDS(car, TRUE);
                g_offroad = !PATHFIND::IS_POINT_ON_ROAD(pos, car);
            }
            s.offroad = g_offroad;

            // Vehicle Health & Shattered Glass Cracks (10 Hz to avoid per-frame native overhead):
            // CRITICAL VC 1.0.2.1 fix: GET_VEHICLE_ENGINE_HEALTH & GET_VEHICLE_BODY_HEALTH return normalized [0.0..1.0],
            // NOT GTA V's 0..1000! (Verified in VISE vehicle-physics-controls-1.0.2.1.md).
            if (g_clock >= g_nextHealthCheck) {
                g_nextHealthCheck = g_clock + 0.10;
                const float rawEng = VEHICLE::GET_VEHICLE_ENGINE_HEALTH(car);
                const float rawBody = VEHICLE::GET_VEHICLE_BODY_HEALTH(car);
                auto normHealth = [](float v) -> float {
                    if (!std::isfinite(v)) return 1.f;
                    if (v <= 0.f) return 0.f;
                    return v > 1.5f ? std::clamp(v / 1000.f, 0.f, 1.f) : std::clamp(v, 0.f, 1.f);
                };
                // Vehicles without an engine part-group (e.g. bicycles) return 0.0f engine health while still driveable
                const bool noEnginePart = !r.hasRpm && rawEng <= 0.f && VEHICLE::IS_VEHICLE_DRIVEABLE(car, FALSE, FALSE);
                float health = noEnginePart ? 1.f : normHealth(rawEng);
                if (std::isfinite(rawBody)) health = std::min(health, normHealth(rawBody));
                g_cachedHealth = health;
            }
            const float health = g_cachedHealth;

            if (!g_hasPrevEng) {
                g_prevEngHealth = health;
                g_hasPrevEng = true;
            }
            if (health >= 0.95f || health > g_prevEngHealth + 0.08f) {
                g_gearDamage = 0.f;
                g_pendingDamage = 0.f;
                g_crashConfirmAt = 0;
            } else {
                // Progressive damage scaling: light cracks start below 94% health and build up to full spiderweb shatter by ~20%
                const float dmgFromHealth = health < 0.94f ? std::clamp((0.94f - health) / 0.74f, 0.f, 1.f) : 0.f;
                if (g_prevEngHealth - health > 0.05f && health < 0.94f) {
                    g_pendingDamage = std::max(dmgFromHealth, std::min(1.f, g_gearDamage + 0.30f));
                    g_crashConfirmAt = g_clock + 0.25;
                    if (g_crashFlash) ++g_crashes;
                }
                if (g_crashConfirmAt > 0 && g_clock >= g_crashConfirmAt) {
                    if (health < 0.94f) g_gearDamage = std::max(g_gearDamage, g_pendingDamage);
                    g_crashConfirmAt = 0;
                }
                // Continuously reflect sustained vehicle damage (safe against invincible mods which snap health back to 1.0)
                if (g_crashConfirmAt == 0 && dmgFromHealth > 0.08f) {
                    g_gearDamage = std::max(g_gearDamage, dmgFromHealth);
                }
            }
            g_prevEngHealth = health;
            s.health = health;
            s.checkEngine = health < .4f;
            s.damage = g_gearDamage;
            s.crashes = g_crashes;
            // Flat out: the number flickers for a moment when the car reaches its top speed
            const bool fast = !g_modelIsAirOrSea && safeGround > 15 && safeGround >= g_cachedTopMps / 1.1f * .985f;
            if (!fast) g_topSince = 0; else if (g_topSince == 0) g_topSince = g_clock;
            s.atTop = g_topFlicker && fast && g_clock - g_topSince < 2.5;

            // Real fuel level via Kerosene's exact VC native (_GET_VEHICLE_PETROL_CAPACITY_AND_LEVEL, 4 Hz)
            if (g_showFuel && !g_modelIsBicycle && g_clock >= g_nextFuelCheck) {
                g_nextFuelCheck = g_clock + 0.25;
                float fill = 0.f;
                g_hasFuel = readVehicleFuel(car, fill);
                if (g_hasFuel) {
                    g_fuel = fill;
                    // How far the rest will go, once enough has been used to tell
                    if (g_fuelFrom < 0 || fill > g_fuelFrom + .002f) { g_fuelFrom = fill; g_fuelFromMetres = g_tripMetres; }
                    const double used = g_fuelFrom - fill, driven = g_tripMetres - g_fuelFromMetres;
                    if (used > .01 && driven > 300) g_rangeMetres = std::min(driven / used * fill, 3e6);
                }
            }
            s.showFuel = g_showFuel && !g_modelIsBicycle && (g_hasFuel || s.electric);
            s.fuel = g_fuel;

            // Boost: uses REAL VC native nitrous tank (CVehicleECS_C12 +0xA4/+0xA8/+0xAC) when present,
            // the game's own KERS charge (+0xB0/+0xB4) when that part is fitted, otherwise the built-in boost when enabled.
            if (g_modelIsBicycle) {
                s.showNos = false;
            } else if (r.hasKers) {
                s.nos = r.kers;
                s.nosActive = r.kersActive;
                s.showNos = g_showNos;
                s.kers = true;
            } else if (r.hasNativeNos) {
                s.nos = r.nativeNos;
                s.nosActive = r.nativeNosActive;
                s.showNos = g_showNos;
            } else if (boostFallback) {
                if (nosKey && g_nos > 0.02f && lv.y > 0.5f && VEHICLE::IS_VEHICLE_ON_ALL_WHEELS(car)) {
                    s.nosActive = true;
                    g_nos = std::max(0.f, g_nos - fdt * 0.26f);
                    const Vector3 fwd = ENTITY::GET_ENTITY_FORWARD_VECTOR(car);
                    const Vector3 curV = vh::invoke<Vector3>(0x95BE623A0D24F67Eull, car, FALSE);
                    if (std::isfinite(fwd.x) && std::isfinite(curV.x) && safeGround < 115.f) {
                        const float add = 11.5f * fdt;
                        ENTITY::SET_ENTITY_VELOCITY(car, Vector3{curV.x + fwd.x * add, curV.y + fwd.y * add, curV.z + fwd.z * add});
                    }
                } else {
                    const float regen = r.isElectric && s.abs ? 0.22f : (sideSlip ? 0.14f : (safeGround > 12.f ? 0.065f : 0.03f));
                    g_nos = std::min(1.f, g_nos + regen * fdt);
                }
                s.nos = g_nos;
                s.showNos = g_showNos;
            } else {
                s.showNos = false;
            }
        }
    }
    if (!s.show) {
        g_nextVehicleCheck = g_clock + .1;
        if (g_last.show) {
            g_last.show = false;
            speedfx::update(g_last);
            gearbox::update(nullptr, 0);
            g_hasPrevVel = false;
        }
        return;
    }
    if (!g_started) {
        g_started = speedfx::start();
        if (!g_started) { g_failed = true; logInfo("better speedometer: the dial couldn't start"); return; }
    }
    if (g_hiddenByKey) s.dim = 0;
    designs::show(wanted.empty() ? designs::choice(kind) : wanted);
    g_last = s;
    speedfx::update(s);
}

void KEROSENE_CALL onOn(void*, int32_t v) { g_on = v != 0; }
template <bool* flag> void KEROSENE_CALL onToggle(void*, int32_t v) { *flag = v != 0; }
template <bool* flag> void KEROSENE_CALL onLook(void*, int32_t v) { *flag = v != 0; maybePreview(4); }
void KEROSENE_CALL onUnits(void*, int32_t v) { g_units = std::clamp(v, 0, 3); }
void KEROSENE_CALL onDial(void*, int32_t v) { g_dial = std::clamp(v, 0, 1); }
void KEROSENE_CALL onSpeedSource(void*, int32_t v) { g_speedSource = std::clamp(v, 0, 1); }
void KEROSENE_CALL onColor(void*, int32_t v) { g_color = std::clamp(v, 0, int(std::size(kColorRgb)) - 1); maybePreview(4); }
void KEROSENE_CALL onOpacity(void*, int32_t v) { g_opacity = std::clamp(v, 20, 100); maybePreview(3); }
void KEROSENE_CALL onGForceStrength(void*, int32_t v) { g_gforceStrength = std::clamp(v, 0, 250); maybePreview(4); }
void KEROSENE_CALL onHideKey(void*, int32_t v) { g_hideKey = std::clamp(v, 0, int(std::size(kHideCodes)) - 1); g_hiddenByKey = false; }
void KEROSENE_CALL onPreview(void*) { if (g_last.show && g_clock >= g_previewUntil) g_previewKind = g_modelKind; g_previewFrom = g_clock; g_previewUntil = g_clock + 6; }
void KEROSENE_CALL txtState(void*, char* out, uint32_t cap) {
    snprintf(out, cap, "%s", g_failed ? "the speedometer couldn't start (see ViceHook.log)" : gearbox::describe().c_str());
}
void KEROSENE_CALL onEffectsOff(void*, const KeroEventV1*) { g_previewUntil = 0; }

// Size and place as they were set in 1.0: Kerosene still has them in the add-on's values.ini.
designs::Before settingsBefore(const char* folder) {
    designs::Before b;
    if (!folder[0]) return b;
    std::ifstream in(std::filesystem::u8path(folder) / "values.ini");
    const std::pair<const char*, float*> known[] = {{"X", &b.x}, {"Y", &b.y}, {"Size", &b.size}, {"Dial / Bar Size", &b.dial}, {"Speed Size", &b.speed}, {"Gear Size", &b.gear}, {"Icons Size", &b.lamps}};
    std::string line;
    while (std::getline(in, line)) for (const auto& k : known) {
        const std::string key = std::string("Better Speedometer/") + k.first + "=";
        if (line.compare(0, key.size(), key) == 0) { const float v = std::strtof(line.c_str() + key.size(), nullptr); if (std::isfinite(v) && v >= 0 && v <= 200) *k.second = v; }
    }
    return b;
}

bool inVehicle() { return g_last.show && g_clock >= g_previewUntil && g_car.valid(); }
int kindNow() { return inVehicle() ? g_modelKind : -1; }
void previewKind(int kind) {
    if (kind >= 0) g_previewKind = kind;
    maybePreview(6);
}
bool keepForVehicle(const std::string& id) {
    if (!g_perVehicleLooks || !inVehicle() || !g_modelKey) return false;
    g_savedLooks[g_modelKey] = id;
    savePerVehicleLooks();
    return true;
}

}  // namespace

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 1;
    snprintf(out->id, sizeof out->id, "local.pranav.better-speedometer");
    snprintf(out->name, sizeof out->name, "Better Speedometer");
    snprintf(out->version, sizeof out->version, "1.1.0");
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->size < sizeof(KeroseneApiV1) || !KEROSENE_API_HAS(api, item_set_saved)) return KEROSENE_UNSUPPORTED_ABI;
    g_api = api;
    void* c = api->context;
    g_started = g_failed = false;
    g_clock = 0; g_previewUntil = 0;
    g_nextLogDrain = g_nextVehicleCheck = 0;
    g_last = {};
    g_nextClockCheck = 0; g_nextPadRetry = 0;
    g_nextWaypointCheck = 0; g_hazardUntil = 0;
    g_aside = 0; g_asideUntil = g_nextAsideCheck = 0;
    loadVehicleIndex();
    resetVehicleState(Entity{});
    char dir[1024]{};
    std::wstring folder;
    if (api->get_data_dir(c, dir, sizeof dir) >= 0 && dir[0]) folder = std::filesystem::u8path(dir).wstring() + L"designs\\";
    designs::load(folder, {previewKind, kindNow, keepForVehicle, logInfo}, settingsBefore(dir));
    api->register_tick(c, onTick, nullptr);
    if (KEROSENE_API_HAS(api, subscribe)) api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEffectsOff, nullptr);

    const KeroMenu page = api->menu_create(c, "Better Speedometer");
    auto toggle = [&](const char* label, const char* about, bool on, KeroToggleFn fn) { api->item_set_saved(c, api->add_toggle(c, page, label, about, on, fn, nullptr), 1); };
    toggle("Enabled", "Shows the speedometer whenever you're in a vehicle. Windowed or borderless mode: it's drawn in its own window over the game.", true, onOn);
    api->add_action(c, page, "Preview", "Shows it for a few seconds with a pretend drive, also on foot.", onPreview, nullptr);
    designs::addMenus(api, page);

    api->add_header(c, page, "Numbers and Colors");
    DWORD measure = 0;
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER, reinterpret_cast<LPWSTR>(&measure), 2);
    g_units = measure == 1 ? 0 : 1;
    api->item_set_saved(c, api->add_list(c, page, "Units", "Miles, kilometres per hour, metres per second, or knots.", kUnits, 4, g_units, onUnits, nullptr), 1);
    toggle("Auto Knots (Air/Sea)", "Shows the speed in knots in boats, planes and helicopters.", true, onToggle<&g_autoKnots>);
    api->item_set_saved(c, api->add_list(c, page, "Dial Shows", "RPM when available: the gauge follows the engine; the speed otherwise. Always speed: it follows your speed.", kDials, 2, 0, onDial, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Speed Source", "Ground Speed: how fast you really go. Wheel Speed: how fast the driven wheels turn, so wheelspin shows.", kSpeedSources, 2, 0, onSpeedSource, nullptr), 1);
    api->item_set_saved(c, api->add_list(c, page, "Highlight Color", "Replaces the design's own highlight.", kColors, uint32_t(std::size(kColors)), 0, onColor, nullptr), 1);
    api->item_set_saved(c, api->add_int(c, page, "Opacity", "How solid the speedometer is over the game.", 100, 20, 100, 5, "%d%%", onOpacity, nullptr), 1);
    toggle("Stronger Shadows by Day", "The dark shadows get deeper in daylight, so everything stays readable in the sun.", true, onToggle<&g_dayShadow>);

    api->add_header(c, page, "Getting Out of the Way");
    toggle("Move for Calls", "Moves up while a call is shown in the corner, and out of the way of the phone while it's open.", true, onToggle<&g_moveAside>);
    toggle("Fade When Parked", "Fades to half after standing still for a few seconds.", true, onToggle<&g_parkFade>);
    toggle("Hide in First Person", "The vehicle's own dashboard is enough there.", false, onToggle<&g_firstPersonHide>);
    api->item_set_saved(c, api->add_list(c, page, "Hide Key", "Press it to hide the speedometer for a photo, and again to bring it back.", kHideKeys, uint32_t(std::size(kHideKeys)), 0, onHideKey, nullptr), 1);

    api->add_header(c, page, "Motion");
    toggle("Ignition Sweep", "The gauge sweeps to the top and back when you get in.", true, onToggle<&g_sweep>);
    toggle("Shift Lights", "Lights that fill up towards the shift point, then blink faster and faster.", true, onLook<&g_shiftLights>);
    toggle("Perfect Shift Flash", "The gear flashes green when you shift up at the right moment.", true, onLook<&g_perfectShift>);
    toggle("Crash Flash", "Everything turns red for a moment after a hard hit.", true, onToggle<&g_crashFlash>);
    toggle("Top Speed Flicker", "The speed flickers for a moment when you reach the vehicle's top speed.", true, onToggle<&g_topFlicker>);
    api->item_set_saved(c, api->add_int(c, page, "G-Force Strength", "How much it sways when you speed up, brake and corner (0% = off).", 100, 0, 250, 10, "%d%%", onGForceStrength, nullptr), 1);

    api->add_header(c, page, "Details");
    toggle("Waypoint", "An arrow towards your waypoint and how far it is, on designs with a waypoint part.", true, onToggle<&g_showWaypoint>);
    toggle("Turn Signals", "Arrows that follow the vehicle's own turn signals and hazard lights.", true, onToggle<&g_turnSignals>);
    toggle("Assist Labels", "The dashboard lamps: handbrake, brakes, sliding, high beams, hazard lights, engine and more.", true, onToggle<&g_assists>);
    toggle("Fuel / EV Gauge", "The fuel bar, or the battery in electric cars.", true, onLook<&g_showFuel>);
    toggle("N2O / ERS Gauge", "The nitrous bar, or the KERS charge in cars with KERS Boost.", true, onLook<&g_showNos>);
    toggle("N2O Boost (L-Shift / LB)", "Hold Left Shift or LB while driving to fire N2O boost; recharges while driving. Cars with real nitrous or KERS use the game's own.", true, onToggle<&g_nosBoost>);
    toggle("Vehicle Name Banner", "Shows the vehicle's name for a moment when you get in.", true, onToggle<&g_vehBanner>);
    toggle("Launch Timer (0-100 / 0-60)", "Times your sprint from a standstill to 100 km/h (or 60 mph).", true, onToggle<&g_launchTimer>);
    toggle("Per-Vehicle Look", "A design you pick while driving is remembered for that one vehicle.", false, onToggle<&g_perVehicleLooks>);
    api->add_info(c, page, "Reading", "What the speedometer gets from your vehicle right now.", txtState, nullptr);
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    designs::close();
    gearbox::detach();
    speedfx::stop();
    g_api = nullptr;
}
}
