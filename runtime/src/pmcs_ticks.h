#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pmcs {
// Integer guest clocks may receive both sub-tick and multi-tick updates in
// a single action. Keep the remainder across the entire sequence.
struct TickBudget {
    double remainder{};

    int advance(float delta) {
        if (!(delta > 0)) return 0;
        remainder += delta;
        const int whole = int(std::floor(remainder));
        remainder -= whole;
        return whole;
    }
};

struct ActionSamples {
    TickBudget ticks;
    uint32_t pending{};

    int advance(float delta, unsigned& held, unsigned& trigger) {
        if (!(delta > 0)) return 0;
        const int count = ticks.advance(delta);
        if (!count) {
            pending |= trigger;
        } else {
            // A tap can begin and end between two samples of the guest ring.
            held |= pending;
            trigger |= pending;
            pending = 0;
        }
        return count;
    }
};

// The two repeat tables receive separate press and release masks. Both
// edges may occur before the next 60 Hz update.
struct RepeatSamples {
    TickBudget ticks;
    unsigned presses{}, releases{};

    int advance(float delta, unsigned& pressed, unsigned& released) {
        if (!(delta > 0)) return 0;
        presses |= pressed;
        releases |= released;
        const int count = ticks.advance(delta);
        if (count) {
            pressed = presses;
            released = releases;
            presses = releases = 0;
        }
        return count;
    }
};

struct IntegerTimer {
    TickBudget ticks;
    float expected{};
    bool running{};

    float advance(float current, float delta, int direction) {
        // A script can restart a countdown at the same guest address.
        if (running && current != expected) ticks = {};
        running = true;
        expected = current + direction * ticks.advance(delta);
        return expected;
    }
};

// Smooth fractional pacing for unscaled 30 Hz fixed-stride/fixed-frame moves
// such as fld::player::UpdateMove(int frame). Guarantees exact total distance
// (frames * speed) and 30 Hz wall-clock duration at any framerate.
struct FractionalMoveTimer {
    double remaining{};
    double pendingStep{};
    bool hasStep{};
    bool active{};

    void reset(int frames30) {
        remaining = frames30 > 0 ? double(frames30) : 1.0;
        pendingStep = 0.0;
        hasStep = false;
        active = true;
    }

    float begin_step(float delta30) {
        const double dt = delta30 > 0.0f ? double(delta30) : 0.0;
        if (!active) return float(dt);
        double take = std::min(remaining, dt);
        if (remaining - take <= 1e-4) take = remaining;
        pendingStep = take;
        hasStep = true;
        return float(take);
    }

    uint32_t finish_step(int currentSlot, float delta30) {
        if (!active) reset(currentSlot);
        if (!hasStep) (void)begin_step(delta30);
        remaining -= pendingStep;
        pendingStep = 0.0;
        hasStep = false;
        if (remaining <= 1e-4) {
            remaining = 0.0;
            active = false;
            return 0u;
        }
        return uint32_t(std::max(1, int(std::ceil(remaining - 1e-4))));
    }
};
}
