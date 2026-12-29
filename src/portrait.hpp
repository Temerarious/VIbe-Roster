#pragma once

#include <vise.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "character_manager.hpp"

namespace xchar {

inline constexpr int kPortraitSize = 128;
inline constexpr int kPortraitCells = 32; // the small copy the slot tiles draw

struct Portrait {
    std::vector<uint8_t> rgba;  // kPortraitSize squared
    uint32_t cells[kPortraitCells * kPortraitCells]{}; // 0x00RRGGBB
};

// Photographs a slot's character: a camera of our own looks at the face for a moment, the picture on the
// game's window is kept, and the game's camera comes back. Everything but the capture itself runs on the
// game's script thread.
class PortraitTaker {
public:
    using LogFn = void (*)(const char*, ...);
    ~PortraitTaker();

    void init(const vise_host_api_v1* host, const std::wstring& dir, LogFn log);
    // x, y, z: the ped's position; heading in radians, as the game gives it.
    bool start(int slot, float x, float y, float z, float heading);
    // Returns the slot whose new portrait is ready, or -1.
    int tick(double dt);
    bool busy() const { return stage_ != Stage::Idle; }
    void cancel();
    void stop(); // at shutdown: waits for the capture, touches nothing of the game's

    std::shared_ptr<const Portrait> get(int slot) const { return pictures_[slot]; }
    void forget(int slot);

private:
    enum class Stage { Idle, Settling, Capturing };
    void camera_off();
    std::wstring file_of(int slot) const;
    bool store(int slot, std::vector<uint8_t> rgba, bool save);

    const vise_host_api_v1* host_ = nullptr;
    LogFn log_ = nullptr;
    std::wstring dir_;
    Stage stage_ = Stage::Idle;
    int slot_ = -1;
    double waited_ = 0.0;
    uint64_t camera_ = 0;
    std::thread worker_;
    std::atomic<int> result_{0}; // 0 = at work, 1 = done, -1 = failed
    std::vector<uint8_t> shot_;
    std::shared_ptr<const Portrait> pictures_[kMaxExtraSlots];
};

} // namespace xchar
