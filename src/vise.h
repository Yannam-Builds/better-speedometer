#pragma once
// What VISE (github.com/letilav0/VISE) knows of the phone, when it's in the game too: its game UI table
// (vise_gameui_api_v1), looked up while the game runs. The table only grows at its end. Script thread.
#include <windows.h>
#include <cstdint>

namespace vise {

struct CallScreen { uint32_t size, state, activeId, up, applied, connected, canLaunch, reserved; };

// 1: the game's call screen is up, 0: it isn't, -1: can't tell. connected: the other side has picked up.
inline int callScreen(bool& connected) {
    constexpr int kCallState = 60;                          // its place in the table
    struct Table { uint32_t size, version, available, reserved; void* ctx; void* calls[kCallState + 1]; };
    static Table table{};
    if (!table.available) {
        const HMODULE core = GetModuleHandleW(L"vise_core.dll");
        const auto get = core ? reinterpret_cast<int (*)(void*, uint32_t)>(reinterpret_cast<void*>(GetProcAddress(core, "vise_core_get_gameui_api"))) : nullptr;
        Table now{};
        if (!get || !get(&now, sizeof now) || !now.available || now.version != 1 || now.size < sizeof now || !now.calls[kCallState]) return -1;
        table = now;
    }
    CallScreen s{};
    s.size = sizeof s;
    if (reinterpret_cast<int (*)(void*, CallScreen*)>(table.calls[kCallState])(table.ctx, &s) != 0) return -1;
    connected = s.connected != 0;
    return s.up != 0;
}

}  // namespace vise
