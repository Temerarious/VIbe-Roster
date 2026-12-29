#include "native_page.hpp"

#include <vise.h>
#include <vise/game_ui.hpp>
#include <windows.h>

#include <cstddef>
#include <cstdint>

namespace xchar {
namespace {

using GameUi = vise_gameui_api_v1;

using GetGameUi = int(VISE_CALL*)(void* out_api, uint32_t api_size);

GameUi g_ui{};

const GameUi* ui() {
    if (g_ui.available) return &g_ui;
    const HMODULE core = GetModuleHandleW(L"vise_core.dll");
    const auto get = core ? reinterpret_cast<GetGameUi>(GetProcAddress(core, "vise_core_get_gameui_api")) : nullptr;
    GameUi t{};
    if (!get || get(&t, sizeof(t)) != 1 || !t.available || t.size < offsetof(GameUi, notice_show) + sizeof(t.notice_show)) {
        return nullptr;
    }
    g_ui = t;
    return &g_ui;
}

} // namespace

bool native_phone_known() {
    const GameUi* t = ui();
    int32_t open = 0;
    return t && t->size >= offsetof(GameUi, phone_is_open) + sizeof(t->phone_is_open) && t->phone_is_open &&
           t->phone_is_open(t->ctx, &open) == VISE_OK;
}

bool native_phone_open() {
    int32_t open = 0;
    return native_phone_known() && g_ui.phone_is_open(g_ui.ctx, &open) == VISE_OK && open != 0;
}

bool native_picture(const char* name, uint32_t size, const uint8_t* rgba, uint64_t* out_key) {
    const GameUi* t = ui();
    if (!t || t->size < offsetof(GameUi, picture_rgba) + sizeof(t->picture_rgba) || !t->picture_rgba) return false;
    return t->picture_rgba(t->ctx, name, size, size, rgba, size_t{size} * size * 4, out_key) == VISE_OK;
}

bool native_notice(const char* title, const char* body, uint64_t picture_key) {
    const GameUi* t = ui();
    uint32_t id = 0;
    return t && t->notice_show && t->notice_show(t->ctx, 0, title, body, picture_key, 4.0f, nullptr, 0, &id) == VISE_OK;
}

} // namespace xchar
