#pragma once

#include <cstdint>

namespace xchar {

using LogFn = void(*)(const char* fmt, ...);

void wheel_hooks_set_base(uint8_t* base);
bool wheel_hooks_install(LogFn log);
void wheel_hooks_shutdown();

// Returns true while the native in-game character selector wheel is open (0x1498F84A8).
bool wheel_hooks_is_native_wheel_open();

// Registers the 2 custom character hashes so _IS_STORY_CHARACTER_UNLOCKED treats them as unlocked.
void wheel_hooks_set_custom_hashes(uint32_t slot3_hash, uint32_t slot4_hash);

} // namespace xchar
