#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace xchar {

inline constexpr const char* kModName           = "vibe-roster";
inline constexpr const char* kModVersion        = "0.5.0";
inline constexpr int kMaxExtraSlots             = 2; // Slot 3 (index 0) and Slot 4 (index 1)

// Permanent non-ambient stand-in models (sole recipients of Modmee / VIbe Together edits)
inline constexpr const char* kStandInSlot3Model = "a_m_x_dodos_rising_00"; // Male stand-in
inline constexpr const char* kStandInSlot4Model = "a_f_x_dodos_rising_00"; // Female stand-in

enum class CharacterSource {
    None = 0,
    ModmeeFile,     // .mmchar (edited NPC) or .txt (saved story character)
    VibeTogether,   // VIbe Together body_text lines + model
    DirectModel,    // Simple model name/hash in extra_characters.ini
};

struct CharacterSlotConfig {
    int slot_number = 3; // 3 or 4
    bool enabled = false;
    bool initialized = false; // false until first-time setup (Load Preset or Model New) completes
    CharacterSource source = CharacterSource::None;

    std::string display_name;       // Shown on character wheel
    std::string source_path;        // Path to .mmchar / .txt file (if ModmeeFile)
    std::string model_name;         // Optional model string (e.g. "a_m_y_skater_01")
    uint64_t    model_hash = 0;     // 64-bit model hash (from Modmee "model <16 hex>" or joaat/model_hash64)
    std::string sex;                // "male" or "female"
    std::string kind;               // "person" or "saved"
    std::string who;                // whose saved story preset this is, as Modmee names it
    std::string portrait_path;      // Optional custom PNG portrait

    // Modmee / VIbe Together body & wardrobe lines sent over VISE event bus ("vibe_together:body")
    // e.g. "fat 0.20", "muscle 0.60", "piece 1042", "none 12", "face ...", etc.
    std::vector<std::string> body_lines;

    // Saved free-roam world position (persisted across switches)
    bool  has_saved_pos = false;
    float pos_x = 0.0f;
    float pos_y = 0.0f;
    float pos_z = 0.0f;
    float heading = 0.0f;
};

// Jenkins one-at-a-time 32-bit hash (case-insensitive ASCII)
uint32_t joaat32(const std::string& s) noexcept;

// 64-bit title build 1.0.2.1 model hash (MurmurHash3_x64_128, seed 0, low 64 bits,
// ASCII lowercased with '\' folded to '/'). Matches ViseHelpers.model_hash64.
uint64_t model_hash64(const std::string& s) noexcept;

// Parses a Modmee .mmchar or .txt character file into CharacterSlotConfig.
// Supports Modmee's "modmee character 1" header format as well as raw body-line .txt files.
bool parse_modmee_character_text(const std::string& content, CharacterSlotConfig& out, std::string& err);
bool load_modmee_character_file(const std::wstring& path, CharacterSlotConfig& out, std::string& err);

// Serializes body_lines into the newline-delimited payload expected by Modmee's VISE body-editor interface.
std::string join_body_lines(const std::vector<std::string>& lines);

// Loads / saves extra_characters.ini (2 extra slots max: [Slot3] and [Slot4]).
bool load_slots_ini(const std::wstring& ini_path, CharacterSlotConfig slots[kMaxExtraSlots]);
bool save_slots_ini(const std::wstring& ini_path, const CharacterSlotConfig slots[kMaxExtraSlots]);

} // namespace xchar
