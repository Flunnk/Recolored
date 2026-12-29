#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace pmcs {
// A scripted speed change takes effect after the current 30 Hz step.
// Integrate the old and new speeds if a variable frame crosses that boundary.
struct FieldSpeedCarry {
    float remaining{}, before{};
    void record(float speed, float delta) {
        if (remaining <= 0 && delta < 2) {
            before = speed;
            remaining = 2 - delta;
        }
    }
    float advance(float speed, float delta) {
        if (remaining <= 0 || delta <= 0) return speed;
        const float part = std::min(remaining, delta);
        remaining = std::max(0.0f, remaining - part);
        return speed + (before - speed) * (part / delta);
    }
};

inline float ride_turn(float now, float target, float original, float step) {
    if (step >= 1.0f || target == now) return original;
    const double fraction = (double(original) - now) / (double(target) - now);
    if (!(fraction > 0 && fraction < 1)) return original;
    // The guest curve adds 0.1 ticks to every sample. Apply that bias once
    // per 30 Hz interval, even when the interval spans several pictures.
    const double rest = 1.0 - (2.0 + 0.1) / 120.0;
    return float(now + (double(target) - now) * (1 - std::pow(rest, 2 * step)));
}

// These are the scripted sequences, not the ambient wheel and splash loops
// that already run while Mario is free to move around the field.
inline bool wheel_sequence(std::string_view script) {
    return script == "RunR2_WheelHEI_EVENT" || script == "Run_Stuck_HEI" ||
           script == "Run_HeihoEscape";
}

// Scripts that pair waitframe(1.0f) with t += getFrameCount()/getFieldFrameCount().
// Returning 0.0f on waitframe(1.0f) suspends exactly one native tick so t matches
// true elapsed time at any high FPS while running smoothly every frame.
inline bool single_tick_delta_script(std::string_view script) {
    return script == "__inline_R2_KinopioBoots_2299" || script == "SetRotZ";
}

// Fixed-angle-per-waitframe(1.0f) spin loops paired with JumpToMSec calls.
inline bool fixed_30hz_wait_script(std::string_view script) {
    return script == "__inline_R2_KinopioBoots_2586" ||
           script == "__inline_R2_KinopioBoots_2746";
}

struct WheelSequenceClock {
    uint64_t until{};
    unsigned field{}, generation{};

    void observe(uint64_t tick, unsigned map, unsigned epoch) {
        // Cover the handoff between a parent script and its children.
        until = tick + 3;
        field = map;
        generation = epoch;
    }
    bool active(uint64_t tick, unsigned map, unsigned epoch) const {
        return until && tick <= until && field == map && generation == epoch;
    }
};

// The field Koopa adds a fixed displacement, then waits one frame before
// CheckHits. Other modules can use the same function name with different logic.
// The scheduler keeps its entry function (find) at context+8. A nested
// AngelScript call sets vm->currentFunction instead (USA 0x020A10BC).
template<class Read32, class ReadString>
inline bool koopa_chase_active(uint32_t context, uint32_t begin, uint32_t end,
                               Read32 read, ReadString stringAt) {
    if (context < begin || context > end - 4) return false;
    const auto vm = read(context);
    if (vm < begin || vm > end - 0x1c) return false;
    const auto fn = read(vm + 0x18);
    constexpr std::string_view chase = "ChaseStraight";
    if (fn < begin || fn > end - 0x40 || read(fn + 0x2c) != chase.size()) return false;
    const auto module = read(fn + 0x14);
    if (module < begin || module > end - 0x14) return false;
    return stringAt(module + 4) == "as_npc_nok" && stringAt(fn + 0x2c) == chase;
}

// One fixed displacement or angle per waitframe(1). The original 30 Hz
// update consumed two 60 Hz units before the script could run again.
struct FixedStepWait {
    float carry{};
    bool fixed{};

    float advance(float left, float delta60, bool first) {
        if (first) {
            fixed = left == 1.0f;
            if (fixed) left = 2.0f - carry;
            carry = 0;
        }
        const float next = left - delta60;
        // Carry uneven frame times, bounded by the same four-tick limit
        // as pmcs_frame_delta. The script still runs at most once per update.
        if (fixed && next <= 1e-5f) {
            carry = std::clamp(-next, 0.0f, 4.0f);
            return 0;
        }
        return next;
    }
};

// Coordinates one water wheel script (WaterWheelControl_L/R) with one-step
// Rotate_Speed pulse scripts (Run_Stuck_HEI, WW_L/R_HummerHit) so the pulse
// is consumed exactly once regardless of high-FPS phase or scheduler order.
struct WaterWheelChannel {
    FixedStepWait wait{};
    uint64_t turns{};
    uint64_t pulseTargetTurn{};
    bool seen{};
    bool pulsePending{};
    bool pulseGuardNext{};

    float advance_wheel(float left, float delta60, bool first) {
        seen = true;
        if (first) {
            ++turns;
            if (pulsePending && turns >= pulseTargetTurn) {
                pulsePending = false;
                pulseGuardNext = true;
                wait.carry = 0.0f;
            }
            const float next = wait.advance(left, delta60, true);
            if (pulseGuardNext) {
                pulseGuardNext = false;
                return std::max(next, 1e-3f);
            }
            return next;
        }
        if (pulsePending) {
            wait.carry = 0.0f;
            wait.fixed = false;
            return 0.0f;
        }
        return wait.advance(left, delta60, false);
    }

    float advance_pulse(float left, float delta60, bool first, uint64_t& targetTurn) {
        if (first) {
            if (seen && left == 1.0f) {
                targetTurn = turns + 1;
                pulsePending = true;
                pulseTargetTurn = std::max(pulseTargetTurn, targetTurn);
                return 1.0f;
            }
            targetTurn = 0;
            return left - delta60;
        }
        if (targetTurn == 0) return left - delta60;
        if (turns >= targetTurn) {
            targetTurn = 0;
            return 0.0f;
        }
        return 1.0f;
    }
};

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
    float previous{};
    bool running{};

    float advance(float current, float delta, int direction) {
        // A script can restart a countdown at the same guest address.
        if (running && current != expected) ticks = {};
        running = true;
        previous = current;
        expected = current + direction * ticks.advance(delta);
        return expected;
    }

    bool crossed_up(uint32_t target) const {
        return running && previous < float(target) && expected >= float(target);
    }
};

struct CountupStep {
    uint32_t value;
    bool hitTarget;
};

// Advance a 30 Hz integer count-up timer. When capAtTarget is true and cur < target,
// clamps value at target so a frame hitch cannot overshoot a one-shot equality check.
// hitTarget is true iff the counter crossed target on this step (cur < target && next >= target).
inline CountupStep advance_countup_30hz(IntegerTimer& timer, uint32_t cur, float delta30,
                                        uint32_t target = 0u, bool capAtTarget = false) {
    const float raw = timer.advance(float(cur), delta30, +1);
    uint32_t next = raw > 0.0f ? uint32_t(raw) : 0u;
    if (capAtTarget && target > 0u && cur < target && next > target) {
        next = target;
        timer.expected = float(next);
    }
    const bool hit = (target > 0u) && (cur < target) && (next >= target);
    return {next, hit};
}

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

struct WindSample {
    float phase;
    uint32_t idx0;
    uint32_t idx1;
    float frac;
};

inline WindSample wind_sample_step(float phase, uint32_t len) {
    if (len == 0u) return {0.0f, 0u, 0u, 0.0f};
    const float flen = float(len);
    if (!std::isfinite(phase) || phase < 0.0f) {
        phase = 0.0f;
    } else if (phase >= flen) {
        phase = std::fmod(phase, flen);
        if (!std::isfinite(phase) || phase < 0.0f || phase >= flen) phase = 0.0f;
    }
    const uint32_t idx0 = std::min(uint32_t(phase), len - 1u);
    const uint32_t idx1 = (idx0 + 1u < len) ? (idx0 + 1u) : 0u;
    const float frac = std::clamp(phase - float(idx0), 0.0f, 1.0f);
    return {phase, idx0, idx1, frac};
}

// Accumulates elapsed 60 Hz frames across multi-tick waitframe(1.0f) suspends
// so scripts reading getFieldFrameCount()/getBattleFrameCount()/getFrameCount()
// on resume receive the true elapsed 60 Hz frames instead of a single sub-1.0 tick
// (which AngelScript fTOi truncates to 0 above 60 FPS).
struct ScriptWaitFrameDelta {
    double accum60{};
    double readyDelta60{};
    uint64_t finishTick{};
    uint64_t consumeTick{};
    bool active{};
    bool readyValid{};

    void record_wait_for(double left, double target, double tol,
                         double delta60, double next, bool first, uint64_t tick) {
        if (first) {
            readyValid = false;
            consumeTick = 0;
            if (target > 0.0 && std::abs(left - target) <= tol) {
                active = true;
                accum60 = 0.0;
            } else {
                active = false;
                accum60 = 0.0;
                return;
            }
        }
        if (!active) return;
        if (std::isfinite(delta60) && delta60 > 0.0) {
            accum60 += delta60;
        }
        if (next <= 0.0) {
            double out = accum60;
            if (out >= 1.0 - 1e-4 && out < 1.0) out = 1.0;
            readyDelta60 = out;
            finishTick = tick;
            consumeTick = 0;
            readyValid = (out > 0.0);
            active = false;
            accum60 = 0.0;
        }
    }

    void record_wait(double left, double delta60, double next, bool first, uint64_t tick) {
        record_wait_for(left, 1.0, 1e-4, delta60, next, first, tick);
    }

    void record_wait_msec(double leftMs, double delta60, double nextMs, double msPerFrame,
                          bool first, uint64_t tick) {
        record_wait_for(leftMs, msPerFrame, 0.1, delta60, nextMs, first, tick);
    }

    static double step_wait_msec(double leftMs, double stepMs) {
        const double next = leftMs - stepMs;
        // Snap tiny float32 rounding residuals (e.g. 16.666666f - 4*4.1666665f at 240 FPS) to 0.
        return (next > 0.0 && next <= 1e-3) ? 0.0 : next;
    }

    float consume_frame_count(float orig, uint64_t tick) {
        if (!std::isfinite(orig) || orig <= 0.0f) return orig;
        if (!readyValid) return orig;
        if (consumeTick == 0) {
            if (tick <= finishTick) return orig;
            if (tick - finishTick > 2) {
                readyValid = false;
                return orig;
            }
            consumeTick = tick;
            return float(readyDelta60);
        }
        if (tick == consumeTick) return float(readyDelta60);
        readyValid = false;
        return orig;
    }
};

struct BlockCardLaunch {
    float speed;
    float nudge;
    bool flipAngle;
};

// f_022609A8 only advances horizontal XZ motion when speed (item+0x350) > 0.0f.
// Convert negative speeds to positive magnitude and signal a 180-degree angle flip.
inline BlockCardLaunch block_card_launch(float speed) {
    if (!std::isfinite(speed)) return {0.32f, 0.25f, false};
    const bool flip = (speed < 0.0f);
    const float mag = std::max(0.32f, std::abs(speed) * 2.2f);
    return {mag, 0.25f, flip};
}

struct BlockCardPush {
    bool shouldPush;
    float targetX;
    float targetZ;
    float distance;
    float targetDistance;
};

// Compute the apex XZ position so a card clears MOBJ_Block_Hatena's collider
// ([-1.25, +1.25]) with margin before falling back down.
inline BlockCardPush block_card_push(float x, float z, float originX, float originZ,
                                     bool bonus, float landingX, float clearance = 4.25f) {
    const float dx = x - originX;
    const float dz = z - originZ;
    const float distance = std::max(std::abs(dx), std::abs(dz));
    const float landingZ = clearance + 7.0f;
    if (!bonus && distance >= clearance) {
        return {false, x, z, distance, clearance};
    }
    if (bonus) {
        return {true, landingX, landingZ, distance, landingZ};
    }
    const float scale = (distance > 0.001f) ? (clearance / distance) : 0.0f;
    const float targetX = originX + (scale > 0.0f ? dx * scale : clearance);
    const float targetZ = originZ + (scale > 0.0f ? dz * scale : 0.0f);
    return {true, targetX, targetZ, distance, clearance};
}

// Keep bouncing ?-block floor collision suppressed for tracked cards while rising
// or still at/below spawnY even across a frame hitch (delta60 >= 2.0f).
inline bool ignore_block_floor(bool nativeMode, float delta60, float currY, float prev2Y,
                               bool trackedBlockCard, bool cardRose, float spawnY) {
    if (!nativeMode) return false;
    if (trackedBlockCard && (!cardRose || currY > prev2Y || currY <= spawnY)) {
        return true;
    }
    return delta60 < 2.0f && currY > prev2Y;
}
}
