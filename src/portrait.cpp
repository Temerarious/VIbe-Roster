#include "portrait.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>

namespace xchar {
namespace {

constexpr uint64_t kCreateCamera     = 0xD81D29F467466460ULL; // CAMERA::CREATE_CAMERA_WITH_PARAMS
constexpr uint64_t kSetCamActive     = 0x9EC7FF3778D6A435ULL; // CAMERA::SET_CAM_ACTIVE
constexpr uint64_t kRenderScriptCams = 0x1B6BD1B0CCD7EE98ULL; // CAMERA::RENDER_SCRIPT_CAMS
constexpr uint64_t kDestroyCam       = 0x2802AEBAB1981F49ULL; // CAMERA::DESTROY_CAM

constexpr float kHeadUp   = 0.66f; // the face above a standing ped's position (m)
constexpr float kDistance = 1.10f; // in front of the face (m)
constexpr float kFov      = 30.0f; // degrees, top to bottom: about 0.6 m of the person
constexpr double kSettle  = 0.45;  // the camera's first pictures are still blending

uint64_t bits(float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, 4);
    return u;
}
uint64_t bits(float a, float b) { return bits(a) | (bits(b) << 32); }

uint64_t call(const vise_host_api_v1* host, uint64_t hash, std::initializer_list<uint64_t> args) {
    if (!host || !host->invoke_native) return 0;
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    for (uint64_t a : args) c.args[c.arg_count++] = a;
    host->invoke_native(host->ctx, hash, &c);
    return c.return_count > 0 ? c.returns[0] : 0;
}

// The middle of the game's window as it is on the screen, scaled to the portrait's size. The corners, where
// the game's own HUD is, stay out of it.
bool capture(std::vector<uint8_t>& out) {
    const HWND wnd = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(wnd, &pid);
    RECT rc{};
    POINT at{};
    if (pid != GetCurrentProcessId() || !GetClientRect(wnd, &rc) || !ClientToScreen(wnd, &at)) return false;
    const int side = std::min<int>(rc.right, rc.bottom) * 7 / 10;
    if (side < kPortraitSize) return false;
    const int x = at.x + (rc.right - side) / 2, y = at.y + (rc.bottom - side) / 2;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = kPortraitSize;
    bi.bmiHeader.biHeight = -kPortraitSize;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* px = nullptr;
    const HDC screen = GetDC(nullptr);
    const HDC mem = CreateCompatibleDC(screen);
    const HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
    bool ok = false;
    if (mem && bmp) {
        const HGDIOBJ old = SelectObject(mem, bmp);
        SetStretchBltMode(mem, HALFTONE);
        SetBrushOrgEx(mem, 0, 0, nullptr);
        ok = StretchBlt(mem, 0, 0, kPortraitSize, kPortraitSize, screen, x, y, side, side, SRCCOPY) != 0;
        GdiFlush();
        if (ok) {
            const auto* s = static_cast<const uint8_t*>(px);
            out.resize(kPortraitSize * kPortraitSize * 4);
            uint64_t light = 0;
            for (size_t i = 0; i < out.size(); i += 4) {
                out[i] = s[i + 2];
                out[i + 1] = s[i + 1];
                out[i + 2] = s[i];
                out[i + 3] = 255;
                light += s[i] + s[i + 1] + s[i + 2];
            }
            ok = light / (out.size() / 4 * 3) >= 4; // a black picture is none
        }
        SelectObject(mem, old);
    }
    if (bmp) DeleteObject(bmp);
    if (mem) DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}

} // namespace

PortraitTaker::~PortraitTaker() = default;

void PortraitTaker::stop() {
    if (worker_.joinable()) worker_.join();
}

std::wstring PortraitTaker::file_of(int slot) const {
    return dir_ + L"\\slot" + std::to_wstring(slot + 3) + L".rgba";
}

void PortraitTaker::init(const vise_host_api_v1* host, const std::wstring& dir, LogFn log) {
    host_ = host;
    log_ = log;
    dir_ = dir;
    CreateDirectoryW(dir.c_str(), nullptr);
    for (int i = 0; i < kMaxExtraSlots; ++i) {
        std::ifstream in(file_of(i).c_str(), std::ios::binary);
        std::vector<uint8_t> px(kPortraitSize * kPortraitSize * 4);
        if (in && in.read(reinterpret_cast<char*>(px.data()), static_cast<std::streamsize>(px.size()))) store(i, std::move(px), false);
    }
}

bool PortraitTaker::store(int slot, std::vector<uint8_t> rgba, bool save) {
    auto p = std::make_shared<Portrait>();
    constexpr int k = kPortraitSize / kPortraitCells;
    for (int cy = 0; cy < kPortraitCells; ++cy) {
        for (int cx = 0; cx < kPortraitCells; ++cx) {
            uint32_t sum[3]{};
            for (int y = 0; y < k; ++y) {
                for (int x = 0; x < k; ++x) {
                    const uint8_t* s = &rgba[((cy * k + y) * kPortraitSize + cx * k + x) * 4];
                    for (int c = 0; c < 3; ++c) sum[c] += s[c];
                }
            }
            p->cells[cy * kPortraitCells + cx] = (sum[0] / (k * k)) << 16 | (sum[1] / (k * k)) << 8 | sum[2] / (k * k);
        }
    }
    if (save) {
        std::ofstream out(file_of(slot).c_str(), std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
    }
    p->rgba = std::move(rgba);
    pictures_[slot] = std::move(p);
    return true;
}

void PortraitTaker::forget(int slot) {
    pictures_[slot].reset();
    DeleteFileW(file_of(slot).c_str());
}

bool PortraitTaker::start(int slot, float x, float y, float z, float heading) {
    if (busy() || slot < 0 || slot >= kMaxExtraSlots) return false;
    // Forward for heading h is (-sin h, cos h); the camera stands there and looks back.
    const float cx = x - std::sin(heading) * kDistance, cy = y + std::cos(heading) * kDistance, cz = z + kHeadUp;
    camera_ = call(host_, kCreateCamera, {joaat32("DEFAULT_SCRIPTED_CAMERA"), bits(cx, cy), bits(cz), bits(0.0f, 0.0f),
                                          bits(heading + 3.14159265f), bits(kFov), 1, 2}) & 0xFFFFFFFFULL;
    if (!camera_) {
        if (log_) log_("xchar: no camera for the portrait of Slot %d", slot + 3);
        return false;
    }
    call(host_, kSetCamActive, {camera_, 1});
    call(host_, kRenderScriptCams, {1, 0, 0, 1, 0, 0});
    slot_ = slot;
    waited_ = 0.0;
    stage_ = Stage::Settling;
    return true;
}

void PortraitTaker::camera_off() {
    if (!camera_) return;
    call(host_, kRenderScriptCams, {0, 0, 0, 1, 0, 0});
    call(host_, kSetCamActive, {camera_, 0});
    call(host_, kDestroyCam, {camera_, 0});
    camera_ = 0;
}

void PortraitTaker::cancel() {
    if (stage_ == Stage::Settling) stage_ = Stage::Idle; // a capture under way ends by itself in tick()
    camera_off();
}

int PortraitTaker::tick(double dt) {
    if (stage_ == Stage::Idle) return -1;
    waited_ += dt;
    if (stage_ == Stage::Settling) {
        if (waited_ < kSettle) return -1;
        if (worker_.joinable()) worker_.join();
        result_.store(0);
        worker_ = std::thread([this] { result_.store(capture(shot_) ? 1 : -1, std::memory_order_release); });
        stage_ = Stage::Capturing;
        return -1;
    }
    const int r = result_.load(std::memory_order_acquire);
    if (r == 0) {
        if (waited_ > 1.5) camera_off(); // never keep the player's view for a slow capture
        return -1;
    }
    worker_.join();
    const bool had_camera = camera_ != 0;
    camera_off();
    stage_ = Stage::Idle;
    if (r < 0 || !had_camera) {
        if (log_) log_("xchar: the portrait of Slot %d did not work out", slot_ + 3);
        return -1;
    }
    store(slot_, std::move(shot_), true);
    shot_.clear();
    if (log_) log_("xchar: new portrait for Slot %d", slot_ + 3);
    return slot_;
}

} // namespace xchar
