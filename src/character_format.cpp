#include "character_format.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace xchar {
namespace {

std::string trim(const std::string& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

bool parse_hex64(const std::string& s, uint64_t& out) {
    std::string t = trim(s);
    if (t.rfind("0x", 0) == 0 || t.rfind("0X", 0) == 0) t = t.substr(2);
    if (t.empty() || t.size() > 16) return false;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(t.c_str(), &end, 16);
    if (!end || *end != '\0') return false;
    out = static_cast<uint64_t>(v);
    return true;
}

bool is_modmee_body_line(const std::string& line) {
    if (line.empty() || line[0] == '#') return false;
    // Skip Modmee metadata-only lines and height (breaks phone-in-hand framing)
    if (line.rfind("pname ", 0) == 0 || line.rfind("rec ", 0) == 0 || line.rfind("height ", 0) == 0) {
        return false;
    }
    return true;
}

} // namespace

uint32_t joaat32(const std::string& s) noexcept {
    uint32_t h = 0;
    for (char c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        h += static_cast<uint8_t>(c);
        h += (h << 10);
        h ^= (h >> 6);
    }
    h += (h << 3);
    h ^= (h >> 11);
    h += (h << 15);
    return h;
}

uint64_t model_hash64(const std::string& name) noexcept {
    std::string s;
    s.reserve(name.size());
    for (unsigned char c : name) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c - 'A' + 'a');
        else if (c == '\\') c = '/';
        s.push_back(static_cast<char>(c));
    }

    auto rotl64 = [](uint64_t x, int r) -> uint64_t {
        return (x << r) | (x >> (64 - r));
    };
    auto fmix64 = [](uint64_t k) -> uint64_t {
        k ^= k >> 33;
        k *= 0xFF51AFD7ED558CCDULL;
        k ^= k >> 33;
        k *= 0xC4CEB9FE1A85EC53ULL;
        k ^= k >> 33;
        return k;
    };

    const uint8_t* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size();
    const size_t nblocks = len / 16;

    uint64_t h1 = 0;
    uint64_t h2 = 0;
    constexpr uint64_t c1 = 0x87C37B91114253D5ULL;
    constexpr uint64_t c2 = 0x4CF5AD432745937FULL;

    for (size_t i = 0; i < nblocks; ++i) {
        uint64_t k1 = 0, k2 = 0;
        std::memcpy(&k1, data + i * 16, 8);
        std::memcpy(&k2, data + i * 16 + 8, 8);

        k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
        h1 = rotl64(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52DCE729ULL;

        k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
        h2 = rotl64(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495AB5ULL;
    }

    const uint8_t* tail = data + nblocks * 16;
    uint64_t k1 = 0, k2 = 0;
    switch (len & 15) {
        case 15: k2 ^= static_cast<uint64_t>(tail[14]) << 48; [[fallthrough]];
        case 14: k2 ^= static_cast<uint64_t>(tail[13]) << 40; [[fallthrough]];
        case 13: k2 ^= static_cast<uint64_t>(tail[12]) << 32; [[fallthrough]];
        case 12: k2 ^= static_cast<uint64_t>(tail[11]) << 24; [[fallthrough]];
        case 11: k2 ^= static_cast<uint64_t>(tail[10]) << 16; [[fallthrough]];
        case 10: k2 ^= static_cast<uint64_t>(tail[9])  << 8;  [[fallthrough]];
        case 9:  k2 ^= static_cast<uint64_t>(tail[8])  << 0;
                 k2 *= c2; k2 = rotl64(k2, 33); k2 *= c1; h2 ^= k2;
                 [[fallthrough]];
        case 8:  k1 ^= static_cast<uint64_t>(tail[7])  << 56; [[fallthrough]];
        case 7:  k1 ^= static_cast<uint64_t>(tail[6])  << 48; [[fallthrough]];
        case 6:  k1 ^= static_cast<uint64_t>(tail[5])  << 40; [[fallthrough]];
        case 5:  k1 ^= static_cast<uint64_t>(tail[4])  << 32; [[fallthrough]];
        case 4:  k1 ^= static_cast<uint64_t>(tail[3])  << 24; [[fallthrough]];
        case 3:  k1 ^= static_cast<uint64_t>(tail[2])  << 16; [[fallthrough]];
        case 2:  k1 ^= static_cast<uint64_t>(tail[1])  << 8;  [[fallthrough]];
        case 1:  k1 ^= static_cast<uint64_t>(tail[0])  << 0;
                 k1 *= c1; k1 = rotl64(k1, 31); k1 *= c2; h1 ^= k1;
                 break;
        default: break;
    }

    h1 ^= static_cast<uint64_t>(len);
    h2 ^= static_cast<uint64_t>(len);
    h1 += h2;
    h2 += h1;
    h1 = fmix64(h1);
    h2 = fmix64(h2);
    h1 += h2;
    return h1;
}

bool parse_modmee_character_text(const std::string& content, CharacterSlotConfig& out, std::string& err) {
    err.clear();
    std::istringstream in(content);
    std::string raw;
    std::vector<std::string> lines;
    while (std::getline(in, raw)) {
        lines.push_back(trim(raw));
    }
    if (lines.empty()) {
        err = "empty character file";
        return false;
    }

    out.body_lines.clear();
    size_t idx = 0;

    // Check for Modmee v1 shareable header ("modmee character 1")
    if (lines[0].rfind("modmee character ", 0) == 0) {
        const int ver = std::atoi(lines[0].c_str() + 17);
        if (ver != 1) {
            err = "unsupported modmee character version";
            return false;
        }
        idx = 1;
        bool found_sep = false;
        for (; idx < lines.size(); ++idx) {
            const std::string& l = lines[idx];
            if (l == "---") {
                found_sep = true;
                ++idx;
                break;
            }
            if (l.rfind("kind ", 0) == 0)       out.kind = trim(l.substr(5));
            else if (l.rfind("who ", 0) == 0)   out.who = trim(l.substr(4));
            else if (l.rfind("sex ", 0) == 0)   out.sex = trim(l.substr(4));
            else if (l.rfind("name ", 0) == 0)  out.display_name = trim(l.substr(5));
            else if (l.rfind("model ", 0) == 0) {
                uint64_t mh = 0;
                if (parse_hex64(l.substr(6), mh)) out.model_hash = mh;
            }
        }
        if (!found_sep) {
            err = "missing '---' separator in modmee character file";
            return false;
        }
    }

    // Parse body lines (works for both .mmchar body and standalone Modmee .txt / VIbe Together lines)
    for (; idx < lines.size(); ++idx) {
        const std::string& l = lines[idx];
        if (l.empty()) continue;
        if (l.rfind("# name ", 0) == 0 && out.display_name.empty()) {
            out.display_name = trim(l.substr(7));
            continue;
        }
        if (is_modmee_body_line(l)) {
            out.body_lines.push_back(l);
        }
    }

    if (out.display_name.empty()) {
        out.display_name = "Character " + std::to_string(out.slot_number);
    }
    out.source = CharacterSource::ModmeeFile;
    out.enabled = true;
    return true;
}

bool load_modmee_character_file(const std::wstring& path, CharacterSlotConfig& out, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        err = "unable to open character file";
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parse_modmee_character_text(ss.str(), out, err);
}

std::string join_body_lines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i > 0) out.push_back('\n');
        out += lines[i];
    }
    return out;
}

bool load_slots_ini(const std::wstring& ini_path, CharacterSlotConfig slots[kMaxExtraSlots]) {
    slots[0].slot_number = 3;
    slots[1].slot_number = 4;

    std::ifstream in(ini_path);
    if (!in) return false;

    int cur_slot = -1;
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line == "[Slot3]") { cur_slot = 0; continue; }
        if (line == "[Slot4]") { cur_slot = 1; continue; }
        if (cur_slot < 0 || cur_slot >= kMaxExtraSlots) continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = trim(line.substr(0, eq));
        const std::string v = trim(line.substr(eq + 1));

        CharacterSlotConfig& s = slots[cur_slot];
        if (k == "enabled")           s.enabled = (std::atoi(v.c_str()) != 0);
        else if (k == "initialized")  s.initialized = (std::atoi(v.c_str()) != 0);
        else if (k == "name")         s.display_name = v;
        else if (k == "file")     { s.source_path = v; if (!v.empty()) s.source = CharacterSource::ModmeeFile; }
        else if (k == "model")    { s.model_name = v; if (s.source == CharacterSource::None && !v.empty()) s.source = CharacterSource::DirectModel; }
        else if (k == "model_hash") { uint64_t mh = 0; if (parse_hex64(v, mh)) s.model_hash = mh; }
        else if (k == "sex")      s.sex = v;
        else if (k == "portrait") s.portrait_path = v;
        else if (k == "pos_x")    { s.pos_x = std::strtof(v.c_str(), nullptr); s.has_saved_pos = true; }
        else if (k == "pos_y")    { s.pos_y = std::strtof(v.c_str(), nullptr); }
        else if (k == "pos_z")    { s.pos_z = std::strtof(v.c_str(), nullptr); }
        else if (k == "heading")  { s.heading = std::strtof(v.c_str(), nullptr); }
    }
    return true;
}

bool save_slots_ini(const std::wstring& ini_path, const CharacterSlotConfig slots[kMaxExtraSlots]) {
    std::ofstream out(ini_path);
    if (!out) return false;
    out << "; VIbe-Roster (2 permanent stand-in slots max: Slot 3 & Slot 4)\n"
        << "; Compatible with Modmee (.mmchar / .txt) and VIbe Together saved characters.\n\n";
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        const auto& s = slots[i];
        out << "[Slot" << (i + 3) << "]\n"
            << "enabled=" << (s.enabled ? 1 : 0) << "\n"
            << "initialized=" << (s.initialized ? 1 : 0) << "\n"
            << "name=" << s.display_name << "\n"
            << "file=" << s.source_path << "\n"
            << "model=" << s.model_name << "\n";
        if (s.model_hash != 0) {
            char hex[24];
            std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(s.model_hash));
            out << "model_hash=" << hex << "\n";
        }
        out << "sex=" << s.sex << "\n"
            << "portrait=" << s.portrait_path << "\n";
        if (s.has_saved_pos) {
            out << "pos_x=" << s.pos_x << "\n"
                << "pos_y=" << s.pos_y << "\n"
                << "pos_z=" << s.pos_z << "\n"
                << "heading=" << s.heading << "\n";
        }
        out << "\n";
    }
    return true;
}

} // namespace xchar
