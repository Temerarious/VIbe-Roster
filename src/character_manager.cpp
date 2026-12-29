#include "character_manager.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <vector>

namespace xchar {
namespace {

vise_str_view_t make_sv(const char* s) {
    return vise_str_view_t{s ? s : "", s ? std::strlen(s) : 0};
}

vise_native_ctx_v1 invoke_ctx(const vise_host_api_v1* host, uint64_t hash, const uint64_t* args, uint32_t argc) {
    vise_native_ctx_v1 ctx{};
    ctx.size = sizeof(ctx);
    ctx.arg_count = argc;
    for (uint32_t i = 0; i < argc && i < VISE_NATIVE_MAX_ARGS; ++i) {
        ctx.args[i] = args[i];
    }
    if (host && host->invoke_native && hash != 0) {
        host->invoke_native(host->ctx, hash, &ctx);
    }
    return ctx;
}

uint64_t invoke_u64(const vise_host_api_v1* host, uint64_t hash, const uint64_t* args, uint32_t argc) {
    const auto ctx = invoke_ctx(host, hash, args, argc);
    return ctx.return_count > 0 ? ctx.returns[0] : 0;
}

uint64_t f32_bits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, 4);
    return static_cast<uint64_t>(u);
}

uint64_t pack_f32_pair(float a, float b) {
    uint32_t ua = 0, ub = 0;
    std::memcpy(&ua, &a, 4);
    std::memcpy(&ub, &b, 4);
    return static_cast<uint64_t>(ua) | (static_cast<uint64_t>(ub) << 32);
}

float bits_f32(uint32_t u) {
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

bool file_exists_w(const std::wstring& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), n);
    return out;
}

std::wstring parent_dir_w(const std::wstring& p) {
    const auto sep = p.find_last_of(L"\\/");
    return sep == std::wstring::npos ? L"." : p.substr(0, sep);
}

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 16);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::vector<std::wstring> list_modmee_files_in(const std::wstring& dir) {
    std::vector<std::wstring> found;
    const wchar_t* patterns[2] = {L"\\*.mmchar", L"\\*.txt"};
    for (const wchar_t* pat : patterns) {
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((dir + pat).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                found.push_back(dir + L"\\" + fd.cFileName);
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(found.begin(), found.end());
    return found;
}

std::wstring get_documents_modmee_dir() {
    wchar_t prof[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::wstring(prof, n) + L"\\Documents\\Modmee\\Characters";
    }
    return {};
}

uint64_t resolve_one(const vise_host_api_v1* host, const char* name, uint64_t fallback = 0) {
    if (host && host->resolve_native_name) {
        uint64_t h = 0;
        if (host->resolve_native_name(host->ctx, make_sv(name), &h) == VISE_OK && h != 0) {
            return h;
        }
    }
    return fallback;
}

} // namespace

void CharacterManager::resolve_natives() {
    if (nat_.resolved || !host_) return;
    nat_.player_ped_id               = resolve_one(host_, "PLAYER::PLAYER_PED_ID");
    nat_.change_player_to_ped        = resolve_one(host_, "PLAYER::_CHANGE_PLAYER_TO_PED", 0x0AB768C90340657CULL);
    nat_.change_player_perschar_async = resolve_one(host_, "PLAYER::_CHANGE_PLAYER_PERSCHAR_ASYNC", 0xA0A1CFBB9A79C349ULL);
    nat_.get_player_character_hash   = resolve_one(host_, "PLAYER::_GET_PLAYER_CHARACTER_HASH", 0x6BB683FC651CCE47ULL);
    nat_.is_perschar_ready           = resolve_one(host_, "PERSCHAR::_IS_PERSISTENT_CHARACTER_ENTITY_READY", 0xCD0642905E055F22ULL);
    nat_.query_perschar              = resolve_one(host_, "PERSCHAR::_QUERY_PERSCHAR_INDEX_FROM_HASH", 0xCFF4391AEED220A9ULL);
    nat_.get_perschar_ped            = resolve_one(host_, "PERSCHAR::_GET_PERSCHAR_PED_INDEX", 0x9351E011CE38F58EULL);
    nat_.set_partner_ped             = resolve_one(host_, "PLAYER::_SET_PARTNER_PLAYER_PED", 0x105DBD64EA6217F7ULL);
    nat_.set_switch_partner_active   = resolve_one(host_, "PLAYER::_SET_IS_SWITCH_PARTNER_ACTIVE", 0x9A6A856B3A41D3ABULL);
    nat_.request_model               = resolve_one(host_, "STREAMING::REQUEST_MODEL");
    nat_.has_model_loaded            = resolve_one(host_, "STREAMING::HAS_MODEL_LOADED");
    nat_.release_model               = resolve_one(host_, "STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED");
    nat_.vise_create_ped             = resolve_one(host_, "VISE::_CREATE_PED");
    nat_.get_closest_ped             = resolve_one(host_, "PED::GET_CLOSEST_PED");
    nat_.does_entity_exist           = resolve_one(host_, "ENTITY::DOES_ENTITY_EXIST");
    nat_.get_entity_model            = resolve_one(host_, "ENTITY::GET_ENTITY_MODEL");
    nat_.get_entity_coords           = resolve_one(host_, "ENTITY::GET_ENTITY_COORDS");
    nat_.get_entity_heading          = resolve_one(host_, "ENTITY::GET_ENTITY_HEADING");
    nat_.set_entity_coords_no_offset = resolve_one(host_, "ENTITY::SET_ENTITY_COORDS_NO_OFFSET");
    nat_.set_entity_heading          = resolve_one(host_, "ENTITY::SET_ENTITY_HEADING");
    nat_.set_entity_visible          = resolve_one(host_, "ENTITY::SET_ENTITY_VISIBLE");
    nat_.set_entity_alpha            = resolve_one(host_, "ENTITY::SET_ENTITY_ALPHA");
    nat_.place_on_ground             = resolve_one(host_, "ENTITY::PLACE_ENTITY_ON_GROUND_PROPERLY");
    nat_.set_entity_collision        = resolve_one(host_, "ENTITY::SET_ENTITY_COLLISION");
    nat_.freeze_entity_position      = resolve_one(host_, "ENTITY::FREEZE_ENTITY_POSITION");
    nat_.set_entity_invincible       = resolve_one(host_, "ENTITY::SET_ENTITY_INVINCIBLE");
    nat_.set_entity_as_mission       = resolve_one(host_, "ENTITY::SET_ENTITY_AS_MISSION_ENTITY");
    nat_.delete_ped                  = resolve_one(host_, "PED::DELETE_PED");
    nat_.delete_entity               = resolve_one(host_, "ENTITY::DELETE_ENTITY");
    nat_.set_blocking_events         = resolve_one(host_, "PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS");
    nat_.clear_ped_tasks_imm         = resolve_one(host_, "TASK::CLEAR_PED_TASKS_IMMEDIATELY");
    nat_.task_follow_offset          = resolve_one(host_, "TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY");
    nat_.is_ped_in_any_vehicle       = resolve_one(host_, "PED::IS_PED_IN_ANY_VEHICLE");
    nat_.get_vehicle_ped_is_in       = resolve_one(host_, "PED::GET_VEHICLE_PED_IS_USING", 0xE5D157829F6B52FEULL); // this build has no GET_VEHICLE_PED_IS_IN
    nat_.set_ped_into_vehicle        = resolve_one(host_, "PED::SET_PED_INTO_VEHICLE");
    nat_.get_entity_speed            = resolve_one(host_, "ENTITY::GET_ENTITY_SPEED");
    nat_.set_drive_task_cruise_speed = resolve_one(host_, "TASK::SET_DRIVE_TASK_CRUISE_SPEED");
    nat_.set_follow_ped_cam_mode     = resolve_one(host_, "CAMERA::SET_FOLLOW_PED_CAM_VIEW_MODE");

    if (nat_.player_ped_id != 0 && nat_.vise_create_ped != 0) {
        nat_.resolved = true;
        if (log_) {
            log_("xchar: resolved title build 1.0.2.1 natives (PLAYER_PED_ID=0x%llX, VISE::_CREATE_PED=0x%llX, CHANGE_PLAYER=0x%llX)",
                 static_cast<unsigned long long>(nat_.player_ped_id),
                 static_cast<unsigned long long>(nat_.vise_create_ped),
                 static_cast<unsigned long long>(nat_.change_player_to_ped));
        }
    }
}

void CharacterManager::init(const vise_host_api_v1* host, const std::wstring& data_dir, LogFn log) {
    host_ = host;
    data_dir_ = data_dir;
    plugins_dir_ = parent_dir_w(data_dir);
    log_ = log;
    ini_path_ = data_dir_ + L"\\extra_characters.ini";
    CreateDirectoryW(data_dir_.c_str(), nullptr);
    CreateDirectoryW((data_dir_ + L"\\slots").c_str(), nullptr);

    resolve_natives();
    load_or_create_config();
    discover_modmee_files();

    wheel_hooks_set_custom_hashes(
        joaat32("xchar_slot_3"),
        joaat32("xchar_slot_4"));

    if (log_) {
        log_("xchar: initialized 2 extra slots: Slot 3='%s' (model=%s, enabled=%d, lines=%zu), Slot 4='%s' (model=%s, enabled=%d, lines=%zu)",
             slots_[0].display_name.c_str(), slots_[0].model_name.c_str(), slots_[0].enabled ? 1 : 0, slots_[0].body_lines.size(),
             slots_[1].display_name.c_str(), slots_[1].model_name.c_str(), slots_[1].enabled ? 1 : 0, slots_[1].body_lines.size());
    }
}

void CharacterManager::shutdown() {
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        if (leased_models_[i] != 0) {
            emit_body_lease(leased_models_[i], "", false);
            leased_models_[i] = 0;
        }
    }
    // No player swap here: shutdown is not on the game's script thread, where a swap has to run.
    save_slots_ini(ini_path_, slots_);
}

void CharacterManager::load_or_create_config() {
    if (!load_slots_ini(ini_path_, slots_)) {
        slots_[0].slot_number = 3;
        slots_[0].enabled = true;
        slots_[0].source = CharacterSource::DirectModel;
        slots_[0].display_name = "Stand-In 3";
        slots_[0].model_name = kStandInSlot3Model;
        slots_[0].model_hash = model_hash64(kStandInSlot3Model);
        slots_[0].sex = "male";

        slots_[1].slot_number = 4;
        slots_[1].enabled = true;
        slots_[1].source = CharacterSource::DirectModel;
        slots_[1].display_name = "Stand-In 4";
        slots_[1].model_name = kStandInSlot4Model;
        slots_[1].model_hash = model_hash64(kStandInSlot4Model);
        slots_[1].sex = "female";

        save_slots_ini(ini_path_, slots_);
    } else {
        // Migrate older ambient default models to the permanent non-ambient stand-ins
        bool migrated = false;
        if (slots_[0].model_name.empty() || slots_[0].model_name == "a_m_y_skater_01") {
            slots_[0].model_name = kStandInSlot3Model;
            slots_[0].model_hash = model_hash64(kStandInSlot3Model);
            if (slots_[0].display_name == "Custom Character 1") slots_[0].display_name = "Stand-In 3";
            migrated = true;
        }
        if (slots_[1].model_name.empty() ||
            slots_[1].model_name == "a_f_y_beach_01" ||
            slots_[1].model_name == "a_f_x_aa_daywear_casual_mixed_mid_00") {
            slots_[1].model_name = kStandInSlot4Model;
            slots_[1].model_hash = model_hash64(kStandInSlot4Model);
            if (slots_[1].display_name == "Custom Character 2") slots_[1].display_name = "Stand-In 4";
            migrated = true;
        }
        if (migrated) save_slots_ini(ini_path_, slots_);
    }

    for (int i = 0; i < kMaxExtraSlots; ++i) {
        if (!slots_[i].source_path.empty()) {
            std::wstring wp = utf8_to_wide(slots_[i].source_path);
            if (!file_exists_w(wp)) {
                wp = data_dir_ + L"\\slots\\" + wp;
            }
            std::string err;
            if (file_exists_w(wp) && load_modmee_character_file(wp, slots_[i], err)) {
                if (log_) {
                    log_("xchar: Slot %d loaded Modmee character '%s' (%zu body lines)",
                         i + 3, slots_[i].display_name.c_str(), slots_[i].body_lines.size());
                }
            }
        }
    }
}

void CharacterManager::discover_modmee_files() {
    // 1) Explicit slot3.mmchar / slot3.txt and slot4.mmchar / slot4.txt in extra-characters/slots
    const wchar_t* names[2][2] = {
        {L"slot3.mmchar", L"slot3.txt"},
        {L"slot4.mmchar", L"slot4.txt"},
    };
    bool loaded[kMaxExtraSlots] = {
        !slots_[0].source_path.empty() && !slots_[0].body_lines.empty(),
        !slots_[1].source_path.empty() && !slots_[1].body_lines.empty(),
    };

    for (int i = 0; i < kMaxExtraSlots; ++i) {
        if (loaded[i]) continue;
        for (int k = 0; k < 2; ++k) {
            const std::wstring p = data_dir_ + L"\\slots\\" + names[i][k];
            if (file_exists_w(p)) {
                std::string err;
                if (load_modmee_character_file(p, slots_[i], err)) {
                    slots_[i].initialized = true;
                    loaded[i] = true;
                    if (log_) {
                        log_("xchar: auto-loaded Slot %d from %ls ('%s', %zu lines)",
                             i + 3, names[i][k], slots_[i].display_name.c_str(), slots_[i].body_lines.size());
                    }
                    break;
                }
            }
        }
    }

    // 2) Fallback: discover saved Modmee characters from plugins/modmee_saved or Documents/Modmee/Characters
    if (!loaded[0] || !loaded[1]) {
        std::vector<std::wstring> candidates = list_modmee_files_in(plugins_dir_ + L"\\modmee_saved");
        const std::wstring docs_dir = get_documents_modmee_dir();
        if (!docs_dir.empty()) {
            auto doc_files = list_modmee_files_in(docs_dir);
            candidates.insert(candidates.end(), doc_files.begin(), doc_files.end());
        }
        size_t next_cand = 0;
        for (int i = 0; i < kMaxExtraSlots && next_cand < candidates.size(); ++i) {
            if (loaded[i]) continue;
            while (next_cand < candidates.size()) {
                std::string err;
                if (load_modmee_character_file(candidates[next_cand++], slots_[i], err)) {
                    slots_[i].initialized = true;
                    loaded[i] = true;
                    if (log_) {
                        log_("xchar: discovered Modmee character for Slot %d: '%s' (%zu lines)",
                             i + 3, slots_[i].display_name.c_str(), slots_[i].body_lines.size());
                    }
                    break;
                }
            }
        }
    }
}

void CharacterManager::apply_vibe_together_slot(int extra_idx,
                                                const std::string& display_name,
                                                const std::string& model_name,
                                                uint64_t model_hash,
                                                const std::string& sex,
                                                const std::string& body_text) {
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots || model_name.empty()) return;
    auto& slot = slots_[extra_idx];
    // The slot's character is the preset itself, with everything chosen on it.
    const uint64_t mh = model_hash ? model_hash : model_hash64(model_name);

    std::vector<std::string> new_lines;
    std::istringstream in(body_text);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
        if (!line.empty() && line.rfind("height ", 0) != 0) new_lines.push_back(line);
    }

    // VIbe Together repeats this every few seconds, also when nothing changed.
    const bool new_model = resolve_model_hash(slot) != mh;
    const bool new_body = slot.body_lines != new_lines;
    const bool changed = !slot.initialized || new_model || new_body || slot.source != CharacterSource::VibeTogether ||
                         (!display_name.empty() && slot.display_name != display_name);
    // After a start the body lines come from VIbe Together again; that is no new look.
    const bool same_look = !new_model && slot.initialized && slot.source != CharacterSource::VibeTogether;
    if (changed) {
        slot.slot_number = extra_idx + 3;
        slot.enabled = true;
        slot.initialized = true;
        slot.source = CharacterSource::VibeTogether;
        slot.source_path.clear();
        slot.model_name = model_name;
        slot.model_hash = mh;
        slot.sex = sex;
        if (!display_name.empty()) slot.display_name = display_name;
        slot.body_lines = std::move(new_lines);
        save_slots_ini(ini_path_, slots_);
        if ((new_model || new_body) && !same_look) {
            portrait_due_[extra_idx] = true;
            still_for_ = 0.0;
        }
        if (new_model) model_changed_[extra_idx] = 0.7; // made anew once the choice has settled
        else update_appearance_leases(0.0, true);
        if (log_) {
            log_("xchar: Slot %d is now '%s' (%s, %zu body lines)", extra_idx + 3, slot.display_name.c_str(),
                 slot.model_name.c_str(), slot.body_lines.size());
        }
    }
    if (await_look_ == extra_idx) {
        await_look_ = -1;
        request_switch_to_extra(extra_idx);
    }
}

// A slot's character that is in the world is made anew when another preset was chosen for it.
void CharacterManager::apply_changed_models(double dt) {
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        if (model_changed_[i] < 0.0) continue;
        model_changed_[i] -= dt;
        if (model_changed_[i] >= 0.0) continue;
        if (spawn_stage_ != SpawnStage::Idle || story_return_wait_ >= 0.0) {
            model_changed_[i] = 0.2;
            continue;
        }
        const bool active = active_slot_ == (i == 0 ? ActiveSlot::Slot3 : ActiveSlot::Slot4);
        if (active) {
            spawn_for_switch(i);
        } else if (partner_idx_ == i) {
            split_up_partner();
            meet_up_partner(i);
        }
    }
}

bool CharacterManager::portrait_spot(int& slot, float& x, float& y, float& z, float& heading) const {
    if (active_slot_ == ActiveSlot::Story || still_for_ < 2.5) return false;
    slot = active_slot_ == ActiveSlot::Slot3 ? 0 : 1;
    return portrait_due_[slot] && slots_[slot].initialized && get_entity_pos_heading(get_player_ped(), x, y, z, heading);
}

uint64_t CharacterManager::resolve_model_hash(const CharacterSlotConfig& cfg) const {
    if (cfg.model_hash != 0) return cfg.model_hash;
    if (!cfg.model_name.empty()) return model_hash64(cfg.model_name);
    return model_hash64(cfg.slot_number == 4 ? kStandInSlot4Model : kStandInSlot3Model);
}

EntityHandle CharacterManager::get_player_ped() const {
    const auto ctx = invoke_ctx(host_, nat_.player_ped_id, nullptr, 0);
    if (ctx.return_count >= 2) return EntityHandle{ctx.returns[0], ctx.returns[1]};
    if (ctx.return_count == 1) return EntityHandle{ctx.returns[0], 0};
    return {};
}

bool CharacterManager::entity_exists(EntityHandle ped) const {
    if (!ped.valid()) return false;
    uint64_t args[2] = {ped.lo, ped.hi};
    return invoke_u64(host_, nat_.does_entity_exist, args, 2) != 0;
}

bool CharacterManager::get_entity_pos_heading(EntityHandle ped, float& x, float& y, float& z, float& h) const {
    if (!ped.valid()) return false;
    uint64_t args[3] = {ped.lo, ped.hi, 1};
    const auto pos = invoke_ctx(host_, nat_.get_entity_coords, args, 3);
    if (pos.return_count >= 2) {
        x = bits_f32(static_cast<uint32_t>(pos.returns[0] & 0xFFFFFFFFULL));
        y = bits_f32(static_cast<uint32_t>((pos.returns[0] >> 32) & 0xFFFFFFFFULL));
        z = bits_f32(static_cast<uint32_t>(pos.returns[1] & 0xFFFFFFFFULL));
    } else {
        return false;
    }
    uint64_t hargs[2] = {ped.lo, ped.hi};
    const auto hd = invoke_ctx(host_, nat_.get_entity_heading, hargs, 2);
    h = hd.return_count >= 1 ? bits_f32(static_cast<uint32_t>(hd.returns[0] & 0xFFFFFFFFULL)) : 0.0f;
    return true;
}

EntityHandle CharacterManager::find_spawned_ped(float x, float y, float z, uint64_t target_hash, EntityHandle player_ped) const {
    if (!nat_.get_closest_ped || !nat_.get_entity_model) return {};
    EntityHandle out_ped{};
    // PED::GET_CLOSEST_PED("v3,f32,b,b,buf,b,b,b,b->b")
    uint64_t args[10] = {
        pack_f32_pair(x, y),
        f32_bits(z),
        f32_bits(8.0f),
        1, // p4
        1, // p5
        reinterpret_cast<uint64_t>(&out_ped),
        0,
        0,
        0,
        0,
    };
    if (!invoke_u64(host_, nat_.get_closest_ped, args, 10)) return {};
    if (!out_ped.valid() || out_ped == player_ped) return {};

    uint64_t margs[2] = {out_ped.lo, out_ped.hi};
    const uint64_t found_model = invoke_u64(host_, nat_.get_entity_model, margs, 2);
    if (found_model != target_hash) return {};
    return out_ped;
}

void CharacterManager::emit_body_lease(uint64_t model_hash, const std::string& body_text, bool is_player) {
    if (!host_ || host_->abi_minor < 3 || !host_->emit_event || !model_hash) return;
    char hex_buf[24]{};
    std::snprintf(hex_buf, sizeof(hex_buf), "0x%016llX", static_cast<unsigned long long>(model_hash));
    std::string json = "{\"model\":\"";
    json += hex_buf;
    json += "\",\"body\":\"";
    json += json_escape(body_text);
    json += "\",\"player\":";
    json += is_player ? "true" : "false";
    json += "}";
    const char* ev_name = "vibe_together:body";
    host_->emit_event(host_->ctx, make_sv(ev_name),
                      vise_str_view_t{json.data(), json.size()},
                      VISE_EVENT_EMIT_NONE);
}

void CharacterManager::update_appearance_leases(double dt, bool force) {
    body_lease_timer_ -= dt;
    if (!force && body_lease_timer_ > 0.0) return;
    body_lease_timer_ = 5.0; // VIbe Together / Modmee 5-second lease refresh

    for (int i = 0; i < kMaxExtraSlots; ++i) {
        const bool is_player = (i == 0 && active_slot_ == ActiveSlot::Slot3) ||
                               (i == 1 && active_slot_ == ActiveSlot::Slot4);
        const bool is_partner = (partner_idx_ == i && extra_ped_[i].valid());
        const bool active = is_player || is_partner;

        if (active && !slots_[i].body_lines.empty()) {
            const uint64_t mh = resolve_model_hash(slots_[i]);
            if (mh) {
                emit_body_lease(mh, join_body_lines(slots_[i].body_lines), is_player);
                leased_models_[i] = mh;
            }
        } else if (leased_models_[i] != 0) {
            emit_body_lease(leased_models_[i], "", false);
            leased_models_[i] = 0;
        }
    }
}

void CharacterManager::configure_visible_ped(EntityHandle ped, bool snap_ground) {
    if (!ped.valid()) return;
    // title build 1.0.2.1 async-spawned peds arrive hidden by default — force visible + full alpha!
    uint64_t vis[3] = {ped.lo, ped.hi, 1};
    invoke_u64(host_, nat_.set_entity_visible, vis, 3);
    if (nat_.set_entity_alpha) {
        uint64_t alpha[4] = {ped.lo, ped.hi, 255, 0};
        invoke_u64(host_, nat_.set_entity_alpha, alpha, 4);
    }
    uint64_t col[4] = {ped.lo, ped.hi, 1, 1};
    invoke_u64(host_, nat_.set_entity_collision, col, 4);
    uint64_t mission[4] = {ped.lo, ped.hi, 1, 1};
    invoke_u64(host_, nat_.set_entity_as_mission, mission, 4);
    uint64_t off[3] = {ped.lo, ped.hi, 0};
    invoke_u64(host_, nat_.freeze_entity_position, off, 3);
    invoke_u64(host_, nat_.set_entity_invincible, off, 3);
    invoke_u64(host_, nat_.set_blocking_events, off, 3);
    if (snap_ground && nat_.place_on_ground) {
        uint64_t gargs[3] = {ped.lo, ped.hi, 0};
        invoke_u64(host_, nat_.place_on_ground, gargs, 3);
    }
}

void CharacterManager::force_third_person_camera() {
    uint64_t mode = 1; // 3rd-person medium (prevents 1st-person lock after ped switch)
    if (nat_.set_follow_ped_cam_mode) {
        invoke_u64(host_, nat_.set_follow_ped_cam_mode, &mode, 1);
    }
}

// The vehicle a ped sits in, or nothing.
EntityHandle CharacterManager::vehicle_of(EntityHandle ped) const {
    if (!ped.valid() || !nat_.is_ped_in_any_vehicle || !nat_.get_vehicle_ped_is_in) return {};
    uint64_t in_args[3] = {ped.lo, ped.hi, 0};
    if (!invoke_u64(host_, nat_.is_ped_in_any_vehicle, in_args, 3)) return {};
    uint64_t of_args[2] = {ped.lo, ped.hi};
    const auto ctx = invoke_ctx(host_, nat_.get_vehicle_ped_is_in, of_args, 2);
    return ctx.return_count >= 2 ? EntityHandle{ctx.returns[0], ctx.returns[1]} : EntityHandle{};
}

void CharacterManager::take_driver_seat(EntityHandle ped, EntityHandle vehicle) {
    if (!ped.valid() || !vehicle.valid() || !nat_.set_ped_into_vehicle) return;
    uint64_t args[5] = {ped.lo, ped.hi, vehicle.lo, vehicle.hi, static_cast<uint64_t>(-1)};
    invoke_u64(host_, nat_.set_ped_into_vehicle, args, 5);
}

// Called just before the player leaves the story protagonist for a slot.
void CharacterManager::remember_story(EntityHandle ped) {
    story_ped_ = ped;
    get_entity_pos_heading(ped, story_x_, story_y_, story_z_, story_h_);
    uint64_t player = 0;
    const auto who = static_cast<uint32_t>(invoke_u64(host_, nat_.get_player_character_hash, &player, 1));
    if (who) story_char_ = who;
}

// The protagonist's ped as the game itself has it now, or nothing when he or she is not in the world.
EntityHandle CharacterManager::live_story_ped() const {
    if (!story_char_) return {};
    uint64_t who = story_char_;
    if (!invoke_u64(host_, nat_.is_perschar_ready, &who, 1)) return {};
    const auto pc = invoke_ctx(host_, nat_.query_perschar, &who, 1);
    if (pc.return_count < 2 || !(pc.returns[0] | pc.returns[1])) return {};
    uint64_t args[2] = {pc.returns[0], pc.returns[1]};
    const auto ped = invoke_ctx(host_, nat_.get_perschar_ped, args, 2);
    return ped.return_count >= 2 ? EntityHandle{ped.returns[0], ped.returns[1]} : EntityHandle{};
}

void CharacterManager::delete_ped(EntityHandle ped) {
    if (!ped.valid()) return;
    if (nat_.clear_ped_tasks_imm) {
        uint64_t targs[4] = {ped.lo, ped.hi, 0, 0};
        invoke_u64(host_, nat_.clear_ped_tasks_imm, targs, 4);
    }
    uint64_t margs[4] = {ped.lo, ped.hi, 1, 1};
    invoke_u64(host_, nat_.set_entity_as_mission, margs, 4);
    EntityHandle copy = ped;
    uint64_t arg = reinterpret_cast<uint64_t>(&copy);
    if (nat_.delete_ped) {
        invoke_u64(host_, nat_.delete_ped, &arg, 1);
    } else if (nat_.delete_entity) {
        invoke_u64(host_, nat_.delete_entity, &arg, 1);
    }
}

void CharacterManager::park_ped(EntityHandle ped) {
    if (!ped.valid()) return;
    // Clear tasks FIRST so the parked character exits any driving task and cannot drive away!
    if (nat_.clear_ped_tasks_imm) {
        uint64_t targs[4] = {ped.lo, ped.hi, 0, 0};
        invoke_u64(host_, nat_.clear_ped_tasks_imm, targs, 4);
    }
    uint64_t a4[4] = {ped.lo, ped.hi, 1, 1};
    invoke_u64(host_, nat_.set_entity_as_mission, a4, 4);
    uint64_t a3[3] = {ped.lo, ped.hi, 1};
    invoke_u64(host_, nat_.set_blocking_events, a3, 3);
    invoke_u64(host_, nat_.set_entity_invincible, a3, 3);
    invoke_u64(host_, nat_.freeze_entity_position, a3, 3);
    uint64_t col[4] = {ped.lo, ped.hi, 0, 0};
    invoke_u64(host_, nat_.set_entity_collision, col, 4);
    uint64_t vis[3] = {ped.lo, ped.hi, 0};
    invoke_u64(host_, nat_.set_entity_visible, vis, 3);
}

void CharacterManager::unpark_ped(EntityHandle ped, float x, float y, float z, float h) {
    if (!ped.valid()) return;
    if (nat_.clear_ped_tasks_imm) {
        uint64_t targs[4] = {ped.lo, ped.hi, 0, 0};
        invoke_u64(host_, nat_.clear_ped_tasks_imm, targs, 4);
    }
    // ENTITY::SET_ENTITY_COORDS_NO_OFFSET("h,v3,b,b,b,f32->") -> 8 slots
    uint64_t coords[8] = {
        ped.lo, ped.hi,
        pack_f32_pair(x, y), f32_bits(z),
        0, 0, 0,
        f32_bits(-1.0f)
    };
    invoke_u64(host_, nat_.set_entity_coords_no_offset, coords, 8);
    uint64_t hd[3] = {ped.lo, ped.hi, f32_bits(h)};
    invoke_u64(host_, nat_.set_entity_heading, hd, 3);
    configure_visible_ped(ped, false);
}

bool CharacterManager::is_slot_initialized(int extra_idx) const {
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots) return true;
    return slots_[extra_idx].initialized;
}

void CharacterManager::complete_slot_setup_load_preset(int extra_idx) {
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots) return;
    discover_modmee_files(); // sets the slot up when there is a saved character file for it
    if (slots_[extra_idx].initialized) {
        save_slots_ini(ini_path_, slots_);
        request_switch_to_extra(extra_idx);
        return;
    }
    // VIbe Together shows its saved looks; the switch follows once one is chosen.
    await_look_ = extra_idx;
    if (host_ && host_->abi_minor >= 3 && host_->emit_event) {
        char payload[64]{};
        std::snprintf(payload, sizeof(payload), "{\"slot\":%d}", extra_idx + 3);
        host_->emit_event(host_->ctx, make_sv("xchar:open_presets"), make_sv(payload), VISE_EVENT_EMIT_NONE);
    }
    if (log_) log_("xchar: Slot %d waits for a preset", extra_idx + 3);
}

void CharacterManager::complete_slot_setup_model_new(int extra_idx) {
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots) return;
    auto& slot = slots_[extra_idx];
    const char* standin = (extra_idx == 0) ? kStandInSlot3Model : kStandInSlot4Model;
    slot.model_name = standin;
    slot.model_hash = model_hash64(standin);
    slot.sex = (extra_idx == 0) ? "male" : "female";
    slot.body_lines.clear();
    slot.source_path.clear();
    slot.source = CharacterSource::DirectModel;
    slot.initialized = true;
    save_slots_ini(ini_path_, slots_);

    if (host_ && host_->abi_minor >= 3 && host_->emit_event) {
        char payload[128]{};
        std::snprintf(payload, sizeof(payload), "{\"slot\":%d,\"model\":\"%s\"}",
                      extra_idx + 3, slot.model_name.c_str());
        host_->emit_event(host_->ctx, make_sv("xchar:open_creator"), make_sv(payload), VISE_EVENT_EMIT_NONE);
    }
    if (log_) log_("xchar: Slot %d first-time setup -> Model New Character (%s)", extra_idx + 3, standin);
    request_switch_to_extra(extra_idx);
}

void CharacterManager::request_switch_to_extra(int extra_idx) {
    resolve_natives();
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots) return;
    if (!slots_[extra_idx].enabled || story_return_wait_ >= 0.0) return;
    if ((extra_idx == 0 && active_slot_ == ActiveSlot::Slot3) ||
        (extra_idx == 1 && active_slot_ == ActiveSlot::Slot4)) {
        return;
    }

    // Instant handoff if this slot is already spawned as the active partner!
    if (partner_idx_ == extra_idx && entity_exists(extra_ped_[extra_idx])) {
        const EntityHandle cur_ped = get_player_ped();
        if (active_slot_ == ActiveSlot::Story && cur_ped.valid()) {
            remember_story(cur_ped);
        }
        const EntityHandle target = extra_ped_[extra_idx];
        // PLAYER::_CHANGE_PLAYER_TO_PED("i32,h,b,b,b->b") -> 6 slots
        uint64_t take_args[6] = {0, target.lo, target.hi, 0, 0, 0};
        if (invoke_u64(host_, nat_.change_player_to_ped, take_args, 6)) {
            const EntityHandle veh = vehicle_of(cur_ped);
            if (cur_ped.valid() && cur_ped != target) {
                if (cur_ped == story_ped_) {
                    park_ped(cur_ped);
                } else {
                    delete_ped(cur_ped);
                    for (EntityHandle& e : extra_ped_) {
                        if (e == cur_ped) e = {};
                    }
                }
            }
            configure_visible_ped(target, !veh.valid());
            take_driver_seat(target, veh);
            force_third_person_camera();
            partner_idx_ = -1;
            uint64_t zero2[2] = {0, 0};
            invoke_u64(host_, nat_.set_partner_ped, zero2, 2);
            uint64_t zero1 = 0;
            invoke_u64(host_, nat_.set_switch_partner_active, &zero1, 1);
            active_slot_ = (extra_idx == 0) ? ActiveSlot::Slot3 : ActiveSlot::Slot4;
            update_appearance_leases(0.0, true);
            if (log_) log_("xchar: instant partner handoff to Slot %d ('%s')",
                           extra_idx + 3, slots_[extra_idx].display_name.c_str());
            return;
        }
    }

    spawn_for_switch(extra_idx);
}

void CharacterManager::spawn_for_switch(int extra_idx) {
    const uint64_t mh = resolve_model_hash(slots_[extra_idx]);
    if (!mh) return;
    model_changed_[extra_idx] = -1.0; // this makes the newest one
    await_look_ = -1;
    still_for_ = 0.0;
    pending_switch_idx_ = extra_idx;
    pending_partner_idx_ = -1;
    pending_model_hash_ = mh;
    spawn_stage_ = SpawnStage::WaitingModel;
    spawn_elapsed_ = 0.0;
    invoke_u64(host_, nat_.request_model, &mh, 1);
    if (log_) log_("xchar: requesting switch to Slot %d ('%s', model=0x%016llX)",
                   extra_idx + 3, slots_[extra_idx].display_name.c_str(),
                   static_cast<unsigned long long>(mh));
}

void CharacterManager::request_return_to_story() {
    resolve_natives();
    if (active_slot_ == ActiveSlot::Story || story_return_wait_ >= 0.0) return;
    // A slot still being made must not take over after this.
    spawn_stage_ = SpawnStage::Idle;
    pending_switch_idx_ = -1;

    const EntityHandle cur_ped = get_player_ped();
    const EntityHandle veh = vehicle_of(cur_ped);

    EntityHandle story = story_ped_;
    if (!entity_exists(story)) story = live_story_ped();
    if (entity_exists(story)) {
        float px = story_x_, py = story_y_, pz = story_z_, ph = story_h_;
        if (cur_ped.valid()) get_entity_pos_heading(cur_ped, px, py, pz, ph);
        story_ped_ = story;
        unpark_ped(story, px, py, pz, ph);
        uint64_t args[6] = {0, story.lo, story.hi, 0, 0, 0};
        if (invoke_u64(host_, nat_.change_player_to_ped, args, 6)) {
            finish_story_return(cur_ped, veh);
            return;
        }
    }

    // The game took the protagonist's ped away meanwhile: have it bring the same protagonist back.
    if (!story_char_) {
        if (log_) log_("xchar: cannot return, the story protagonist is not known");
        return;
    }
    uint64_t args[6] = {story_char_, 0, 0, 0, 0, 0}; // the last one is a script resource and must be 0
    invoke_u64(host_, nat_.change_player_perschar_async, args, 6);
    story_return_wait_ = 0.0;
    story_return_old_ = cur_ped;
    story_return_vehicle_ = veh;
    if (log_) log_("xchar: asking the game to bring the story protagonist back (0x%08X)", story_char_);
}

void CharacterManager::finish_story_return(EntityHandle old_ped, EntityHandle vehicle) {
    const EntityHandle now = get_player_ped();
    active_slot_ = ActiveSlot::Story;
    story_return_wait_ = -1.0;
    if (old_ped.valid() && old_ped != now) {
        delete_ped(old_ped);
        for (EntityHandle& e : extra_ped_) {
            if (e == old_ped) e = {};
        }
    }
    configure_visible_ped(now, !vehicle.valid());
    take_driver_seat(now, vehicle);
    force_third_person_camera();
    update_appearance_leases(0.0, true);
    if (log_) log_("xchar: returned control to story protagonist");
}

void CharacterManager::process_story_return(double dt) {
    if (story_return_wait_ < 0.0) return;
    story_return_wait_ += dt;
    const EntityHandle now = get_player_ped();
    if (now.valid() && now != story_return_old_) {
        story_ped_ = now;
        finish_story_return(story_return_old_, story_return_vehicle_);
    } else if (story_return_wait_ > 15.0) {
        story_return_wait_ = -1.0; // still the slot's character; the player can try again
        if (log_) log_("xchar: the game did not bring the story protagonist back");
    }
}

void CharacterManager::split_up_partner() {
    resolve_natives();
    if (partner_idx_ < 0) return;
    const int idx = partner_idx_;
    if (extra_ped_[idx].valid()) {
        uint64_t zero2[2] = {0, 0};
        invoke_u64(host_, nat_.set_partner_ped, zero2, 2);
        uint64_t zero1 = 0;
        invoke_u64(host_, nat_.set_switch_partner_active, &zero1, 1);
        delete_ped(extra_ped_[idx]);
        extra_ped_[idx] = {};
    }
    partner_idx_ = -1;
    partner_fast_drive_ = false;
    holding_hands_ = false;
    update_appearance_leases(0.0, true);
    if (log_) log_("xchar: Split Up — dismissed Slot %d partner", idx + 3);
}

void CharacterManager::meet_up_partner(int extra_idx) {
    resolve_natives();
    if (extra_idx < 0 || extra_idx >= kMaxExtraSlots || !slots_[extra_idx].enabled) return;
    if ((extra_idx == 0 && active_slot_ == ActiveSlot::Slot3) ||
        (extra_idx == 1 && active_slot_ == ActiveSlot::Slot4)) {
        return;
    }
    if (partner_idx_ == extra_idx && entity_exists(extra_ped_[extra_idx])) {
        // Already met up with this partner
        return;
    }
    if (partner_idx_ >= 0) {
        split_up_partner();
    }
    const uint64_t mh = resolve_model_hash(slots_[extra_idx]);
    if (!mh) return;
    pending_partner_idx_ = extra_idx;
    pending_switch_idx_ = -1;
    pending_model_hash_ = mh;
    spawn_stage_ = SpawnStage::WaitingModel;
    spawn_elapsed_ = 0.0;
    invoke_u64(host_, nat_.request_model, &mh, 1);
    if (log_) log_("xchar: Meet Up — summoning Slot %d ('%s', model=0x%016llX)",
                   extra_idx + 3, slots_[extra_idx].display_name.c_str(),
                   static_cast<unsigned long long>(mh));
}

void CharacterManager::toggle_partner(int extra_idx) {
    if (partner_idx_ == extra_idx) {
        split_up_partner();
    } else {
        meet_up_partner(extra_idx);
    }
}

void CharacterManager::handle_partner_x_button() {
    resolve_natives();
    if (partner_idx_ < 0 || !extra_ped_[partner_idx_].valid()) return;
    const EntityHandle player_ped = get_player_ped();
    if (!player_ped.valid()) return;

    bool in_veh = false;
    if (nat_.is_ped_in_any_vehicle) {
        uint64_t vargs[3] = {player_ped.lo, player_ped.hi, 0};
        in_veh = invoke_u64(host_, nat_.is_ped_in_any_vehicle, vargs, 3) != 0;
    }

    float speed = 0.0f;
    if (nat_.get_entity_speed) {
        uint64_t sargs[2] = {player_ped.lo, player_ped.hi};
        const auto sctx = invoke_ctx(host_, nat_.get_entity_speed, sargs, 2);
        if (sctx.return_count >= 1) {
            speed = bits_f32(static_cast<uint32_t>(sctx.returns[0] & 0xFFFFFFFFULL));
        }
    }

    if (in_veh) {
        if (speed < 0.6f) {
            // Car is stopped -> Split Up
            split_up_partner();
        } else {
            // Driving -> toggle Speed Up / Slow Down
            partner_fast_drive_ = !partner_fast_drive_;
            const float cruise = partner_fast_drive_ ? 38.0f : 18.0f;
            if (nat_.set_drive_task_cruise_speed) {
                const EntityHandle partner = extra_ped_[partner_idx_];
                uint64_t dargs[3] = {partner.lo, partner.hi, f32_bits(cruise)};
                invoke_u64(host_, nat_.set_drive_task_cruise_speed, dargs, 3);
            }
            if (log_) log_("xchar: partner driving -> %s", partner_fast_drive_ ? "SPEED UP" : "SLOW DOWN");
        }
    }
}

void CharacterManager::set_hold_hands(bool active) {
    if (partner_idx_ < 0 || !extra_ped_[partner_idx_].valid()) {
        holding_hands_ = false;
        return;
    }
    if (!active) {
        if (holding_hands_) {
            holding_hands_ = false;
            partner_task_timer_ = 2.0; // Refresh normal follow immediately
        }
        return;
    }

    const EntityHandle player_ped = get_player_ped();
    const EntityHandle partner = extra_ped_[partner_idx_];
    if (!player_ped.valid() || !partner.valid()) {
        holding_hands_ = false;
        return;
    }

    // Must be on foot and near the partner (within 2.6m)
    if (nat_.is_ped_in_any_vehicle) {
        uint64_t vargs[3] = {player_ped.lo, player_ped.hi, 0};
        if (invoke_u64(host_, nat_.is_ped_in_any_vehicle, vargs, 3) != 0) {
            holding_hands_ = false;
            return;
        }
    }
    float px = 0, py = 0, pz = 0, ph = 0;
    float qx = 0, qy = 0, qz = 0, qh = 0;
    if (!get_entity_pos_heading(player_ped, px, py, pz, ph) ||
        !get_entity_pos_heading(partner, qx, qy, qz, qh)) {
        holding_hands_ = false;
        return;
    }
    const float dx = px - qx, dy = py - qy, dz = pz - qz;
    const float dist_sq = dx * dx + dy * dy + dz * dz;
    if (dist_sq <= 2.6f * 2.6f) {
        if (!holding_hands_) {
            holding_hands_ = true;
            partner_task_timer_ = 2.0; // Snap to side-by-side follow immediately
            if (log_) log_("xchar: Hold Hands active with Slot %d partner", partner_idx_ + 3);
        }
    } else {
        holding_hands_ = false;
    }
}

void CharacterManager::process_pending_spawn(double dt) {
    if (spawn_stage_ == SpawnStage::Idle) return;
    spawn_elapsed_ += dt;
    if (spawn_elapsed_ > 5.0) {
        if (log_) log_("xchar: timed out spawning model 0x%016llX", static_cast<unsigned long long>(pending_model_hash_));
        if (nat_.release_model && pending_model_hash_) invoke_u64(host_, nat_.release_model, &pending_model_hash_, 1);
        spawn_stage_ = SpawnStage::Idle;
        pending_switch_idx_ = -1;
        pending_partner_idx_ = -1;
        return;
    }

    const EntityHandle cur_ped = get_player_ped();
    if (!cur_ped.valid()) return;

    if (spawn_stage_ == SpawnStage::WaitingModel) {
        if (!invoke_u64(host_, nat_.has_model_loaded, &pending_model_hash_, 1)) {
            invoke_u64(host_, nat_.request_model, &pending_model_hash_, 1);
            return;
        }
        float px = 0.0f, py = 0.0f, pz = 0.0f, ph = 0.0f;
        if (!get_entity_pos_heading(cur_ped, px, py, pz, ph)) return;
        spawn_x_ = px + 1.5f;
        spawn_y_ = py;
        spawn_z_ = pz;
        spawn_h_ = ph;

        // VISE::_CREATE_PED("u64,v3,f32->i32") -> 4 slots
        uint64_t create_args[4] = {
            pending_model_hash_,
            pack_f32_pair(spawn_x_, spawn_y_),
            f32_bits(spawn_z_),
            f32_bits(spawn_h_),
        };
        if (invoke_u64(host_, nat_.vise_create_ped, create_args, 4) == 1) {
            spawn_stage_ = SpawnStage::WaitingPed;
            spawn_elapsed_ = 0.0;
        } else {
            if (log_) log_("xchar: VISE::_CREATE_PED rejected model 0x%016llX", static_cast<unsigned long long>(pending_model_hash_));
            spawn_stage_ = SpawnStage::Idle;
            pending_switch_idx_ = -1;
            pending_partner_idx_ = -1;
        }
        return;
    }

    if (spawn_stage_ == SpawnStage::WaitingPed) {
        const EntityHandle spawned = find_spawned_ped(spawn_x_, spawn_y_, spawn_z_, pending_model_hash_, cur_ped);
        if (!spawned.valid()) return;

        if (nat_.release_model && pending_model_hash_) {
            invoke_u64(host_, nat_.release_model, &pending_model_hash_, 1);
        }
        spawn_stage_ = SpawnStage::Idle;

        const EntityHandle veh = vehicle_of(cur_ped); // before anyone is moved out of it

        // CRITICAL: title build 1.0.2.1 async-spawned peds arrive hidden — make visible BEFORE switching!
        configure_visible_ped(spawned, !veh.valid());

        if (pending_switch_idx_ >= 0) {
            const int idx = pending_switch_idx_;
            pending_switch_idx_ = -1;
            if (active_slot_ == ActiveSlot::Story) remember_story(cur_ped);
            uint64_t take_args[6] = {0, spawned.lo, spawned.hi, 0, 0, 0};
            if (invoke_u64(host_, nat_.change_player_to_ped, take_args, 6)) {
                // The one left behind gets out of the seat first, so nobody unseen stays at the wheel.
                if (story_ped_.valid() && story_ped_ != spawned) park_ped(story_ped_);
                if (cur_ped != spawned && cur_ped != story_ped_) {
                    delete_ped(cur_ped);
                    for (EntityHandle& e : extra_ped_) {
                        if (e == cur_ped) e = {};
                    }
                }
                extra_ped_[idx] = spawned;
                active_slot_ = (idx == 0) ? ActiveSlot::Slot3 : ActiveSlot::Slot4;
                configure_visible_ped(spawned, !veh.valid());
                take_driver_seat(spawned, veh);
                force_third_person_camera();
                update_appearance_leases(0.0, true);
                if (log_) log_("xchar: switched to Slot %d ('%s')%s", idx + 3, slots_[idx].display_name.c_str(),
                               veh.valid() ? ", at the wheel" : "");
            } else {
                delete_ped(spawned);
                if (log_) log_("xchar: game refused switch to model 0x%016llX", static_cast<unsigned long long>(pending_model_hash_));
            }
        } else if (pending_partner_idx_ >= 0) {
            const int idx = pending_partner_idx_;
            pending_partner_idx_ = -1;
            extra_ped_[idx] = spawned;
            partner_idx_ = idx;
            uint64_t p_args[2] = {spawned.lo, spawned.hi};
            invoke_u64(host_, nat_.set_partner_ped, p_args, 2);
            uint64_t one = 1;
            invoke_u64(host_, nat_.set_switch_partner_active, &one, 1);
            update_appearance_leases(0.0, true);
            if (log_) log_("xchar: Slot %d ('%s') joined as active partner", idx + 3, slots_[idx].display_name.c_str());
        }
    }
}

void CharacterManager::update_partner_ai(double dt) {
    if (partner_idx_ < 0 || !extra_ped_[partner_idx_].valid()) return;
    partner_task_timer_ += dt;
    const double interval = holding_hands_ ? 0.35 : 2.0;
    if (partner_task_timer_ < interval) return;
    partner_task_timer_ = 0.0;

    const EntityHandle player_ped = get_player_ped();
    const EntityHandle partner = extra_ped_[partner_idx_];
    if (!player_ped.valid() || !partner.valid() || player_ped == partner) return;

    // Hold Hands walks tightly side-by-side (0.65m right); normal follow trails behind (-1.5m, -1.5m)
    const float off_x = holding_hands_ ? 0.65f : -1.5f;
    const float off_y = holding_hands_ ? 0.0f  : -1.5f;
    const float move_spd = holding_hands_ ? 1.15f : 2.0f;
    const float stop_rad = holding_hands_ ? 0.45f : 2.5f;

    // TASK::TASK_FOLLOW_TO_OFFSET_OF_ENTITY("h,h,v3,f32,i32,f32,b->") -> 10 slots
    uint64_t follow_args[10] = {
        partner.lo, partner.hi,
        player_ped.lo, player_ped.hi,
        pack_f32_pair(off_x, off_y), f32_bits(0.0f),
        f32_bits(move_spd),
        static_cast<uint64_t>(-1),
        f32_bits(stop_rad),
        1
    };
    invoke_u64(host_, nat_.task_follow_offset, follow_args, 10);
}

void CharacterManager::tick(double dt) {
    if (!nat_.resolved) resolve_natives();
    process_pending_spawn(dt);
    process_story_return(dt);
    apply_changed_models(dt);
    update_partner_ai(dt);

    // How long the played slot's character has stood still, for its portrait
    const EntityHandle me = active_slot_ != ActiveSlot::Story ? get_player_ped() : EntityHandle{};
    if (!me.valid() || editing_ || spawn_stage_ != SpawnStage::Idle || story_return_wait_ >= 0.0 || vehicle_of(me).valid()) {
        still_for_ = std::min(still_for_, 0.0);
    } else {
        uint64_t sp[2] = {me.lo, me.hi};
        const float speed = bits_f32(static_cast<uint32_t>(invoke_u64(host_, nat_.get_entity_speed, sp, 2)));
        still_for_ = speed < 0.2f || still_for_ < 0.0 ? still_for_ + dt : 0.0;
    }
    update_appearance_leases(dt, false);
}

} // namespace xchar
