#pragma once
#include <atomic>
#include <cstdint>
#include "input.h"

namespace pmcs {
// The counters are for display only. A job can be taken by the renderer,
// and the last compile can still be publishing its handles at 100%.
enum class WarmupStage { Idle, Compiling, Drained };
inline std::atomic<WarmupStage> warmup{WarmupStage::Idle};
inline std::atomic<uint32_t> warm_total{0}, warm_done{0};
inline bool warming() { return warmup.load() != WarmupStage::Idle; }
inline unsigned warm_percent() {
    const auto total = warm_total.load();
    if (!total) return 0;
    const auto done = warm_done.load();
    return done < total ? unsigned(uint64_t(done) * 100 / total) : 99;
}

// Filter the merged pad before VPAD derives press/release edges. Keep only
// inputs held through the handoff masked, never wait for a neutral stick.
struct WarmupInput {
    uint32_t held = 0;
    bool touching = false;
    void filter(input::PadState& pad, bool busy) {
        if (busy) {
            held = pad.buttons;
            touching = pad.touch;
            pad = {};
            return;
        }
        held &= pad.buttons;
        pad.buttons &= ~held;
        touching = touching && pad.touch;
        if (touching) pad.touch = false;
    }
};

inline std::atomic<bool> title_loaded{false}, menu_drawn{false}, scan_ready{false};
}
