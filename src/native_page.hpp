#pragma once

#include <cstdint>

// The game's own UI, through VISE's bridge (vise/game_ui.hpp). Script thread only.
namespace xchar {

// Whether the bridge can tell the phone's state, and whether the phone is up.
bool native_phone_known();
bool native_phone_open();

// Hands a square RGBA picture to the game; the key names it in the game's own UI.
bool native_picture(const char* name, uint32_t size, const uint8_t* rgba, uint64_t* out_key);

// The game's own message card, with a picture.
bool native_notice(const char* title, const char* body, uint64_t picture_key);

} // namespace xchar
