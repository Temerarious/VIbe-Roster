#include "../src/safe_copy.hpp"
#include "character_format.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                   \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main() {
    // 1. Verify Modmee .mmchar v1 parser (edited NPC)
    const std::string mmchar =
        "modmee character 1\n"
        "kind person\n"
        "sex male\n"
        "name Tommy Custom\n"
        "model 0123456789abcdef\n"
        "---\n"
        "fat 0.20\n"
        "muscle 0.60\n"
        "piece 1042\n"
        "pname 1042 Hawaiian Shirt\n"
        "rec person 0123456789abcdef\n";

    xchar::CharacterSlotConfig cfg{};
    cfg.slot_number = 3;
    std::string err;
    CHECK(xchar::parse_modmee_character_text(mmchar, cfg, err), "parse .mmchar should succeed");
    CHECK(cfg.display_name == "Tommy Custom", "display_name should match");
    CHECK(cfg.kind == "person", "kind should be person");
    CHECK(cfg.sex == "male", "sex should be male");
    CHECK(cfg.model_hash == 0x0123456789abcdefULL, "model_hash should match 64-bit hex");
    CHECK(cfg.body_lines.size() == 3, "pname/rec lines should be filtered out, leaving 3 body lines");
    CHECK(xchar::join_body_lines(cfg.body_lines) == "fat 0.20\nmuscle 0.60\npiece 1042", "joined body lines must match");

    // 2. Verify standalone Modmee .txt / VIbe Together lines
    const std::string txt =
        "# name Street Racer\n"
        "skin -20\n"
        "ink 15\n"
        "none 4\n";
    xchar::CharacterSlotConfig cfg2{};
    cfg2.slot_number = 4;
    CHECK(xchar::parse_modmee_character_text(txt, cfg2, err), "parse .txt should succeed");
    CHECK(cfg2.display_name == "Street Racer", "name from comment must parse");
    CHECK(cfg2.body_lines.size() == 3, "3 body lines expected");

    // 3. Verify slots INI round-trip (2 extra slots max)
    xchar::CharacterSlotConfig slots[xchar::kMaxExtraSlots];
    slots[0] = cfg;
    slots[0].initialized = true;
    slots[1] = cfg2;
    slots[1].initialized = false;
    const std::wstring tmp_ini = L"test_extra_characters.ini";
    CHECK(xchar::save_slots_ini(tmp_ini, slots), "save_slots_ini must succeed");

    xchar::CharacterSlotConfig loaded[xchar::kMaxExtraSlots];
    CHECK(xchar::load_slots_ini(tmp_ini, loaded), "load_slots_ini must succeed");
    CHECK(loaded[0].display_name == "Tommy Custom", "Slot 3 name round-trip");
    CHECK(loaded[0].initialized == true, "Slot 3 initialized round-trip");
    CHECK(loaded[0].model_hash == 0x0123456789abcdefULL, "Slot 3 model_hash round-trip");
    CHECK(loaded[1].display_name == "Street Racer", "Slot 4 name round-trip");
    CHECK(loaded[1].initialized == false, "Slot 4 initialized round-trip");
    _wremove(tmp_ini.c_str());

    // 4. Verify title build 1.0.2.1 64-bit model_hash64 against ViseHelpers.KNOWN_MODEL_HASHES
    CHECK(xchar::model_hash64("a_m_y_skater_01") == 0x4BEC7AD8E68C98D3ULL, "a_m_y_skater_01 hash64");
    CHECK(xchar::model_hash64("player_zero") == 0xC2EF4E3028B7EF11ULL, "player_zero hash64");
    CHECK(xchar::model_hash64("player_one") == 0x0D55AC9A19F4487AULL, "player_one hash64");
    CHECK(xchar::model_hash64("banshee") == 0x4892BE1F9E76DE37ULL, "banshee hash64");

    // Reading memory that is not there must fail, not crash.
    {
        void* gone = VirtualAlloc(nullptr, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
        uint64_t v = 0;
        const uint64_t good = 42;
        CHECK(!safe_copy(&v, gone, sizeof(v)), "a bad read must fail");
        CHECK(!safe_copy(gone, &good, sizeof(good)), "a bad write must fail");
        CHECK(safe_copy(&v, &good, sizeof(v)) && v == 42, "a good read must work");
    }

    std::printf("ALL CHECKS PASSED (max_extra_slots=%d, slot3='%s', slot4='%s')\n",
                xchar::kMaxExtraSlots, loaded[0].display_name.c_str(), loaded[1].display_name.c_str());
    return 0;
}
