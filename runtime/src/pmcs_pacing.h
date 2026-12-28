#pragma once
#include "interp.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace pmcs {
// Recorded on the renderer thread and consumed by the F1 overlay there.
inline std::atomic<uint64_t> pictures{0};
inline std::atomic<uint64_t> repeated{0};
inline double lastPicture=0;
inline float intervals[120]{};
inline int intervalIndex=0;
inline void record_picture(double seconds) {
    if (lastPicture>0) {
        intervals[intervalIndex]=float((seconds-lastPicture)*1000);
        intervalIndex=(intervalIndex+1)%120;
    }
    lastPicture=seconds;
    ++pictures;
}

// Frame mode: 0 = True Native FPS (real game updates via frame_delta),
//             1 = Legacy 30 Hz game + Vulkan alpha-blend output.
inline std::atomic<int> frameMode{0};
// Native FPS target when frameMode == 0:
//   -1 = Unlocked (uncapped), 0 = Auto (monitor refresh rate), or 30/40/60/90/120/180/240.
inline std::atomic<int> nativeFps{60};
// Temporary 30 Hz pacing guard for BonusDoor script timing.
inline std::atomic<bool> doorPacing30{false};
inline std::atomic<bool> wheelSequence30{false};
// QoL: speed up battle card menu animations/transitions (~2.5x) at all framerates (including 30 fps).
inline std::atomic<bool> fastBattleMenu{true};
// Current guest frame delta in 60 Hz units (2.0 @ 30fps, 1.0 @ 60fps, 0.5 @ 120fps...).
inline std::atomic<float> currentDelta{1.0f};

// Live runtime diagnostics (lock-free, updated on game/GX2 threads, read by F1 overlay).
inline std::atomic<uint64_t> logicTicks{0};
inline std::atomic<double> totalDelta60{0.0};
inline std::atomic<float> simSpeedPct{100.0f};
inline std::atomic<uint32_t> pendingFlips{0};
inline std::atomic<uint32_t> maxPendingFlips{0};
inline std::atomic<uint32_t> warmReady{0};
inline std::atomic<uint32_t> warmHandedOver{0};
inline std::atomic<uint32_t> warmEvicted{0};
inline std::atomic<uint32_t> warmLimit{0};

inline uint64_t monotonic_ms() {
    using Clock = std::chrono::steady_clock;
    static const auto epoch = Clock::now();
    return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - epoch).count());
}

inline bool native_mode() {
    return frameMode.load(std::memory_order_relaxed) == 0;
}
inline int valid_native_fps(int f) {
    switch (f) {
        case -1: case 0: case 30: case 40: case 60: case 90: case 120: case 180: case 240: return f;
        default: return 60;
    }
}
// Effective guest update rate in Hz (0 = unlocked / uncapped).
inline int effective_guest_fps() {
    if (!native_mode() || doorPacing30.load(std::memory_order_relaxed)) return 30;
    const int req = nativeFps.load(std::memory_order_relaxed);
    if (req < 0) return 0;
    if (req == 0) {
        const int display = interp::display_hz();
        return std::clamp(display >= 30 ? display : 60, 30, 240);
    }
    return req;
}
// Speed scale relative to 30 Hz (1.0 at 30fps, 0.5 at 60fps, 0.25 at 120fps).
inline float ui_frame_scale() {
    return std::clamp(currentDelta.load(std::memory_order_relaxed) * 0.5f, 0.05f, 2.0f);
}
inline float battle_menu_scale() {
    return fastBattleMenu.load(std::memory_order_relaxed) ? 2.5f : 1.0f;
}
// Convert a 30 Hz frame count into an equivalent frame count at the current framerate.
inline uint64_t frames_from_30hz(uint64_t base30) {
    const double scale = double(ui_frame_scale());
    return std::max<uint64_t>(1, uint64_t(std::llround(double(base30) / scale)));
}

// Legacy 30 Hz + Vulkan alpha-blend output rate selector.
inline std::atomic<int> outputChoice{0}; // zero follows the monitor
inline int output_hz() {
    const int display=interp::display_hz();
    const int choice=outputChoice.load();
    return std::clamp(choice ? choice : (display>0 ? display : 60),30,
                      display>=30 ? display : 240);
}
inline int valid_output(int f) {
    switch (f) {
        case 30: case 40: case 60: case 90: case 120: case 240: return f;
        default: return 0;
    }
}
}
