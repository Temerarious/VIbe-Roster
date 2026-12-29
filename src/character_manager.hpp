#pragma once

#include "character_format.hpp"
#include "wheel_hooks.hpp"

#include <vise.hpp>
#include <cstdint>
#include <string>

namespace xchar {

// 16-byte title / VISE entity handle (spans 2 consecutive 64-bit native stack slots)
struct EntityHandle {
    uint64_t lo = 0;
    uint64_t hi = 0;
    bool valid() const noexcept { return lo != 0 || hi != 0; }
    bool operator==(const EntityHandle& o) const noexcept { return lo == o.lo && hi == o.hi; }
    bool operator!=(const EntityHandle& o) const noexcept { return !(*this == o); }
};

enum class ActiveSlot {
    Story = 0, // Base game protagonist (Slot 1 or Slot 2)
    Slot3 = 1, // Extra character slot 3
    Slot4 = 2, // Extra character slot 4
};

class CharacterManager {
public:
    void init(const vise_host_api_v1* host, const std::wstring& data_dir, LogFn log);
    void shutdown();
    void tick(double dt);

    // Switch active player to Slot 3 (0), Slot 4 (1), or back to Story.
    void request_switch_to_extra(int extra_idx);
    void request_return_to_story();

    // First-time slot setup actions (Load Preset vs Model New Character)
    bool is_slot_initialized(int extra_idx) const;
    void complete_slot_setup_load_preset(int extra_idx);
    void complete_slot_setup_model_new(int extra_idx);

    // Partner / Hangout mode: Meet Up, Split Up, Speed Up/Slow Down, Hold Hands
    void meet_up_partner(int extra_idx);
    void split_up_partner();
    void toggle_partner(int extra_idx);
    void handle_partner_x_button(); // Split Up if car stopped, Speed Up / Slow Down if driving
    void set_hold_hands(bool active);
    bool is_holding_hands() const { return holding_hands_; }
    bool is_partner_fast_drive() const { return partner_fast_drive_; }

    // Live update from VIbe Together ("xchar:set_slot" event)
    void apply_vibe_together_slot(int extra_idx,
                                  const std::string& display_name,
                                  const std::string& model_name,
                                  uint64_t model_hash,
                                  const std::string& sex,
                                  const std::string& body_text);

    // VIbe Together's own camera looks at the character while its Character tab is open.
    void set_editing(bool on) { editing_ = on; }

    // A portrait can be taken now: a slot's character has stood still with its final look for a moment.
    bool portrait_spot(int& slot, float& x, float& y, float& z, float& heading) const;
    void portrait_done(int slot) { portrait_due_[slot] = false; }
    void portrait_failed() { still_for_ = -20.0; }

    ActiveSlot active_slot() const { return active_slot_; }
    int active_partner_idx() const { return partner_idx_; }
    const CharacterSlotConfig& slot_config(int extra_idx) const { return slots_[extra_idx]; }

private:
    struct NativeHashes {
        uint64_t player_ped_id = 0;
        uint64_t change_player_to_ped = 0;
        uint64_t change_player_perschar_async = 0;
        uint64_t get_player_character_hash = 0;
        uint64_t is_perschar_ready = 0;
        uint64_t query_perschar = 0;
        uint64_t get_perschar_ped = 0;
        uint64_t set_partner_ped = 0;
        uint64_t set_switch_partner_active = 0;
        uint64_t request_model = 0;
        uint64_t has_model_loaded = 0;
        uint64_t release_model = 0;
        uint64_t vise_create_ped = 0;
        uint64_t get_closest_ped = 0;
        uint64_t does_entity_exist = 0;
        uint64_t get_entity_model = 0;
        uint64_t get_entity_coords = 0;
        uint64_t get_entity_heading = 0;
        uint64_t set_entity_coords_no_offset = 0;
        uint64_t set_entity_heading = 0;
        uint64_t set_entity_visible = 0;
        uint64_t set_entity_alpha = 0;
        uint64_t place_on_ground = 0;
        uint64_t set_entity_collision = 0;
        uint64_t freeze_entity_position = 0;
        uint64_t set_entity_invincible = 0;
        uint64_t set_entity_as_mission = 0;
        uint64_t delete_ped = 0;
        uint64_t delete_entity = 0;
        uint64_t set_blocking_events = 0;
        uint64_t clear_ped_tasks_imm = 0;
        uint64_t task_follow_offset = 0;
        uint64_t is_ped_in_any_vehicle = 0;
        uint64_t get_vehicle_ped_is_in = 0;
        uint64_t set_ped_into_vehicle = 0;
        uint64_t get_entity_speed = 0;
        uint64_t set_drive_task_cruise_speed = 0;
        uint64_t set_follow_ped_cam_mode = 0;
        bool resolved = false;
    };

    enum class SpawnStage {
        Idle = 0,
        WaitingModel,
        WaitingPed,
    };

    void resolve_natives();
    void load_or_create_config();
    void discover_modmee_files();
    void process_pending_spawn(double dt);
    void update_partner_ai(double dt);
    void update_appearance_leases(double dt, bool force = false);
    void emit_body_lease(uint64_t model_hash, const std::string& body_text, bool is_player);
    void configure_visible_ped(EntityHandle ped, bool snap_ground);
    void force_third_person_camera();
    EntityHandle vehicle_of(EntityHandle ped) const;
    void take_driver_seat(EntityHandle ped, EntityHandle vehicle);
    void remember_story(EntityHandle ped);
    EntityHandle live_story_ped() const;
    void finish_story_return(EntityHandle old_ped, EntityHandle vehicle);
    void process_story_return(double dt);
    void apply_changed_models(double dt);
    void spawn_for_switch(int extra_idx);
    void park_ped(EntityHandle ped);
    void unpark_ped(EntityHandle ped, float x, float y, float z, float h);
    void delete_ped(EntityHandle ped);
    bool entity_exists(EntityHandle ped) const;
    EntityHandle get_player_ped() const;
    bool get_entity_pos_heading(EntityHandle ped, float& x, float& y, float& z, float& h) const;
    EntityHandle find_spawned_ped(float x, float y, float z, uint64_t target_hash, EntityHandle player_ped) const;
    uint64_t resolve_model_hash(const CharacterSlotConfig& cfg) const;

    const vise_host_api_v1* host_ = nullptr;
    LogFn log_ = nullptr;
    NativeHashes nat_{};
    std::wstring data_dir_;
    std::wstring plugins_dir_;
    std::wstring ini_path_;

    CharacterSlotConfig slots_[kMaxExtraSlots];
    ActiveSlot active_slot_ = ActiveSlot::Story;

    // Runtime 16-byte entity handles
    EntityHandle story_ped_{};
    uint32_t     story_char_ = 0;          // the protagonist who was played before a slot
    double       story_return_wait_ = -1.0; // >= 0 while the game brings that protagonist back itself
    EntityHandle story_return_old_{};
    EntityHandle story_return_vehicle_{};
    float        story_x_ = 0.0f, story_y_ = 0.0f, story_z_ = 0.0f, story_h_ = 0.0f;
    EntityHandle extra_ped_[kMaxExtraSlots]{};

    // Pending async model stream + VISE::_CREATE_PED state machine
    SpawnStage spawn_stage_ = SpawnStage::Idle;
    int        pending_switch_idx_ = -1;  // -1=none, 0=slot3, 1=slot4
    int        pending_partner_idx_ = -1; // 0=slot3, 1=slot4, -1=none
    uint64_t   pending_model_hash_ = 0;
    float      spawn_x_ = 0.0f, spawn_y_ = 0.0f, spawn_z_ = 0.0f, spawn_h_ = 0.0f;
    double     spawn_elapsed_ = 0.0;

    // A slot's character was changed in VIbe Together while it is in the world
    double model_changed_[kMaxExtraSlots] = {-1.0, -1.0}; // seconds until it is made anew, < 0 = nothing to do
    int    await_look_ = -1;                              // slot waiting for its first preset
    bool   editing_ = false;
    bool   portrait_due_[kMaxExtraSlots] = {true, true};
    double still_for_ = 0.0;

    // Active partner / hangout state
    int    partner_idx_ = -1; // -1=none, 0=slot3, 1=slot4
    double partner_task_timer_ = 0.0;
    bool   partner_fast_drive_ = false;
    bool   holding_hands_ = false;

    // Modmee / VIbe Together appearance lease timer (5.0s refresh)
    double   body_lease_timer_ = 0.0;
    uint64_t leased_models_[kMaxExtraSlots] = {0, 0};
};

} // namespace xchar
