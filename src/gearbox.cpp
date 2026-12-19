// The player's gearbox. See gearbox.h.
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>
#include "main.h"      // ViceHook: getGameBase, getGameVersion
#include "MinHook.h"
#include "gearbox.h"

namespace gearbox {
namespace {

constexpr uint32_t kBuild = 1794606036;          // 1.0.2.1
constexpr uintptr_t kUpdate = 0x5199c60;          // the gearbox update
constexpr uintptr_t kResolveEntity = 0x350170;    // script handle -> vehicle object (also used by ViceWave)
constexpr uintptr_t kLock = 0xaad44e0, kLockEnter = 0x4b40, kLockLeave = 0x4d9dab0;   // the game's entity lock
constexpr float kRadToRpm = 9.5492966f;

uintptr_t g_base = 0;
bool g_supported = false, g_checked = false;

template <class T> bool rd(uintptr_t a, T& out) {
    SIZE_T n = 0;
    return a > 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(a), &out, sizeof out, &n) && n == sizeof out;
}
bool rdBytes(uintptr_t a, void* out, size_t len) {
    SIZE_T n = 0;
    return a > 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(a), out, len, &n) && n == len;
}
template <size_t N> bool matches(uintptr_t a, const uint8_t (&sig)[N]) {
    uint8_t b[N];
    return rdBytes(a, b, N) && std::memcmp(b, sig, N) == 0;
}
bool pointerLike(uint64_t p) { return p > 0x10000 && p < 0x00007FFFFFFFFFFFull && (p & 7) == 0; }

struct Lock {
    Lock() { reinterpret_cast<void (*)(void*)>(g_base + kLockEnter)(reinterpret_cast<void*>(g_base + kLock)); }
    ~Lock() { reinterpret_cast<void (*)(void*)>(g_base + kLockLeave)(reinterpret_cast<void*>(g_base + kLock)); }
};

// ---- recognising a gearbox -----------------------------------------------------------------------------------------------
constexpr size_t kBox = 0xF0;   // bytes of a gearbox we look at
int32_t i32(const uint8_t* b, size_t o) { int32_t v; std::memcpy(&v, b + o, 4); return v; }
uint64_t u64(const uint8_t* b, size_t o) { uint64_t v; std::memcpy(&v, b + o, 8); return v; }

struct Box { int engaged, wanted, count, highest, lowest, reverse, first; uint64_t ratios; };
bool shape(const uint8_t* b, Box& x) {
    x = {i32(b, 0xc4), i32(b, 0xcc), i32(b, 0xd4), i32(b, 0xd8), i32(b, 0xdc), i32(b, 0xe4), i32(b, 0xe8), u64(b, 0x28)};
    if (x.count < 2 || x.count > 12) return false;
    if (x.reverse != -1 && x.reverse != 0) return false;
    if (x.first != x.reverse + 1) return false;
    if (x.lowest < 0 || x.lowest >= x.count || x.highest < x.lowest || x.highest >= x.count) return false;
    if (x.engaged < 0 || x.engaged >= x.count || x.wanted < 0 || x.wanted >= x.count) return false;
    if (!pointerLike(u64(b, 0x08)) || !(pointerLike(x.ratios) || pointerLike(x.ratios & ~7ull))) return false;
    float r[12];
    if (!rdBytes(x.ratios, r, sizeof(float) * x.count)) return false;
    if (x.reverse == 0 && !(r[0] < -0.2f && r[0] > -12)) return false;
    for (int i = x.first; i < x.count; ++i) {
        if (!(r[i] > 0.2f && r[i] < 12)) return false;
        if (i > x.first && !(r[i] < r[i - 1])) return false;   // forward ratios get smaller
    }
    return x.count - x.first >= 1;
}
bool boxAt(uintptr_t a, Box& x) {
    uint8_t b[kBox];
    return rdBytes(a, b, kBox) && shape(b, x);
}

// Where in a vehicle object the gearbox is: inline at +o, behind the pointer at +o, or two steps (+o, then +k).
struct Place { int kind = -1; uint32_t o = 0, k = 0; };
uintptr_t follow(uintptr_t vehicle, const Place& p) {
    if (p.kind == 0) return vehicle + p.o;
    uint64_t a = 0;
    if (!rd(vehicle + p.o, a) || !pointerLike(a)) return 0;
    if (p.kind == 1) return uintptr_t(a);
    uint64_t b = 0;
    if (!rd(uintptr_t(a) + p.k, b) || !pointerLike(b)) return 0;
    return uintptr_t(b);
}

// ---- the search, a slice per frame -----------------------------------------------------------------------------------------
constexpr uint32_t kSpan = 0x2000, kDeepSpan = 0x800, kInner = 0x400;
struct Search {
    uintptr_t vehicle = 0;
    int stage = 0;          // 0 inline + pointers, 1 two steps, 2 done
    uint32_t o = 0, k = 0;
    std::vector<uint8_t> image;
    std::vector<Place> hits;
};
Search g_search;
Place g_place;              // the layout found (the same for every vehicle of a kind, so tried first)
uintptr_t g_vehicle = 0, g_box = 0;
int g_missed = 0;           // vehicles where nothing was found
std::string g_log;
char g_state[160] = "not in a vehicle";

void note(const char* fmt, ...) {
    char line[300];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    if (!g_log.empty()) g_log += "\n";
    g_log += std::string("better speedometer: ") + line;
}

void startSearch(uintptr_t vehicle) {
    g_search = {};
    g_search.vehicle = vehicle;
    g_search.image.resize(kSpan);
    if (!rdBytes(vehicle, g_search.image.data(), kSpan)) {   // a smaller object: read what there is
        g_search.image.assign(kDeepSpan, 0);
        if (!rdBytes(vehicle, g_search.image.data(), kDeepSpan)) g_search.stage = 2;
    }
}

// Runs up to `budget` probes; true when finished. Hits go to g_search.hits.
bool searchStep(int budget) {
    auto& s = g_search;
    const uint32_t span = uint32_t(s.image.size());
    while (budget > 0 && s.stage < 2) {
        if (s.stage == 0) {
            if (s.o + 8 > span) { s.stage = s.hits.empty() ? 1 : 2; s.o = 0; continue; }
            Box x;
            if (s.o + kBox <= span && shape(s.image.data() + s.o, x)) s.hits.push_back({0, s.o, 0});
            const uint64_t p = u64(s.image.data(), s.o);
            if (pointerLike(p) && boxAt(uintptr_t(p), x)) s.hits.push_back({1, s.o, 0});
            s.o += 8;
            budget -= 2;
        } else {
            if (s.o + 8 > std::min(span, kDeepSpan)) { s.stage = 2; continue; }
            const uint64_t p = u64(s.image.data(), s.o);
            if (!pointerLike(p)) { s.o += 8; s.k = 0; budget -= 1; continue; }
            uint64_t q = 0;
            if (rd(uintptr_t(p) + s.k, q) && pointerLike(q)) {
                Box x;
                if (boxAt(uintptr_t(q), x)) s.hits.push_back({2, s.o, s.k});
            }
            budget -= 2;
            s.k += 8;
            if (s.k >= kInner) { s.k = 0; s.o += 8; }
        }
    }
    return s.stage >= 2;
}

const char* kindName(int k) { return k == 0 ? "inside" : k == 1 ? "behind the pointer at" : "two steps from"; }

// ---- the engine-speed hook -------------------------------------------------------------------------------------------------
// A few bytes of machine code at the update's entry: if rcx is the player's gearbox, copy xmm1-3 and the fifth
// argument, count, then jump to the original code. Nothing else is touched; flags and rax are free at a call.
struct Shared {
    volatile uint64_t player;      // +0x00 the gearbox to watch (0: none)
    volatile uint64_t trampoline;  // +0x08 MinHook's copy of the original entry
    volatile float throttle, idle, top, speed;   // +0x10..+0x1c (rad/s)
    volatile uint64_t count;       // +0x20 updates seen for the player's gearbox
};
uint8_t* g_thunk = nullptr;
Shared* g_shared = nullptr;
bool g_hooked = false;
uint64_t g_lastCount = 0;
ULONGLONG g_countAt = 0;

void put32(std::vector<uint8_t>& c, int32_t v) { for (int i = 0; i < 4; ++i) c.push_back(uint8_t(v >> (8 * i))); }
// rip-relative operand to a Shared field: the instruction ends `tail` bytes after the displacement
void ripTo(std::vector<uint8_t>& c, size_t field, int tail) {
    const int64_t next = int64_t(c.size()) + 4 + tail;
    put32(c, int32_t(int64_t(0x100 + field) - next));
}
bool buildThunk() {
    g_thunk = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_thunk) return false;
    g_shared = reinterpret_cast<Shared*>(g_thunk + 0x100);
    std::memset(g_thunk + 0x100, 0, sizeof(Shared));
    std::vector<uint8_t> c;
    c.insert(c.end(), {0x48, 0x3B, 0x0D}); ripTo(c, offsetof(Shared, player), 0);       // cmp rcx, [player]
    c.insert(c.end(), {0x75, 0x00}); const size_t jne = c.size() - 1;                    // jne skip
    c.insert(c.end(), {0xF3, 0x0F, 0x11, 0x0D}); ripTo(c, offsetof(Shared, throttle), 0);  // movss [throttle], xmm1
    c.insert(c.end(), {0xF3, 0x0F, 0x11, 0x15}); ripTo(c, offsetof(Shared, idle), 0);      // movss [idle], xmm2
    c.insert(c.end(), {0xF3, 0x0F, 0x11, 0x1D}); ripTo(c, offsetof(Shared, top), 0);       // movss [top], xmm3
    c.insert(c.end(), {0x8B, 0x44, 0x24, 0x28});                                           // mov eax, [rsp+28h]
    c.insert(c.end(), {0x89, 0x05}); ripTo(c, offsetof(Shared, speed), 0);                 // mov [speed], eax
    c.insert(c.end(), {0xF0, 0x48, 0xFF, 0x05}); ripTo(c, offsetof(Shared, count), 0);     // lock inc qword [count]
    c[jne] = uint8_t(c.size() - (jne + 1));
    c.insert(c.end(), {0xFF, 0x25}); ripTo(c, offsetof(Shared, trampoline), 0);            // skip: jmp [trampoline]
    if (c.size() > 0x100) return false;
    std::memcpy(g_thunk, c.data(), c.size());
    FlushInstructionCache(GetCurrentProcess(), g_thunk, c.size());
    return true;
}

Reading g_last;
}  // namespace

bool supported() {
    if (g_checked) return g_supported;
    g_checked = true;
    g_base = reinterpret_cast<uintptr_t>(getGameBase());
    constexpr uint8_t update[]{0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54};
    constexpr uint8_t entity[]{0x56, 0x48, 0x83, 0xec, 0x20, 0xe8, 0x56, 0x71, 0x0e, 0x00};
    constexpr uint8_t lock[]{0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x28, 0x8b, 0x69, 0x1c, 0x48};
    g_supported = g_base && getGameVersion() == kBuild && matches(g_base + kResolveEntity, entity) &&
        matches(g_base + kLockEnter, lock) && (matches(g_base + kUpdate, update) || g_hooked);
    if (!g_supported) snprintf(g_state, sizeof g_state, "speed only (game build not 1.0.2.1, or its code differs)");
    return g_supported;
}

bool attach() {
    if (g_hooked) return true;
    if (!supported()) return false;
    if (!g_thunk && !buildThunk()) { note("couldn't make the hook's code"); return false; }
    const MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) { note("MinHook didn't start (%d)", int(init)); return false; }
    void* target = reinterpret_cast<void*>(g_base + kUpdate);
    void* trampoline = nullptr;
    MH_STATUS st = MH_CreateHook(target, g_thunk, &trampoline);
    if (st == MH_OK) {
        g_shared->trampoline = reinterpret_cast<uint64_t>(trampoline);
        st = MH_EnableHook(target);
    }
    if (st != MH_OK) { note("engine speed hook not installed (%d): gear only", int(st)); return false; }
    g_hooked = true;
    note("engine speed hook on the gearbox update");
    return true;
}

void detach() {
    if (!g_hooked) return;
    void* target = reinterpret_cast<void*>(g_base + kUpdate);
    MH_DisableHook(target);
    MH_RemoveHook(target);
    MH_Uninitialize();
    g_hooked = false;
    // the thunk stays allocated: a thread may still be leaving it
}

Reading update(const void* handle) {
    Reading r;
    if (!handle || !supported()) {
        g_vehicle = g_box = 0;
        if (g_shared) g_shared->player = 0;
        if (g_supported) snprintf(g_state, sizeof g_state, "not in a vehicle");
        return r;
    }
    uintptr_t vehicle = 0;
    {
        Lock guard;
        vehicle = reinterpret_cast<uintptr_t (*)(const void*)>(g_base + kResolveEntity)(handle);
    }
    if (!vehicle) { snprintf(g_state, sizeof g_state, "vehicle not readable"); return r; }

    if (vehicle != g_vehicle) {   // a new vehicle: the known layout first, else search it
        g_vehicle = vehicle;
        g_box = 0;
        Box x;
        if (g_place.kind >= 0) {
            const uintptr_t b = follow(vehicle, g_place);
            if (b && boxAt(b, x)) g_box = b;
        }
        if (!g_box) startSearch(vehicle);
        else g_search = {};
    }
    if (!g_box && g_search.vehicle == vehicle && g_search.stage < 2) {
        snprintf(g_state, sizeof g_state, "looking for the gearbox...");
        if (searchStep(2500)) {
            auto& hits = g_search.hits;
            if (hits.empty()) {
                ++g_missed;
                note("no gearbox in this vehicle (electric, boat, aircraft, or not found): speed only");
                snprintf(g_state, sizeof g_state, "speed only (no gearbox in this vehicle)");
            } else {
                std::string list;
                for (size_t i = 0; i < hits.size() && i < 6; ++i) {
                    char one[64];
                    snprintf(one, sizeof one, "%s%s +0x%x%s", i ? ", " : "", hits[i].kind == 0 ? "inline" : hits[i].kind == 1 ? "ptr" : "ptr2",
                             hits[i].o, hits[i].kind == 2 ? (" +0x" + std::to_string(hits[i].k)).c_str() : "");
                    list += one;
                }
                g_place = hits.front();
                g_box = follow(vehicle, g_place);
                Box x{};
                boxAt(g_box, x);
                note("gearbox %s +0x%x: %d forward gears, reverse %s (candidates: %s)", kindName(g_place.kind), g_place.o,
                     x.count - x.first, x.reverse >= 0 ? "yes" : "no", list.c_str());
            }
        }
    }
    if (!g_box) return r;

    Box x;
    if (!boxAt(g_box, x)) {   // gone or changed: look again next frame
        g_vehicle = 0;
        g_box = 0;
        return r;
    }
    r.found = true;
    r.gears = x.count - x.first;
    r.gear = x.reverse >= 0 && x.engaged == x.reverse ? -1 : x.engaged < x.first ? 0 : x.engaged - x.first + 1;
    if (g_shared) {
        if (g_shared->player != g_box) { g_shared->player = g_box; g_lastCount = g_shared->count; g_countAt = GetTickCount64(); }
        const uint64_t n = g_shared->count;
        const ULONGLONG now = GetTickCount64();
        if (n != g_lastCount) { g_lastCount = n; g_countAt = now; }
        const float top = g_shared->top, idle = g_shared->idle, speed = g_shared->speed;
        const bool sane = std::isfinite(top) && std::isfinite(idle) && std::isfinite(speed) && top > 50 && top < 2500 &&
            idle > 5 && idle < top && speed >= -10 && speed < top * 1.6f;
        if (now - g_countAt < 600 && sane) {
            r.hasRpm = true;
            r.rpm = std::max(0.f, speed) * kRadToRpm;
            r.idleRpm = idle * kRadToRpm;
            r.limitRpm = top * kRadToRpm;
        }
    }
    snprintf(g_state, sizeof g_state, "%s, gear %s%s", r.hasRpm ? "gear + RPM" : "gear only",
             r.gear < 0 ? "R" : r.gear == 0 ? "N" : std::to_string(r.gear).c_str(),
             r.hasRpm ? (", " + std::to_string(int(r.rpm)) + " rpm").c_str() : "");
    // one line with the numbers the first time RPM arrives in a vehicle, to check them against the game
    static uintptr_t logged = 0;
    if (r.hasRpm && logged != g_box) {
        logged = g_box;
        note("reading: gear %d of %d, %.0f rpm, idle %.0f, limiter %.0f", r.gear, r.gears, r.rpm, r.idleRpm, r.limitRpm);
    }
    g_last = r;
    return r;
}

std::string describe() { return g_state; }
std::string takeLog() { std::string s; s.swap(g_log); return s; }

}  // namespace gearbox
