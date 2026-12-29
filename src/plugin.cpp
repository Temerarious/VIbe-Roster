// plugin.cpp -- Extra Character Slots Mod (2 extra slots max + Partner/Hangout mode)
//
// Compatible with Modmee (.mmchar / .txt) and VIbe Together saved characters.

#include "character_format.hpp"
#include "character_manager.hpp"
#include "native_page.hpp"
#include "portrait.hpp"
#include "wheel_hooks.hpp"

#include <vise.hpp>
#include <windows.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

using namespace xchar;

struct HudSlotSnapshot {
    bool        enabled = false;
    bool        initialized = false;
    bool        is_active = false;
    bool        is_partner = false;
    std::string name;
    std::shared_ptr<const Portrait> portrait;
};

struct HudSnapshot {
    bool            wheel_open = false;
    uint64_t        at = 0; // when the script thread last wrote this (ms)
    int             highlighted_slot = 0;   // 0=Slot 3, 1=Slot 4, -1=a story character
    int             panel_slot = -1;        // the empty slot being asked about, -1 = no question
    int             panel_row = 0;
    bool            on_pad = true;          // which device the buttons are named for
    bool            playing_slot = false;
    HudSlotSnapshot slots[kMaxExtraSlots];
};

std::mutex g_log_mx;
FILE* g_log_file = nullptr;
const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_tick_handle{};
vise_handle_t g_hud_handle{};
vise_handle_t g_ev_set_slot{};
vise_handle_t g_ev_switch{};
vise_handle_t g_ev_partner{};
vise_handle_t g_ev_ping{};
HMODULE g_self = nullptr;
std::atomic<bool> g_stopping{false};
CharacterManager g_mgr;
PortraitTaker g_portraits;
vise_handle_t g_ev_editing{};

std::mutex g_hud_mx;
HudSnapshot g_hud;

bool   g_prev_key[256] = {};
WORD   g_prev_pad = 0;
bool   g_pad_connected = false;
double g_pad_retry_timer = 0.0;
double g_selector_timer = 0.0;  // Opens on D-Pad Right tap/hold for 3.5s
int    g_roster_cursor = 0;     // Unified 4-slot cursor: 0=Story1, 1=Story2, 2=Slot3, 3=Slot4
int    g_highlighted_slot = 0;  // 0=Slot 3, 1=Slot 4 (last extra slot for Y Meet Up)
double g_ready_beacon_timer = 0.0;
int    g_setup_prompt_slot = -1; // -1=none, 0=Slot 3, 1=Slot 4
int    g_setup_row = 0;          // 0=Load a preset, 1=Model a new character
bool   g_on_pad = true;          // the device last used
double g_editing_left = 0.0;     // VIbe Together's app is open for this long, unless it says so again (s)
double g_phone_down_in = -1.0;   // D-Pad Up as a slot: the phone gets this long to come up (s)

vise_str_view_t to_sv(const char* s) {
    return vise_str_view_t{s ? s : "", s ? std::strlen(s) : 0};
}

void logf(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    std::lock_guard<std::mutex> lk(g_log_mx);
    if (g_log_file) {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        std::fprintf(g_log_file, "[%02d:%02d:%02d] %s\n", t.wHour, t.wMinute, t.wSecond, buf);
        std::fflush(g_log_file);
    }
    if (g_host && g_host->log) {
        g_host->log(g_host->ctx, VISE_LOG_INFO, to_sv(buf));
    }
}

void handle_slot_select(int extra_idx) {
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots) return;
    if (!g_mgr.is_slot_initialized(extra_idx)) {
        g_setup_prompt_slot = extra_idx; // asked in a small panel over the game
        g_setup_row = 0;
        return;
    }
    g_mgr.request_switch_to_extra(extra_idx);
}

std::wstring module_dir(HMODULE mod) {
    wchar_t buf[4096]{};
    const DWORD n = GetModuleFileNameW(mod, buf, static_cast<DWORD>(std::size(buf)));
    if (!n) return L".";
    std::wstring p(buf, n);
    const auto sep = p.find_last_of(L"\\/");
    return sep == std::wstring::npos ? L"." : p.substr(0, sep);
}

bool game_has_focus() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

bool key_just_pressed(int vk) {
    if (vk <= 0 || vk >= 256) return false;
    const bool down = game_has_focus() && (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool fired = down && !g_prev_key[vk];
    g_prev_key[vk] = down;
    return fired;
}

// Minimal JSON string/int extractor for flat VISE event payloads
std::string json_get_string(const std::string& json, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return {};
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    ++pos;
    std::string out;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '\\' && pos < json.size()) {
            char n = json[pos++];
            if (n == 'n') out.push_back('\n');
            else if (n == 't') out.push_back('\t');
            else if (n == 'r') {}
            else out.push_back(n);
        } else if (c == '"') {
            break;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

int json_get_int(const std::string& json, const char* key, int def_val) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return def_val;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return def_val;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    char* end = nullptr;
    const long v = std::strtol(json.c_str() + pos, &end, 10);
    return (end && end != json.c_str() + pos) ? static_cast<int>(v) : def_val;
}

uint64_t parse_hex64(const std::string& s) {
    if (s.empty()) return 0;
    const char* p = s.c_str();
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    return static_cast<uint64_t>(std::strtoull(p, nullptr, 16));
}

void emit_ready_event() {
    if (!g_host || g_host->abi_minor < 3 || !g_host->emit_event) return;
    char payload[256]{};
    std::snprintf(payload, sizeof(payload),
                  "{\"version\":\"%s\",\"max_slots\":%d,\"slot3_model\":\"%s\",\"slot4_model\":\"%s\"}",
                  kModVersion, kMaxExtraSlots, kStandInSlot3Model, kStandInSlot4Model);
    g_host->emit_event(g_host->ctx, to_sv("xchar:ready"), to_sv(payload), VISE_EVENT_EMIT_NONE);
}

void VISE_CALL on_ev_set_slot(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string json(payload.data ? payload.data : "", payload.len);
    const int slot = json_get_int(json, "slot", 3);
    const int idx = slot - 3;
    if (idx < 0 || idx >= kMaxExtraSlots) return;

    const std::string name = json_get_string(json, "name");
    const std::string model = json_get_string(json, "model");
    const uint64_t mhash = parse_hex64(json_get_string(json, "model_hash"));
    const std::string sex = json_get_string(json, "sex");
    const std::string body = json_get_string(json, "body");
    g_mgr.apply_vibe_together_slot(idx, name, model, mhash, sex, body);
}

void VISE_CALL on_ev_switch(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string json(payload.data ? payload.data : "", payload.len);
    const int slot = json_get_int(json, "slot", 0);
    if (slot == 3) g_mgr.request_switch_to_extra(0);
    else if (slot == 4) g_mgr.request_switch_to_extra(1);
    else g_mgr.request_return_to_story();
}

void VISE_CALL on_ev_partner(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string json(payload.data ? payload.data : "", payload.len);
    const int slot = json_get_int(json, "slot", 3);
    if (slot == 3) g_mgr.toggle_partner(0);
    else if (slot == 4) g_mgr.toggle_partner(1);
}

void VISE_CALL on_ev_editing(void*, vise_str_view_t, vise_str_view_t payload) {
    const std::string json(payload.data ? payload.data : "", payload.len);
    const bool on = json_get_int(json, "on", 0) != 0;
    if (on) g_portraits.cancel(); // one camera at a time
    g_editing_left = on ? 12.0 : 0.0; // said again every 5 s while it is open
    g_mgr.set_editing(on);
}

void VISE_CALL on_ev_ping(void*, vise_str_view_t, vise_str_view_t) {
    emit_ready_event();
}

void draw_label(const vise_draw_api_v1* d, float x, float y, const char* text,
                float size_px, int32_t weight, float r, float g, float b, float a, int32_t align) {
    if (!d || !text || !*text) return;
    const bool has_px = d->size >= offsetof(vise_draw_api_v1, measure_text_px) + sizeof(void*) && d->draw_text_px;
    if (has_px) {
        d->draw_text_px(d->ctx, x, y, to_sv(text), size_px, weight, r, g, b, a, align);
    } else if (d->draw_text) {
        d->draw_text(d->ctx, x, y, to_sv(text), size_px / 18.0f, r, g, b, a, align);
    }
}

// A button of the device in use, as the game shows them: a round one, a shoulder button, or a key. Returns its width.
float draw_button(const vise_draw_api_v1* d, float x, float y, float h, const char* name, bool pad) {
    const size_t n = std::strlen(name);
    const float w = n == 1 ? h : h * (0.75f + 0.42f * static_cast<float>(n));
    float r = 0.95f, g = 0.95f, b = 0.97f;
    if (pad && n == 1) {
        if (*name == 'A') { r = 0.42f; g = 0.80f; b = 0.28f; }
        if (*name == 'B') { r = 0.93f; g = 0.30f; b = 0.26f; }
        if (*name == 'X') { r = 0.28f; g = 0.58f; b = 0.95f; }
        if (*name == 'Y') { r = 0.98f; g = 0.78f; b = 0.20f; }
    }
    d->draw_rect(d->ctx, x, y, w, h, r, g, b, 1.0f, pad ? h * 0.5f : h * 0.2f);
    draw_label(d, x + w * 0.5f, y + h * 0.16f, name, h * 0.66f, VISE_TEXT_WEIGHT_BOLD, 0.06f, 0.06f, 0.09f, 1.0f, VISE_TEXT_ALIGN_CENTER);
    return w;
}

struct Hint {
    const char* pad;
    const char* key;
    std::string what;
};

float text_width(const vise_draw_api_v1* d, const std::string& t, float px) {
    float w = 0.0f, h = 0.0f;
    if (d->size >= offsetof(vise_draw_api_v1, measure_text_px) + sizeof(d->measure_text_px) && d->measure_text_px) {
        d->measure_text_px(d->ctx, to_sv(t.c_str()), px, VISE_TEXT_WEIGHT_SEMIBOLD, &w, &h);
    }
    return w > 0.0f ? w : static_cast<float>(t.size()) * px * 0.55f;
}

// Buttons with what they do, in one line that ends at `right`. Returns where the line starts.
float draw_hints(const vise_draw_api_v1* d, float right, float y, float k, const std::vector<Hint>& hints, bool pad, bool measure) {
    const float h = 24.0f * k, px = 16.0f * k;
    float total = 0.0f;
    for (const Hint& t : hints) {
        const size_t n = std::strlen(pad ? t.pad : t.key);
        total += (n == 1 ? h : h * (0.75f + 0.42f * static_cast<float>(n))) + 7.0f * k + text_width(d, t.what, px) + 18.0f * k;
    }
    float x = right - total + 18.0f * k;
    const float start = x;
    if (measure) return start;
    for (const Hint& t : hints) {
        x += draw_button(d, x, y, h, pad ? t.pad : t.key, pad) + 7.0f * k;
        draw_label(d, x, y + 3.0f * k, t.what.c_str(), px, VISE_TEXT_WEIGHT_SEMIBOLD, 0.97f, 0.97f, 1.0f, 1.0f, VISE_TEXT_ALIGN_LEFT);
        x += text_width(d, t.what, px) + 18.0f * k;
    }
    return start;
}

// The question for an empty slot: a small panel over the running game.
void draw_setup_panel(const vise_draw_api_v1* d, const HudSnapshot& snap, float vw, float vh, float k) {
    const float w = 440.0f * k, h = 236.0f * k, x = vw - w - 40.0f * k, y = vh - h - 150.0f * k;
    d->draw_rect(d->ctx, x, y, w, h, 0.05f, 0.05f, 0.08f, 0.92f, 14.0f * k);
    const std::string title = "Slot " + std::to_string(snap.panel_slot + 3) + " is empty";
    draw_label(d, x + 22.0f * k, y + 16.0f * k, title.c_str(), 25.0f * k, VISE_TEXT_WEIGHT_BOLD, 1.0f, 1.0f, 1.0f, 1.0f, VISE_TEXT_ALIGN_LEFT);
    const char* rows[2] = {"Load a preset", "Model a new character"};
    for (int i = 0; i < 2; ++i) {
        const bool on = snap.panel_row == i;
        const float ry = y + (60.0f + 58.0f * static_cast<float>(i)) * k;
        const float v = on ? 0.97f : 0.15f, t = on ? 0.05f : 0.92f;
        d->draw_rect(d->ctx, x + 18.0f * k, ry, w - 36.0f * k, 50.0f * k, v, v, on ? 0.99f : 0.21f, 1.0f, 9.0f * k);
        draw_label(d, x + 36.0f * k, ry + 13.0f * k, rows[i], 20.0f * k, on ? VISE_TEXT_WEIGHT_BOLD : VISE_TEXT_WEIGHT_SEMIBOLD, t, t, t, 1.0f, VISE_TEXT_ALIGN_LEFT);
    }
    draw_hints(d, x + w - 20.0f * k, y + h - 40.0f * k, k, {{"A", "Enter", "Select"}, {"B", "Bksp", "Cancel"}}, snap.on_pad, false);
}

void VISE_CALL vise_hud_cb(void*, const vise_draw_api_v1* draw) {
    if (!draw || !draw->draw_rect || !draw->draw_rect_outline) return;
    HudSnapshot snap;
    {
        std::lock_guard<std::mutex> lk(g_hud_mx);
        snap = g_hud;
    }
    const float vw = draw->viewport_width;
    const float vh = draw->viewport_height;
    if (vw < 320.0f || vh < 240.0f) return;
    const float k = vh / 1080.0f;

    // The game stops its scripts in menus, while loading and in the background: old news is not drawn.
    if (GetTickCount64() - snap.at > 250) return;
    if (snap.panel_slot >= 0) {
        draw_setup_panel(draw, snap, vw, vh, k);
        return;
    }
    if (!snap.wheel_open) return;

    // Two tiles left of the game's own faces. The chosen one stands up in a white frame; the other is darkened.
    const float tw = 84.0f * k, th = 104.0f * k, gap = 12.0f * k;
    const float base_x = vw - 236.0f * k - (tw * 2.0f + gap), base_y = vh - 140.0f * k;
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        const auto& s = snap.slots[i];
        if (!s.enabled) continue;
        const bool on = snap.highlighted_slot == i;
        const float x = base_x + static_cast<float>(i) * (tw + gap), y = base_y - (on ? 12.0f * k : 0.0f);
        if (on) draw->draw_rect(draw->ctx, x - 5.0f * k, y - 5.0f * k, tw + 10.0f * k, th + 10.0f * k, 1.0f, 1.0f, 1.0f, 1.0f, 12.0f * k);
        draw->draw_rect(draw->ctx, x, y, tw, th, 0.07f, 0.07f, 0.11f, 1.0f, 8.0f * k);
        const float side = tw - 8.0f * k, px = x + 4.0f * k, py = y + 4.0f * k;
        if (s.portrait) {
            const float cell = side / kPortraitCells;
            for (int cy = 0; cy < kPortraitCells; ++cy) {
                for (int cx = 0; cx < kPortraitCells; ++cx) {
                    const uint32_t v = s.portrait->cells[cy * kPortraitCells + cx];
                    draw->draw_rect(draw->ctx, px + cx * cell, py + cy * cell, cell + 0.6f, cell + 0.6f, ((v >> 16) & 255) / 255.0f,
                                    ((v >> 8) & 255) / 255.0f, (v & 255) / 255.0f, 1.0f, 0.0f);
                }
            }
        } else {
            draw->draw_rect(draw->ctx, px, py, side, side, 0.16f, 0.16f, 0.23f, 1.0f, 6.0f * k);
            draw_label(draw, x + tw * 0.5f, py + side * 0.24f, s.initialized ? (i == 0 ? "3" : "4") : "+", 36.0f * k, VISE_TEXT_WEIGHT_BOLD, 0.85f,
                       0.85f, 0.92f, 1.0f, VISE_TEXT_ALIGN_CENTER);
        }
        const char* state = s.is_active ? "Playing" : s.is_partner ? "With you" : !s.initialized ? "Empty" : (i == 0 ? "Slot 3" : "Slot 4");
        draw_label(draw, x + tw * 0.5f, y + th - 18.0f * k, state, 13.0f * k, VISE_TEXT_WEIGHT_BOLD, 0.97f, 0.97f, 1.0f, 1.0f, VISE_TEXT_ALIGN_CENTER);
        if (!on) draw->draw_rect(draw->ctx, x, y, tw, th, 0.0f, 0.0f, 0.0f, 0.45f, 8.0f * k);
    }

    // Who is chosen, and what each button does to them.
    std::string who = "Story characters";
    std::vector<Hint> hints;
    const HudSlotSnapshot* s = snap.highlighted_slot >= 0 ? &snap.slots[snap.highlighted_slot] : nullptr;
    if (s) who = "Slot " + std::to_string(snap.highlighted_slot + 3) + ":  " + (s->initialized ? s->name : "no character yet");
    if (snap.on_pad) {
        if (!s) {
            if (snap.playing_slot) hints.push_back({"A", "", "Back to story"});
        } else if (!s->initialized) {
            hints.push_back({"A", "", "Create character"});
        } else if (!s->is_active) {
            hints.push_back({"A", "", "Switch"});
            hints.push_back({"Y", "", s->is_partner ? "Split up" : "Meet up"});
        }
        hints.push_back({"RB", "", "Next"});
        hints.push_back({"B", "", "Close"});
    } else {
        hints.push_back({"", "1", "Story"});
        for (int i = 0; i < kMaxExtraSlots; ++i) hints.push_back({"", i == 0 ? "3" : "4", snap.slots[i].initialized ? "Slot " + std::to_string(i + 3) : "Create"});
        if (s && s->initialized && !s->is_active) hints.push_back({"", "Y", s->is_partner ? "Split up" : "Meet up"});
    }
    const float right = vw - 44.0f * k, ch = 82.0f * k, cy = base_y - 34.0f * k - ch;
    const float left = std::min(draw_hints(draw, right, 0.0f, k, hints, snap.on_pad, true), right - text_width(draw, who, 21.0f * k));
    draw->draw_rect(draw->ctx, left - 18.0f * k, cy, right - left + 36.0f * k, ch, 0.05f, 0.05f, 0.08f, 0.88f, 12.0f * k);
    draw_label(draw, right, cy + 11.0f * k, who.c_str(), 21.0f * k, VISE_TEXT_WEIGHT_BOLD, 1.0f, 1.0f, 1.0f, 1.0f, VISE_TEXT_ALIGN_RIGHT);
    draw_hints(draw, right, cy + 46.0f * k, k, hints, snap.on_pad, false);
}

// The game's own actions, kept from the buttons while the panel has them (the list VIbe Together's app uses).
void block_game_buttons() {
    static constexpr uint32_t kActions[] = {
        0x4CF871D0, 0x0F39B3D4, 0x972F8D1E, 0xE8342FF2, 0x580C4473, 0xF1301666, 0xAC4BD4F1, 0xD9D0E1C0, 0x8FFC75D6, 0xCEFD9220,
        0x07CE1E61, 0xF84FA74F, 0xB2F377E8, 0xE30CD707, 0xDE794E3E, 0xDB096B85, 0x06052D11, 0x7DCA9C75, 0xB73BCA77, 0xF19BE385,
        0x9469BE68, 0xCEE12B50, 0xD0842EDF, 0xF78D7337, 0x7F8D09B8, 0x9959A6F0, 0xF8982F00, 0xF63A17F9, 0x26A18F47, 0x09A92B8B,
        0xF6BB7378, 0x424BD2D2, 0xFEFAB9B4, 0x63A0D258, 0x65D24C98, 0x22E0F7E7, 0x9785CE13, 0x889A626F, 0x4D8FB4C1, 0xFDA83190};
    if (!g_host || !g_host->invoke_native) return;
    for (const uint32_t a : kActions) {
        vise_native_ctx_v1 c{};
        c.size = sizeof(c);
        c.args[0] = 0;
        c.args[1] = a;
        c.args[2] = 0;
        c.arg_count = 3;
        g_host->invoke_native(g_host->ctx, 0xF863094301664992ULL, &c); // PAD::DISABLE_CONTROL_ACTION
    }
}

void VISE_CALL vise_tick_cb(void*, double dt) {
    if (g_stopping.load(std::memory_order_acquire)) return;

    wheel_hooks_install(logf);
    g_mgr.tick(dt);

    // Announce readiness every 4 seconds so late-loaded scripts (VIbe Together) discover us
    g_ready_beacon_timer -= dt;
    if (g_ready_beacon_timer <= 0.0) {
        g_ready_beacon_timer = 4.0;
        emit_ready_event();
    }

    // Check if VISE overlay menu is open (suppress wheel HUD while menu is open)
    int32_t menu_open = 0;
    if (g_host && g_host->abi_minor >= 2 && g_host->is_menu_open) {
        g_host->is_menu_open(g_host->ctx, &menu_open);
    }

    // Throttle XInput polling when disconnected to avoid Windows XInput stalls
    XINPUT_STATE pad_st{};
    bool pad_ok = false;
    if (g_pad_connected) {
        pad_ok = (XInputGetState(0, &pad_st) == ERROR_SUCCESS);
        if (!pad_ok) {
            g_pad_connected = false;
            g_pad_retry_timer = 0.75;
        }
    } else {
        g_pad_retry_timer -= dt;
        if (g_pad_retry_timer <= 0.0) {
            pad_ok = (XInputGetState(0, &pad_st) == ERROR_SUCCESS);
            g_pad_connected = pad_ok;
            g_pad_retry_timer = pad_ok ? 0.0 : 0.75;
        }
    }

    const WORD cur_pad = pad_ok ? pad_st.Gamepad.wButtons : 0;
    const WORD pad_pressed = static_cast<WORD>(cur_pad & ~g_prev_pad);
    g_prev_pad = cur_pad;

    // The buttons are named for the device used last.
    if (pad_ok && (cur_pad || pad_st.Gamepad.bLeftTrigger > 60 || pad_st.Gamepad.bRightTrigger > 60 || std::abs(pad_st.Gamepad.sThumbLX) > 12000 ||
                   std::abs(pad_st.Gamepad.sThumbLY) > 12000 || std::abs(pad_st.Gamepad.sThumbRX) > 12000 || std::abs(pad_st.Gamepad.sThumbRY) > 12000)) {
        g_on_pad = true;
    } else if (game_has_focus()) {
        for (const int vk : {VK_MENU, VK_RETURN, VK_BACK, VK_UP, VK_DOWN, int('W'), int('A'), int('S'), int('D'), int('1'), int('3'), int('4'), int('Y')}) {
            if (GetAsyncKeyState(vk) & 0x8000) g_on_pad = false;
        }
    }

    // The D-Pad belongs to VIbe Together's app and to the phone while they are open.
    if (g_editing_left > 0.0 && (g_editing_left -= dt) <= 0.0) g_mgr.set_editing(false);
    const bool phone_open = native_phone_open();
    const bool taken = g_editing_left > 0.0 || phone_open || g_setup_prompt_slot >= 0;

    // Character selection is triggered on D-Pad Right (tap or hold) on controller, or Alt on keyboard
    // Alt+Tab and Alt+Enter are not the selector: Alt counts once it is held by itself for a moment.
    const bool focused = game_has_focus();
    static double alt_for = 0.0;
    static bool alt_spoiled = false;
    const bool alt_down = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    if (!alt_down) alt_spoiled = false;
    else if (!focused || (GetAsyncKeyState(VK_TAB) & 0x8000) || (GetAsyncKeyState(VK_RETURN) & 0x8000)) alt_spoiled = true;
    alt_for = alt_down && !alt_spoiled ? alt_for + dt : 0.0;
    const bool alt_held = alt_for >= 0.2;
    if (!focused || menu_open || taken) {
        g_selector_timer = 0.0;
    } else if (pad_ok && (pad_pressed & XINPUT_GAMEPAD_DPAD_RIGHT)) {
        g_selector_timer = 6.0;
        // Initialize unified 4-slot cursor to currently active slot
        if (g_mgr.active_slot() == ActiveSlot::Slot3) g_roster_cursor = 2;
        else if (g_mgr.active_slot() == ActiveSlot::Slot4) g_roster_cursor = 3;
        else g_roster_cursor = 0;
    } else if (pad_ok && (cur_pad & XINPUT_GAMEPAD_DPAD_RIGHT)) {
        g_selector_timer = 6.0;
    } else if (g_selector_timer > 0.0) {
        g_selector_timer = (g_selector_timer > dt) ? (g_selector_timer - dt) : 0.0;
    }

    const bool wheel_open = !menu_open && focused && !taken && (alt_held || g_selector_timer > 0.0);
    static bool was_open = false;
    if (wheel_open != was_open) {
        was_open = wheel_open;
        logf("xchar: slot tiles %s (%s)", wheel_open ? "shown" : "hidden", alt_held ? "Alt" : "D-Pad Right");
    }

    // D-Pad Up brings up the game's phone for a slot's character too. Should the game keep it down, VIbe Together's
    // app opens instead. Never while that app is open: Up is a key of its own there.
    if (!menu_open && !wheel_open && !taken && g_mgr.active_slot() != ActiveSlot::Story && (pad_pressed & XINPUT_GAMEPAD_DPAD_UP)) {
        g_phone_down_in = 1.2;
    }
    if (g_phone_down_in > 0.0) {
        if (taken) g_phone_down_in = -1.0;
        else if ((g_phone_down_in -= dt) <= 0.0 && native_phone_known() && g_host && g_host->abi_minor >= 3 && g_host->emit_event) {
            g_host->emit_event(g_host->ctx, to_sv("xchar:open_phone"), to_sv("{}"), VISE_EVENT_EMIT_NONE);
        }
    }

    // Partner real-time controls (outside menus & setup modal):
    //   - Hold Right Trigger when partner is near on foot -> Hold Hands
    //   - Press X while in vehicle -> Split Up (if stopped) or Speed Up / Slow Down (if driving)
    if (!menu_open && !taken && g_mgr.active_partner_idx() >= 0 && pad_ok) {
        const bool rt_held = pad_st.Gamepad.bRightTrigger > 128;
        g_mgr.set_hold_hands(rt_held);
        if (!wheel_open && (pad_pressed & XINPUT_GAMEPAD_X)) {
            g_mgr.handle_partner_x_button();
        }
    } else {
        g_mgr.set_hold_hands(false);
    }

    // Update render-thread HUD snapshot
    {
        std::lock_guard<std::mutex> lk(g_hud_mx);
        g_hud.wheel_open = wheel_open;
        g_hud.at = GetTickCount64();
        g_hud.panel_slot = menu_open || !focused ? -1 : g_setup_prompt_slot;
        g_hud.panel_row = g_setup_row;
        g_hud.on_pad = g_on_pad;
        g_hud.playing_slot = g_mgr.active_slot() != ActiveSlot::Story;
        g_hud.highlighted_slot = (g_roster_cursor == 2) ? 0 : (g_roster_cursor == 3 ? 1 : -1);
        for (int i = 0; i < kMaxExtraSlots; ++i) {
            const auto& cfg = g_mgr.slot_config(i);
            g_hud.slots[i].enabled = cfg.enabled;
            g_hud.slots[i].initialized = cfg.initialized;
            g_hud.slots[i].name = cfg.display_name;
            g_hud.slots[i].portrait = g_portraits.get(i);
            g_hud.slots[i].is_active =
                (i == 0 && g_mgr.active_slot() == ActiveSlot::Slot3) ||
                (i == 1 && g_mgr.active_slot() == ActiveSlot::Slot4);
            g_hud.slots[i].is_partner = (g_mgr.active_partner_idx() == i);
        }
    }

    // The first-time question for a slot, in its panel over the game
    if (g_setup_prompt_slot >= 0) {
        block_game_buttons();
        const int slot = g_setup_prompt_slot;
        const bool up = key_just_pressed(VK_UP), down = key_just_pressed(VK_DOWN), enter = key_just_pressed(VK_RETURN), back = key_just_pressed(VK_BACK);
        if (!focused || menu_open) return;
        if (up || down || (pad_pressed & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN))) g_setup_row ^= 1;
        if (back || (pad_pressed & XINPUT_GAMEPAD_B)) {
            g_setup_prompt_slot = -1;
        } else if (enter || (pad_pressed & XINPUT_GAMEPAD_A)) {
            g_setup_prompt_slot = -1;
            if (g_setup_row == 0) g_mgr.complete_slot_setup_load_preset(slot);
            else g_mgr.complete_slot_setup_model_new(slot);
        }
        return;
    }

    // A portrait of the slot being played, once its look is final and it stands still
    if (const int done = g_portraits.tick(dt); done >= 0) {
        g_mgr.portrait_done(done);
        const auto p = g_portraits.get(done);
        uint64_t key = 0;
        const char* name = done == 0 ? "vibe_roster_slot3" : "vibe_roster_slot4";
        if (native_picture(name, kPortraitSize, p->rgba.data(), &key)) {
            const std::string title = "Slot " + std::to_string(done + 3);
            native_notice(title.c_str(), g_mgr.slot_config(done).display_name.c_str(), key);
        } else {
            logf("xchar: the game did not take the portrait of Slot %d", done + 3);
        }
    }
    if (!menu_open && !wheel_open && !taken && !g_portraits.busy() && game_has_focus()) {
        int slot = -1;
        float x = 0, y = 0, z = 0, h = 0;
        if (g_mgr.portrait_spot(slot, x, y, z, h)) {
            g_mgr.portrait_failed(); // the next try waits, unless this one works out
            g_portraits.start(slot, x, y, z, h);
        }
    }

    // While the bottom-right character selector is open (D-Pad Right on controller, Alt on keyboard):
    //   Controller:
    //     RB / LB           -> Move along the characters
    //     A                 -> Switch
    //     Y                 -> Meet Up with highlighted extra slot (Slot 3 / Slot 4)
    //     B                 -> Close selector
    //   Keyboard:
    //     3 / 4             -> Select/Switch Slot 3 / Slot 4
    //     1 / 2             -> Return to Story
    //     Y                 -> Meet Up with highlighted extra slot
    //     Esc               -> Close selector
    if (wheel_open) {
        if (key_just_pressed('3')) { g_highlighted_slot = 0; g_selector_timer = 0.0; handle_slot_select(0); }
        if (key_just_pressed('4')) { g_highlighted_slot = 1; g_selector_timer = 0.0; handle_slot_select(1); }
        if (key_just_pressed('1') || key_just_pressed('2')) { g_selector_timer = 0.0; g_mgr.request_return_to_story(); }
        if (key_just_pressed('Y')) { g_selector_timer = 0.0; g_mgr.toggle_partner(g_highlighted_slot); }
        if (key_just_pressed(VK_ESCAPE)) { g_selector_timer = 0.0; }

        if (pad_ok) {
            // Unified 4-slot cycling on RB / LB matching native character tiles:
            //   0 = Story 1, 1 = Story 2, 2 = Slot 3, 3 = Slot 4
            if (pad_pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER) {
                g_roster_cursor = (g_roster_cursor + 1) % 4;
                g_selector_timer = 6.0;
                if (g_roster_cursor == 2) g_highlighted_slot = 0;
                else if (g_roster_cursor == 3) g_highlighted_slot = 1;
            } else if (pad_pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) {
                g_roster_cursor = (g_roster_cursor + 3) % 4;
                g_selector_timer = 6.0;
                if (g_roster_cursor == 2) g_highlighted_slot = 0;
                else if (g_roster_cursor == 3) g_highlighted_slot = 1;
            }

            if (pad_pressed & XINPUT_GAMEPAD_A) {
                g_selector_timer = 0.0;
                if (g_roster_cursor == 2) handle_slot_select(0);
                else if (g_roster_cursor == 3) handle_slot_select(1);
                else g_mgr.request_return_to_story();
            } else if ((pad_pressed & XINPUT_GAMEPAD_Y) && g_roster_cursor >= 2) {
                g_selector_timer = 0.0;
                if (g_mgr.is_slot_initialized(g_highlighted_slot)) g_mgr.toggle_partner(g_highlighted_slot);
                else handle_slot_select(g_highlighted_slot);
            } else if (pad_pressed & XINPUT_GAMEPAD_B) {
                g_selector_timer = 0.0;
            }
        }
    }
}

} // namespace

VISE_PLUGIN_START_EARLY(const vise_target_image_info_v1* image) {
    if (image && image->base_address) {
        wheel_hooks_set_base(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(image->base_address)));
    }
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    constexpr uint32_t kAbi11TableSize = 88;
    if (!host || !info) return VISE_ERR_INVALID_ARG;
    if (host->abi_major != VISE_ABI_MAJOR || host->abi_minor < 1 || host->size < kAbi11TableSize) {
        return VISE_ERR_ABI_MISMATCH;
    }
    const vise_status_t st = vise::fill_info(info, kModName, kModVersion, "Community");
    if (st != VISE_OK) return st;
    if (info->abi_minor > host->abi_minor) info->abi_minor = host->abi_minor;

    g_host = host;
    g_stopping.store(false, std::memory_order_release);

    if (host->abi_minor >= 2 && host->target_image) {
        vise_target_image_info_v1 img{};
        img.size = sizeof(img);
        if (host->target_image(host->ctx, &img) == VISE_OK && img.base_address) {
            wheel_hooks_set_base(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(img.base_address)));
        }
    }

    const std::wstring data_dir = module_dir(g_self) + L"\\extra-characters";
    CreateDirectoryW(data_dir.c_str(), nullptr);
    {
        std::lock_guard<std::mutex> lk(g_log_mx);
        g_log_file = _wfopen((data_dir + L"\\extra_characters.log").c_str(), L"a");
    }

    logf("xchar: starting Extra Character Slots Mod v%s (2 extra slots max)", kModVersion);
    g_mgr.init(host, data_dir, logf);
    g_portraits.init(host, data_dir + L"\\portraits", logf);
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        if (g_portraits.get(i)) g_mgr.portrait_done(i);
    }

    if (host->abi_minor >= 3 && host->subscribe_event) {
        host->subscribe_event(host->ctx, to_sv("xchar:set_slot"), &on_ev_set_slot, nullptr, &g_ev_set_slot);
        host->subscribe_event(host->ctx, to_sv("xchar:switch"), &on_ev_switch, nullptr, &g_ev_switch);
        host->subscribe_event(host->ctx, to_sv("xchar:partner"), &on_ev_partner, nullptr, &g_ev_partner);
        host->subscribe_event(host->ctx, to_sv("xchar:editing"), &on_ev_editing, nullptr, &g_ev_editing);
        host->subscribe_event(host->ctx, to_sv("xchar:ping"), &on_ev_ping, nullptr, &g_ev_ping);
        emit_ready_event();
    }
    if (host->register_tick) {
        host->register_tick(host->ctx, &vise_tick_cb, nullptr, &g_tick_handle);
    }
    if (host->abi_minor >= 4 && host->register_hud) {
        host->register_hud(host->ctx, &vise_hud_cb, nullptr, &g_hud_handle);
    }
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    g_stopping.store(true, std::memory_order_release);
    if (host && host->abi_minor >= 3 && host->unsubscribe_event) {
        if (g_ev_set_slot.id) { host->unsubscribe_event(host->ctx, g_ev_set_slot); g_ev_set_slot = {}; }
        if (g_ev_switch.id)   { host->unsubscribe_event(host->ctx, g_ev_switch);   g_ev_switch = {}; }
        if (g_ev_partner.id)  { host->unsubscribe_event(host->ctx, g_ev_partner);  g_ev_partner = {}; }
        if (g_ev_ping.id)     { host->unsubscribe_event(host->ctx, g_ev_ping);     g_ev_ping = {}; }
    }
    if (host && host->unregister_hud && g_hud_handle.id != 0) {
        host->unregister_hud(host->ctx, g_hud_handle);
        g_hud_handle = {};
    }
    if (host && host->unregister_tick && g_tick_handle.id != 0) {
        host->unregister_tick(host->ctx, g_tick_handle);
        g_tick_handle = {};
    }
    if (host && host->unsubscribe_event && g_ev_editing.id != 0) host->unsubscribe_event(host->ctx, g_ev_editing);
    g_portraits.stop();
    g_mgr.shutdown();
    wheel_hooks_shutdown();
    std::lock_guard<std::mutex> lk(g_log_mx);
    if (g_log_file) {
        std::fclose(g_log_file);
        g_log_file = nullptr;
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        g_self = module;
    }
    return TRUE;
}
