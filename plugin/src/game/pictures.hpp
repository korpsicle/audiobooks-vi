// Hands a picture to the game through VISE's own table for plugins (docs/ui/c-abi.md in VISE). Our SDK copy is older than that table.
#pragma once

#include <vise.hpp>
#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace abvi {

// The start of vise_gameui_api_v1, as in v1.2.1's core/include/vise/game_ui.hpp. It only grows at its end.
struct GameUi {
    std::uint32_t size, version, available, reserved;
    void* ctx;
    void* others[71];
    vise_status_t(VISE_CALL* picture_rgba)(void* ctx, const char* name, std::uint32_t width, std::uint32_t height, const std::uint8_t* pixels, std::size_t bytes, std::uint64_t* out_key);
};
static_assert(offsetof(GameUi, picture_rgba) == 592);

// On the game's thread. The same name again keeps its key and gets the new pixels. VISE_ERR_UNAVAILABLE: try again later.
inline vise_status_t give_picture(const char* name, std::uint32_t side, const std::uint8_t* rgba, std::uint64_t& key)
{
    const HMODULE core = GetModuleHandleW(L"vise_core.dll");
    const auto get = core ? reinterpret_cast<int(VISE_CALL*)(void*, std::uint32_t)>(reinterpret_cast<void*>(GetProcAddress(core, "vise_core_get_gameui_api"))) : nullptr;
    GameUi ui{};
    if (!get) return VISE_ERR_NOT_SUPPORTED;
    if (!get(&ui, sizeof ui) || !ui.available) return VISE_ERR_UNAVAILABLE;
    if (ui.version != 1 || ui.size < sizeof ui || !ui.picture_rgba) return VISE_ERR_NOT_SUPPORTED;
    return ui.picture_rgba(ui.ctx, name, side, side, rgba, static_cast<std::size_t>(side) * side * 4, &key);
}

} // namespace abvi
