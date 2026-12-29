#include "wheel_hooks.hpp"

#include "safe_copy.hpp"

#include <MinHook.h>
#include <windows.h>

#include <atomic>
#include <cstring>

namespace xchar {
namespace {

// Verified RVAs for title build 1.0.2.1
constexpr uintptr_t kSwapActiveFlagRva       = 0x098F84A8; // byte: 1 while native character wheel is open
constexpr uintptr_t kIsStoryCharUnlockedRva  = 0x04515460; // bool __fastcall(uint32_t charHash)
constexpr uint8_t   kIsUnlockedPrologue[9]   = {0x48, 0x83, 0xEC, 0x28, 0xE8, 0xB7, 0x17, 0x62, 0xFD};

using IsUnlockedFn = uint8_t(__fastcall*)(uint32_t char_hash);

uint8_t* g_base = nullptr;
bool g_installed = false;
IsUnlockedFn g_orig_is_unlocked = nullptr;
std::atomic<uint32_t> g_slot3_hash{0};
std::atomic<uint32_t> g_slot4_hash{0};

bool rd(uintptr_t a, void* out, size_t n) {
    if (a < 0x10000) return false;
    return safe_copy(out, reinterpret_cast<const void*>(a), n);
}

uint8_t __fastcall detour_is_story_char_unlocked(uint32_t char_hash) {
    if (char_hash != 0 &&
        (char_hash == g_slot3_hash.load(std::memory_order_acquire) ||
         char_hash == g_slot4_hash.load(std::memory_order_acquire))) {
        return 1;
    }
    return g_orig_is_unlocked(char_hash);
}

} // namespace

void wheel_hooks_set_base(uint8_t* base) {
    if (base && !g_base) g_base = base;
}

bool wheel_hooks_install(LogFn log) {
    if (g_installed || !g_base) return g_installed;
    const MH_STATUS mh = MH_Initialize();
    if (mh != MH_OK && mh != MH_ERROR_ALREADY_INITIALIZED) return false;

    uint8_t head[9] = {};
    if (rd(reinterpret_cast<uintptr_t>(g_base + kIsStoryCharUnlockedRva), head, sizeof(head)) &&
        std::memcmp(head, kIsUnlockedPrologue, sizeof(kIsUnlockedPrologue)) == 0) {
        void* target = g_base + kIsStoryCharUnlockedRva;
        if (MH_CreateHook(target, reinterpret_cast<void*>(&detour_is_story_char_unlocked),
                          reinterpret_cast<void**>(&g_orig_is_unlocked)) == MH_OK &&
            MH_EnableHook(target) == MH_OK) {
            if (log) log("xchar: hooked native story-character unlock check");
        }
    }
    g_installed = true;
    return true;
}

void wheel_hooks_shutdown() {
    if (!g_installed) return;
    if (g_base && g_orig_is_unlocked) {
        MH_DisableHook(g_base + kIsStoryCharUnlockedRva);
    }
    g_installed = false;
}

bool wheel_hooks_is_native_wheel_open() {
    if (!g_base) return false;
    uint8_t active = 0;
    if (!rd(reinterpret_cast<uintptr_t>(g_base + kSwapActiveFlagRva), &active, 1)) return false;
    return active != 0;
}

void wheel_hooks_set_custom_hashes(uint32_t slot3_hash, uint32_t slot4_hash) {
    g_slot3_hash.store(slot3_hash, std::memory_order_release);
    g_slot4_hash.store(slot4_hash, std::memory_order_release);
}

} // namespace xchar
