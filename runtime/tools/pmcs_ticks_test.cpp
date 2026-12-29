// Standalone C++20 regression tests. No game data or renderer required.
#include "../src/pmcs_ticks.h"
#include <cassert>
#include <initializer_list>
#include <limits>
#ifdef NDEBUG
#error "Build this standalone test with assertions enabled"
#endif

int main() {
    // The first 30 Hz interval after a script starts slow motion must
    // integrate the old speed, including a frame straddling the boundary.
    for (int hz : {30, 40, 60, 90, 120, 180, 240}) {
        const float d = 60.f / hz;
        pmcs::FieldSpeedCarry carry;
        carry.record(1.f, d);
        float total = d;
        for (int i = 1; i < hz; ++i) total += d * carry.advance(.25f, d);
        assert(std::abs(total - (2 + 58 * .25f)) < .0001f);
        float angle = 0;
        for (int i = 0; i < hz; ++i) {
            const float rest = 1.f - (d + .1f) / 120.f;
            angle = pmcs::ride_turn(angle, 1.f, angle + (1.f - angle) * (1 - rest * rest), d / 2);
        }
        assert(std::abs(angle - (1 - std::pow(1 - 2.1 / 120, 60))) < .00001);
    }
    assert(pmcs::ride_turn(1, 2, 1.25f, 1) == 1.25f);
    assert(pmcs::ride_turn(0, 0, 0, .5f) == 0);
    assert(pmcs::wheel_sequence("RunR2_WheelHEI_EVENT"));
    assert(pmcs::wheel_sequence("Run_Stuck_HEI"));
    assert(pmcs::wheel_sequence("Run_HeihoEscape"));
    assert(!pmcs::wheel_sequence("WaterWheelControl_R"));
    assert(!pmcs::wheel_sequence("R2_NijimiHEIHOEffect"));
    assert(!pmcs::wheel_sequence("RunR2_WheelHEI_Talk_Main"));
    pmcs::WheelSequenceClock scene;
    assert(!scene.active(0, 0, 0));
    for (unsigned t = 10; t <= 150; ++t) {
        scene.observe(t, 2, 4);
        assert(scene.active(t+1, 2, 4));
    }
    assert(scene.active(153, 2, 4));
    assert(!scene.active(154, 2, 4));
    assert(!scene.active(151, 3, 4)); // left the field
    assert(!scene.active(151, 2, 5)); // reloaded a state

    // The script runs again on the update after the countdown reaches zero.
    pmcs::FixedStepWait wheel;
    float remaining = 0;
    int turns = 0;
    auto update = [&](float delta) {
        const bool first = remaining <= 0;
        if (first) ++turns;
        remaining = wheel.advance(first ? 1.0f : remaining, delta, first);
    };
    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        const int before = turns;
        for (int i = 0; i < fps * 10; ++i) update(60.0f / fps);
        assert(turns - before == 300);
        assert(remaining == 0);
    }
    const int before = turns;
    for (int i = 0; i < 1000; ++i)
        for (float delta : {0.5f, 0.75f, 1.0f, 0.25f, 1.5f}) update(delta);
    assert(turns - before == 2000);
    assert(wheel.advance(5.0f, 0.5f, true) == 4.5f);
    assert(wheel.advance(0.25f, 0.5f, false) == -0.25f);
    assert(wheel.advance(1.0f, 0.5f, true) == 1.5f);
    assert(wheel.advance(1.5f, 4.0f, false) == 0);
    assert(wheel.advance(1.0f, 0.5f, true) == 0);
    assert(wheel.advance(1.0f, 1.0f, true) == 0);
    assert(wheel.advance(1.0f, 0.5f, true) == 1.5f);

    // A nested call keeps the entry function at context+8. Only the VM
    // changes from find to ChaseStraight, then back on return.
    auto activeCharge = [](std::string_view module, std::string_view current,
                           bool nested = true) {
        auto read = [&](uint32_t addr) -> uint32_t {
            switch (addr) {
                case 0x1000: return 0x1100; // context -> VM
                case 0x1008: return 0x1200; // entry -> find
                case 0x1118: return nested ? 0x1300 : 0x1200;
                case 0x1214: case 0x1314: return 0x1400;
                case 0x122c: return 4;
                case 0x132c: return uint32_t(current.size());
                default: return 0;
            }
        };
        auto stringAt = [&](uint32_t addr) -> std::string_view {
            switch (addr) {
                case 0x122c: return "find";
                case 0x132c: return current;
                case 0x1404: return module;
                default: return {};
            }
        };
        return pmcs::koopa_chase_active(0x1000, 0x1000, 0x1500, read, stringAt);
    };
    assert(!activeCharge("as_npc_nok", "ChaseStraight", false));
    assert(!activeCharge("as_npc_nok", "ChaseCommon"));
    assert(!activeCharge("as_npc_nok", "ChaseStraightX"));
    assert(!activeCharge("as_npc_nok", "ChaseStraighX"));
    assert(!activeCharge("", "ChaseStraight"));

    // Count MovePosition calls before the first 500 ms have elapsed.
    // The unpatched waitframe(1) can advance twice as far at 60/120 Hz.
    auto charge = [&](std::string_view module, std::string_view function, int fps) {
        pmcs::FixedStepWait wait;
        const float delta = 60.f / fps;
        float left = 0;
        int moves = 0;
        for (int i = 0; i < fps / 2; ++i) {
            const bool first = left <= 0;
            if (first) {
                ++moves;
                left = 1;
            }
            left = fps != 30 && activeCharge(module, function)
                ? wait.advance(left, delta, first) : left - delta;
        }
        return moves;
    };
    for (int fps : {30, 40, 60, 90, 92, 120, 180, 240})
        assert(charge("as_npc_nok", "ChaseStraight", fps) == 15);
    assert(charge("as_npc_whei", "ChaseStraight", 120) == 30);
    assert(charge("as_npc_nok", "returns", 90) == 23);

    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        pmcs::IntegerTimer countdown, counter;
        pmcs::ActionSamples samples;
        pmcs::TickBudget loop;
        float left = 60, elapsed = 0;
        int history = 0, iterations = 0;
        for (int frame = 0; frame < fps; ++frame) {
            const float delta = 60.0f / fps;
            unsigned held = 0, trigger = 0;
            history += samples.advance(delta, held, trigger);
            iterations += loop.advance(delta);
            left = countdown.advance(left, delta, -1);
            elapsed = counter.advance(elapsed, delta, 1);
            assert(history == (frame + 1) * 60 / fps);
            assert(left == 60 - history && elapsed == history);
            assert(iterations == history);
        }
        assert(history == 60);
    }

    pmcs::ActionSamples action;
    unsigned held = 0x100, trigger = 0x100;
    assert(action.advance(0.5f, held, trigger) == 0);
    held = trigger = 0;
    assert(action.advance(1.75f, held, trigger) == 2);
    assert(held == 0x100 && trigger == 0x100);
    held = trigger = 0;
    assert(action.advance(0.75f, held, trigger) == 1);
    assert(!held && !trigger);

    pmcs::RepeatSamples tables[2];
    for (int i = 0; i < 120; ++i) {
        for (auto& table : tables) {
            unsigned down = i == 0 ? 1 : 0, up = i == 1 ? 1 : 0;
            assert(table.advance(0.5f, down, up) == (i & 1));
            if (i & 1) assert(down == (i == 1) && up == (i == 1));
        }
    }

    pmcs::IntegerTimer timer;
    assert(timer.advance(30, 0.5f, -1) == 30);
    assert(timer.advance(30, 0, -1) == 30);
    assert(timer.advance(30, 1.5f, -1) == 28);
    assert(timer.advance(28, 0.75f, -1) == 28);
    assert(timer.advance(60, 0.25f, -1) == 60); // new script

    pmcs::TickBudget jitter;
    int sum = 0;
    double elapsedTicks = 0;
    for (int i = 0; i < 1000; ++i)
        for (float d : {0.5f, 1.25f, 0.25f, 0.9995f, 1.0005f, 2.0f}) {
            elapsedTicks += d;
            sum += jitter.advance(d);
            assert(sum == int(elapsedTicks));
        }

    // FractionalMoveTimer: exact distance and authentic 30 Hz duration across framerates.
    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        const float dt30 = 30.0f / fps;
        for (int frames : {20, 1}) {
            pmcs::FractionalMoveTimer mv;
            mv.reset(frames);
            double dist = 0.0;
            int ticks = 0;
            uint32_t slot = uint32_t(frames);
            while (slot > 0) {
                dist += mv.begin_step(dt30);
                slot = mv.finish_step(int(slot), dt30);
                ++ticks;
                assert(ticks < 1000);
            }
            assert(std::fabs(dist - double(frames)) < 1e-4);
            if ((frames * fps) % 30 == 0) {
                assert(ticks == (frames * fps) / 30);
            }
        }
    }

    // Edge case: frames = 0 still executes 1.0 unit of 30 Hz movement.
    {
        pmcs::FractionalMoveTimer mv;
        mv.reset(0);
        double dist = 0.0;
        uint32_t slot = 1;
        int ticks = 0;
        while (slot > 0) {
            dist += mv.begin_step(0.25f);
            slot = mv.finish_step(int(slot), 0.25f);
            ++ticks;
        }
        assert(ticks == 4);
        assert(std::fabs(dist - 1.0) < 1e-4);
    }

    // Edge case: variable/jittery delta30 (exact total 20.0, no overshoot).
    {
        pmcs::FractionalMoveTimer mv;
        mv.reset(20);
        const float dts[] = {0.1f, 0.75f, 0.25f, 1.3f, 0.4f, 0.6f, 0.2f, 0.8f};
        double dist = 0.0;
        uint32_t slot = 20;
        int i = 0;
        while (slot > 0) {
            const float dt = dts[i++ % 8];
            const float step = mv.begin_step(dt);
            assert(step >= 0.0f);
            dist += step;
            assert(dist <= 20.0 + 1e-4);
            slot = mv.finish_step(int(slot), dt);
            assert(i < 200);
        }
        assert(std::fabs(dist - 20.0) < 1e-4);
    }

    // Edge case: zero-speed frames call finish_step directly without begin_step.
    {
        pmcs::FractionalMoveTimer mv;
        mv.reset(10);
        uint32_t slot = 10;
        int ticks = 0;
        while (slot > 0) {
            slot = mv.finish_step(int(slot), 0.25f);
            ++ticks;
        }
        assert(ticks == 40);
    }

    // World Map node-arrival int16 cooldown (0 -> >= 5 in 60 Hz ticks):
    // must never stall at 0 above 60 FPS and must handle consecutive arrivals.
    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        const float delta60 = 60.0f / fps;
        pmcs::IntegerTimer arrival;
        for (int run = 0; run < 2; ++run) {
            int16_t timer = 0;
            int frames = 0;
            while (timer >= 0) {
                const float next = arrival.advance(float(timer), delta60, 1);
                timer = int16_t(next);
                ++frames;
                assert(frames < fps * 2);
                if (float(timer) >= 5.0f) {
                    timer = -1;
                }
            }
            const double expectedSec = (fps == 30) ? (3.0 / 30.0) : (5.0 / 60.0);
            const double actualSec = double(frames) / double(fps);
            assert(std::fabs(actualSec - expectedSec) <= (1.0 / double(fps)) + 1e-4);
        }
    }

    // Overworld dropped-item despawn lifetime (340 solid + 150 blink = 490 @ 30 Hz)
    // and 2-frame blink cycle (f_022C1EFC): must preserve 30 Hz duration and cadence
    // across all high-FPS rates and auto-reset on recycled item slots.
    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        const float delta30 = 30.0f / fps;
        pmcs::IntegerTimer lifetime;
        for (int run = 0; run < 2; ++run) {
            uint32_t elapsed = 0;
            int frames = 0;
            int solidFrames = -1;
            while (elapsed < 490u) {
                elapsed = uint32_t(lifetime.advance(float(elapsed), delta30, +1));
                ++frames;
                if (solidFrames < 0 && elapsed >= 340u) {
                    solidFrames = frames;
                }
                assert(frames < fps * 25);
            }
            const double expectedSolidSec = 340.0 / 30.0;
            const double expectedTotalSec = 490.0 / 30.0;
            assert(std::fabs(double(solidFrames) / double(fps) - expectedSolidSec) <= (1.0 / double(fps)) + 1e-4);
            assert(std::fabs(double(frames) / double(fps) - expectedTotalSec) <= (1.0 / double(fps)) + 1e-4);
        }
    }

    // Blink warning phase counter wraps >= 2 -> 0 at 30 Hz (120 FPS: 4 frames hidden, 4 visible).
    {
        pmcs::IntegerTimer blink;
        uint32_t phase = 0;
        bool visible = true;
        int visCount = 0;
        int hidCount = 0;
        for (int f = 0; f < 80; ++f) {
            if (phase == 0u) visible = false;
            else if (phase == 1u) visible = true;
            if (visible) ++visCount;
            else ++hidCount;
            phase = uint32_t(blink.advance(float(phase), 30.0f / 120.0f, +1));
            if (phase >= 2u) phase = 0u;
        }
        assert(visCount == 40 && hidCount == 40);
        // Verify exact 4-frame cadence per half-cycle at 120 FPS.
        pmcs::IntegerTimer blink2;
        uint32_t p2 = 0;
        for (int f = 0; f < 16; ++f) {
            const uint32_t expectedPhase = ((f / 4) % 2 == 0) ? 0u : 1u;
            assert(p2 == expectedPhase);
            p2 = uint32_t(blink2.advance(float(p2), 30.0f / 120.0f, +1));
            if (p2 >= 2u) p2 = 0u;
        }
    }

    // Script classifiers for R2_KinopioBoots high-FPS synchronization.
    assert(pmcs::single_tick_delta_script("__inline_R2_KinopioBoots_2299"));
    assert(pmcs::single_tick_delta_script("SetRotZ"));
    assert(!pmcs::single_tick_delta_script("WaterWheelControl_R"));
    assert(pmcs::fixed_30hz_wait_script("__inline_R2_KinopioBoots_2586"));
    assert(pmcs::fixed_30hz_wait_script("__inline_R2_KinopioBoots_2746"));
    assert(!pmcs::fixed_30hz_wait_script("__inline_R2_KinopioBoots_2299"));

    // Exact f_02457540 waitframe coroutine helper:
    // returns true when the script body resumes on this tick (false while suspended).
    struct WaitState {
        float left{};
        bool waiting{};
    };
    auto step_waitframe = [](WaitState& s, float arg, float delta60, auto&& hook) -> bool {
        if (!s.waiting) {
            s.left = arg;
            if (s.left <= 0.0f) return true;
            s.left = hook(s.left, delta60, true);
            s.waiting = true;
            return false;
        }
        if (s.left > 0.0f) {
            s.left = hook(s.left, delta60, false);
            return false;
        }
        s.waiting = false;
        return true;
    };

    // 1. WaterWheelChannel + Run_Stuck_HEI pulse handoff across FPS, starting phases,
    //    both scheduler orders, and a frame hitch (delta60 = 2.5f) on the pulse tick.
    for (int fps : {40, 60, 90, 120, 180, 240}) {
        const float nomDelta = 60.0f / float(fps);
        for (int phase = 0; phase < 8; ++phase) {
            for (bool wheelFirst : {true, false}) {
                for (bool withHitch : {false, true}) {
                    pmcs::WaterWheelChannel ch;
                    WaitState wheelW{}, pulseW{};
                    uint64_t pulseTarget = 0;
                    int tempR = 475;
                    int rotateSpeedR = 1;
                    bool stuckFlag = true;
                    bool pulseStarted = false;
                    bool pulseFinished = false;
                    int pulseStage = 0; // 0: start, 1: waiting, 2: done
                    int hitchUsed = 0;
                    int wheelStepsAfterPulse = 0;
                    int applied80Count = 0;

                    auto runWheel = [&](float dt) {
                        if (step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                                return ch.advance_wheel(l, d, first);
                            })) {
                            if (!stuckFlag || tempR < 475) {
                                if (rotateSpeedR == 80) ++applied80Count;
                                tempR += rotateSpeedR;
                                if (tempR > 480) tempR -= 480;
                            }
                            if (pulseStage == 1) ++wheelStepsAfterPulse;
                            // Immediately enter next waitframe(1.0f) like WaterWheelControl_R.
                            const bool resumed = step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                                return ch.advance_wheel(l, d, first);
                            });
                            assert(!resumed);
                        }
                    };

                    auto runPulse = [&](float dt) {
                        if (!pulseStarted || pulseFinished) return;
                        if (pulseStage == 0) {
                            stuckFlag = false;
                            rotateSpeedR = 80;
                            pulseStage = 1;
                            const bool resumed = step_waitframe(pulseW, 1.0f, dt, [&](float l, float d, bool first) {
                                return ch.advance_pulse(l, d, first, pulseTarget);
                            });
                            assert(!resumed);
                        } else if (pulseStage == 1) {
                            if (step_waitframe(pulseW, 1.0f, dt, [&](float l, float d, bool first) {
                                    return ch.advance_pulse(l, d, first, pulseTarget);
                                })) {
                                rotateSpeedR = 1;
                                pulseStage = 2;
                                pulseFinished = true;
                                assert(tempR == 75);
                                assert(applied80Count == 1);
                                assert(wheelStepsAfterPulse == 1);
                            }
                        }
                    };

                    // Warm up wheel so it is running in the target phase offset.
                    for (int t = 0; t < 16 + phase; ++t) {
                        runWheel(nomDelta);
                    }
                    pulseStarted = true;
                    for (int t = 0; t < fps * 2 && !pulseFinished; ++t) {
                        float dt = nomDelta;
                        if (withHitch && hitchUsed == 0 && t == 1) {
                            dt = 2.5f;
                            hitchUsed = 1;
                        }
                        if (wheelFirst) {
                            runWheel(dt);
                            runPulse(dt);
                        } else {
                            runPulse(dt);
                            runWheel(dt);
                        }
                    }
                    assert(pulseFinished);
                    assert(rotateSpeedR == 1);
                    assert(applied80Count == 1);
                    assert(tempR == 75 || (!wheelFirst && tempR == 76));

                    // Verify steady 30 Hz cadence resumes after the pulse.
                    const int beforeTurns = int(ch.turns);
                    for (int t = 0; t < fps * 5; ++t) {
                        runWheel(nomDelta);
                    }
                    const int actualTurns = int(ch.turns) - beforeTurns;
                    assert(actualTurns >= 149 && actualTurns <= 151);
                }
            }
        }
    }

    // 2. WaterWheelChannel fallback when wheel has never been seen: pulse does not hang.
    {
        pmcs::WaterWheelChannel ch;
        WaitState pulseW{};
        uint64_t target = 0;
        const bool r0 = step_waitframe(pulseW, 1.0f, 0.5f, [&](float l, float d, bool first) {
            return ch.advance_pulse(l, d, first, target);
        });
        assert(!r0 && target == 0);
        int ticks = 1;
        while (!step_waitframe(pulseW, 1.0f, 0.5f, [&](float l, float d, bool first) {
            return ch.advance_pulse(l, d, first, target);
        })) {
            ++ticks;
            assert(ticks < 10);
        }
        assert(ticks == 2);
    }

    // 3. Repeated WW_R_HummerHit pulse loop: each waitframe(1.0f) sees exactly 1 wheel advance.
    for (int fps : {60, 90, 120}) {
        const float dt = 60.0f / float(fps);
        pmcs::WaterWheelChannel ch;
        WaitState wheelW{}, hitW{};
        uint64_t target = 0;
        for (int t = 0; t < 10; ++t) {
            if (step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                    return ch.advance_wheel(l, d, first);
                })) {
                (void)step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                    return ch.advance_wheel(l, d, first);
                });
            }
        }
        for (int iter = 0; iter < 5; ++iter) {
            const uint64_t before = ch.turns;
            const bool r0 = step_waitframe(hitW, 1.0f, dt, [&](float l, float d, bool first) {
                return ch.advance_pulse(l, d, first, target);
            });
            assert(!r0);
            int guard = 0;
            while (true) {
                if (step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                        return ch.advance_wheel(l, d, first);
                    })) {
                    (void)step_waitframe(wheelW, 1.0f, dt, [&](float l, float d, bool first) {
                        return ch.advance_wheel(l, d, first);
                    });
                }
                if (step_waitframe(hitW, 1.0f, dt, [&](float l, float d, bool first) {
                        return ch.advance_pulse(l, d, first, target);
                    })) {
                    break;
                }
                assert(++guard < 20);
            }
            assert(ch.turns - before == 1);
        }
    }

    // 4. __inline_R2_KinopioBoots_2299 fall loop (waitframe(1.0f) -> 0.0f, t += delta60)
    //    and waitframe(50.0f) pre-delay across 30/40/60/90/120/180/240 FPS + jittered deltas.
    auto fall_wait_hook = [](float left, float delta60, bool first) -> float {
        if (first && left == 1.0f) return 0.0f;
        return left - delta60;
    };
    for (int fps : {30, 40, 60, 90, 120, 180, 240}) {
        const float dt = 60.0f / float(fps);
        WaitState fallW{};
        float t = 0.0f;
        int ticks = 0;
        int posUpdates = 0;
        bool hitSE36 = false;
        while (t < 60.0f) {
            if (std::fabs(t - 36.0f) < 1e-4f) hitSE36 = true;
            ++posUpdates;
            bool r0 = step_waitframe(fallW, 1.0f, dt, fall_wait_hook);
            assert(!r0);
            ++ticks;
            while (!step_waitframe(fallW, 1.0f, dt, fall_wait_hook)) {
                ++ticks;
                assert(ticks < 1000);
            }
            t += dt;
        }
        const double actualSec = double(ticks) / double(fps);
        assert(std::fabs(actualSec - 1.0) <= (1.0 / double(fps)) + 1e-4);
        assert(posUpdates == ticks); // updates smoothly every native tick
        if (fps == 30 || fps == 60 || fps == 120 || fps == 240) {
            assert(posUpdates == fps);
            assert(hitSE36);
        }

        // waitframe(50.0f) pre-fall delay stays 50/60 = 0.833 s at all framerates.
        WaitState delayW{};
        int delayTicks = 0;
        bool d0 = step_waitframe(delayW, 50.0f, dt, fall_wait_hook);
        assert(!d0);
        ++delayTicks;
        while (!step_waitframe(delayW, 50.0f, dt, fall_wait_hook)) {
            ++delayTicks;
            assert(delayTicks < 1000);
        }
        const double delaySec = double(delayTicks) / double(fps);
        assert(std::fabs(delaySec - (50.0 / 60.0)) <= (1.0 / double(fps)) + 1e-4);
    }
    // Jittered deltas around 60 FPS (must not fall to half speed).
    {
        const float jitterDts[] = {0.92f, 1.08f, 0.97f, 1.03f, 0.95f, 1.05f};
        WaitState fallW{};
        float t = 0.0f;
        double elapsed60 = 0.0;
        int ticks = 0;
        // First entry on tick 0
        bool r0 = step_waitframe(fallW, 1.0f, jitterDts[0], fall_wait_hook);
        assert(!r0);
        elapsed60 += jitterDts[0];
        ticks = 1;
        while (t < 60.0f) {
            const float dn = jitterDts[ticks % 6];
            if (step_waitframe(fallW, 1.0f, dn, fall_wait_hook)) {
                t += dn;
                if (t >= 60.0f) break;
                const bool again = step_waitframe(fallW, 1.0f, dn, fall_wait_hook);
                assert(!again);
            }
            elapsed60 += dn;
            ++ticks;
            assert(ticks < 200);
        }
        assert(ticks == 60 || ticks == 61); // 60-tick float sum rounds to 59.999996f
        assert(std::fabs(elapsed60 - 60.0) <= 1.2);
    }

    // 5. WindRotTbl linear sampler (wind_sample_step): fractional lookup, wrap,
    //    single-entry table, bad-phase sanitization, and multi-FPS phase parity.
    {
        // Fractional sampling within table
        const pmcs::WindSample s1 = pmcs::wind_sample_step(3.25f, 31u);
        assert(std::fabs(s1.phase - 3.25f) < 1e-6f);
        assert(s1.idx0 == 3u && s1.idx1 == 4u && std::fabs(s1.frac - 0.25f) < 1e-6f);

        // Wrap across last entry
        const pmcs::WindSample s2 = pmcs::wind_sample_step(30.5f, 31u);
        assert(std::fabs(s2.phase - 30.5f) < 1e-6f);
        assert(s2.idx0 == 30u && s2.idx1 == 0u && std::fabs(s2.frac - 0.5f) < 1e-6f);

        // Overflow modulo wrap preserving fractional continuity
        const pmcs::WindSample s3 = pmcs::wind_sample_step(31.25f, 31u);
        assert(std::fabs(s3.phase - 0.25f) < 1e-6f);
        assert(s3.idx0 == 0u && s3.idx1 == 1u && std::fabs(s3.frac - 0.25f) < 1e-6f);

        // Single-entry table
        const pmcs::WindSample s4 = pmcs::wind_sample_step(0.5f, 1u);
        assert(s4.idx0 == 0u && s4.idx1 == 0u);
        const pmcs::WindSample s5 = pmcs::wind_sample_step(1.25f, 1u);
        assert(s5.idx0 == 0u && s5.idx1 == 0u);
        assert(std::fabs(s5.phase - 0.25f) < 1e-6f);

        // Negative / NaN phase sanitizes cleanly
        const pmcs::WindSample s6 = pmcs::wind_sample_step(-2.5f, 31u);
        assert(s6.phase == 0.0f && s6.idx0 == 0u && s6.idx1 == 1u && s6.frac == 0.0f);
        const pmcs::WindSample s7 = pmcs::wind_sample_step(std::nanf(""), 31u);
        assert(s7.phase == 0.0f && s7.idx0 == 0u && s7.idx1 == 1u && s7.frac == 0.0f);

        // Multi-FPS parity loop: 10 simulated seconds at 30/60/120/180 FPS
        const float step30 = 0.85f;
        const uint32_t tblLen = 31u;
        float refPhase = -1.0f;
        for (int fps : {30, 60, 120, 180}) {
            const float delta30 = 30.0f / float(fps);
            float phase = 0.0f;
            for (int f = 0; f < fps * 10; ++f) {
                phase += step30 * delta30;
                const pmcs::WindSample ws = pmcs::wind_sample_step(phase, tblLen);
                phase = ws.phase;
            }
            if (refPhase < 0.0f) refPhase = phase;
            else assert(std::fabs(phase - refPhase) < 1e-3f);
        }
    }

    // 6. ScriptWaitFrameDelta (as_npc_hei_roll / engine-wide waitframe(1.0f) + get*FrameCount()).
    {
        // a) as_npc_hei_roll displacement simulation over 2 seconds:
        //    int frame = (int)getFieldFrameCount(); pos.x += (float)frame * -0.24f; waitframe(1.0f);
        //    Exact -28.8 (-14.4 u/s) at 30/60/120/180/240 FPS; smooth non-zero at 90/144 FPS
        //    (and exact -28.8 for float-only loops at 90/144 FPS).
        for (int fps : {30, 60, 90, 120, 144, 180, 240}) {
            const double delta60 = 60.0 / double(fps);
            const int totalTicks = fps * 2;
            pmcs::ScriptWaitFrameDelta tracker;
            WaitState ws{};
            double posInt = 0.0;
            double posFloat = 0.0;
            // Prime the initial waitframe(1.0f) at tick 0 (as_npc_hei_roll waits in
            // while (!IsStart) waitframe(1.0f) before entering the movement loop).
            const bool initResumed = step_waitframe(ws, 1.0f, float(delta60), [&](float l, float d, bool first) {
                const double next = double(l) - double(d);
                tracker.record_wait(double(l), double(d), next, first, 0u);
                return float(next);
            });
            assert(!initResumed);
            for (int tick = 1; tick <= totalTicks; ++tick) {
                const bool resumed = step_waitframe(ws, 1.0f, float(delta60), [&](float l, float d, bool first) {
                    const double next = double(l) - double(d);
                    tracker.record_wait(double(l), double(d), next, first, uint64_t(tick));
                    return float(next);
                });
                if (resumed) {
                    const float fc = tracker.consume_frame_count(float(delta60), uint64_t(tick));
                    posInt += double(int(fc)) * -0.24;
                    posFloat += double(fc) * -0.24;
                    const bool again = step_waitframe(ws, 1.0f, float(delta60), [&](float l, float d, bool first) {
                        const double next = double(l) - double(d);
                        tracker.record_wait(double(l), double(d), next, first, uint64_t(tick));
                        return float(next);
                    });
                    assert(!again);
                }
            }
            if (fps == 30 || fps == 60 || fps == 120 || fps == 180 || fps == 240) {
                assert(std::fabs(posInt - (-28.8)) < 1e-2);
            } else {
                // 90 FPS & 144 FPS: previously 0.0! Now smooth non-zero movement.
                assert(posInt < -20.0);
            }
            assert(std::fabs(posFloat - (-28.8)) < 0.6);
        }

        // b) Multiple calls on the same resume tick (as_fld_damage pattern).
        {
            pmcs::ScriptWaitFrameDelta tr;
            tr.record_wait(1.0, 0.5, 0.5, true, 10);
            tr.record_wait(0.5, 0.5, 0.0, false, 11);
            // Resumes on tick 12: two consecutive reads must return 1.0f.
            assert(std::fabs(tr.consume_frame_count(0.5f, 12) - 1.0f) < 1e-6f);
            assert(std::fabs(tr.consume_frame_count(0.5f, 12) - 1.0f) < 1e-6f);
            // Tick 13 without a new waitframe(1.0f) falls back to orig.
            assert(std::fabs(tr.consume_frame_count(0.5f, 13) - 0.5f) < 1e-6f);
        }

        // c) Long wait (waitframe(60.0f)): passing through left == 1.0 mid-countdown
        //    (first == false) must NOT activate tracking or return 60.0f.
        {
            pmcs::ScriptWaitFrameDelta tr;
            tr.record_wait(60.0, 0.5, 59.5, true, 1);
            for (int t = 2; t <= 120; ++t) {
                const double left = 60.0 - 0.5 * (t - 1);
                tr.record_wait(left, 0.5, left - 0.5, false, uint64_t(t));
            }
            assert(std::fabs(tr.consume_frame_count(0.5f, 121) - 0.5f) < 1e-6f);
        }

        // d) Float rounding guard near 1.0f: 3 ticks of 0.33333f sum to 0.99999f -> clamped to 1.0f.
        {
            pmcs::ScriptWaitFrameDelta tr;
            tr.record_wait(1.0, 0.33333, 0.66667, true, 20);
            tr.record_wait(0.66667, 0.33333, 0.33334, false, 21);
            tr.record_wait(0.33334, 0.33333, -0.00001, false, 22);
            const float fc = tr.consume_frame_count(0.33333f, 23);
            assert(fc == 1.0f && int(fc) == 1);
        }

        // e) Single-tick native script (R2_KinopioBoots single_tick_delta_script):
        //    returns 0.5f (NOT clamped to 1.0f).
        {
            pmcs::ScriptWaitFrameDelta tr;
            tr.record_wait(1.0, 0.5, 0.0, true, 30);
            assert(std::fabs(tr.consume_frame_count(0.5f, 31) - 0.5f) < 1e-6f);
        }

        // f) Paused clock (orig == 0.0f) and stale expiry (tick - finishTick > 2).
        {
            pmcs::ScriptWaitFrameDelta tr;
            tr.record_wait(1.0, 0.5, 0.5, true, 40);
            tr.record_wait(0.5, 0.5, 0.0, false, 41);
            assert(tr.consume_frame_count(0.0f, 42) == 0.0f);
            assert(std::fabs(tr.consume_frame_count(0.5f, 45) - 0.5f) < 1e-6f);
        }
    }

    // 7. ?-block card launch, apex push, and floor-ignore hitch safety.
    {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kBlockHalf = 1.25f;
        constexpr float kClearance = 4.25f;

        // a) block_card_launch: positive, zero, -0.0f, negative, and non-finite speeds.
        {
            const auto l0 = pmcs::block_card_launch(0.0f);
            assert(std::fabs(l0.speed - 0.32f) < 1e-6f && l0.nudge == 0.25f && !l0.flipAngle);

            const auto lNegZero = pmcs::block_card_launch(-0.0f);
            assert(std::fabs(lNegZero.speed - 0.32f) < 1e-6f && !std::signbit(lNegZero.speed) &&
                   lNegZero.nudge == 0.25f && !lNegZero.flipAngle);

            const auto lSmallPos = pmcs::block_card_launch(0.05f);
            assert(std::fabs(lSmallPos.speed - 0.32f) < 1e-6f && !lSmallPos.flipAngle);

            const auto lPos = pmcs::block_card_launch(0.2f);
            assert(std::fabs(lPos.speed - 0.44f) < 1e-6f && !lPos.flipAngle);

            const auto lLargePos = pmcs::block_card_launch(1.0f);
            assert(std::fabs(lLargePos.speed - 2.2f) < 1e-6f && !lLargePos.flipAngle);

            const auto lSmallNeg = pmcs::block_card_launch(-0.05f);
            assert(std::fabs(lSmallNeg.speed - 0.32f) < 1e-6f && lSmallNeg.nudge == 0.25f && lSmallNeg.flipAngle);

            const auto lNeg = pmcs::block_card_launch(-0.5f);
            assert(std::fabs(lNeg.speed - 1.1f) < 1e-6f && lNeg.nudge == 0.25f && lNeg.flipAngle);

            const auto lNan = pmcs::block_card_launch(std::numeric_limits<float>::quiet_NaN());
            assert(std::fabs(lNan.speed - 0.32f) < 1e-6f && !lNan.flipAngle);

            const auto lInf = pmcs::block_card_launch(-std::numeric_limits<float>::infinity());
            assert(std::fabs(lInf.speed - 0.32f) < 1e-6f && !lInf.flipAngle);
        }

        // b) block_card_push: dead center, diagonal ratio preservation, already clear, bonus, NaN.
        {
            const auto center = pmcs::block_card_push(10.0f, -5.0f, 10.0f, -5.0f, false, 0.0f);
            assert(center.shouldPush);
            assert(std::fabs(center.targetX - (10.0f + kClearance)) < 1e-4f);
            assert(std::fabs(center.targetZ - (-5.0f)) < 1e-4f);
            assert(std::fabs(center.targetX - 10.0f) > kBlockHalf + 2.9f);

            const auto diag = pmcs::block_card_push(1.0f, 0.5f, 0.0f, 0.0f, false, 0.0f);
            assert(diag.shouldPush);
            assert(std::fabs(std::max(std::abs(diag.targetX), std::abs(diag.targetZ)) - kClearance) < 1e-4f);
            assert(std::fabs((diag.targetX / diag.targetZ) - 2.0f) < 1e-4f);

            const auto clear = pmcs::block_card_push(4.25f, 0.0f, 0.0f, 0.0f, false, 0.0f);
            assert(!clear.shouldPush);

            const auto beyond = pmcs::block_card_push(-1.0f, -6.0f, 0.0f, 0.0f, false, 0.0f);
            assert(!beyond.shouldPush);

            const auto bonus = pmcs::block_card_push(2.0f, 10.0f, 2.0f, 0.0f, true, -4.5f);
            assert(bonus.shouldPush);
            assert(std::fabs(bonus.targetX - (-4.5f)) < 1e-4f);
            assert(std::fabs(bonus.targetZ - 11.25f) < 1e-4f);
            assert(std::fabs(bonus.targetDistance - 11.25f) < 1e-4f);

            const auto bad = pmcs::block_card_push(std::numeric_limits<float>::quiet_NaN(),
                                                   std::numeric_limits<float>::quiet_NaN(),
                                                   3.0f, 4.0f, false, 0.0f);
            assert(bad.shouldPush && std::isfinite(bad.targetX) && std::isfinite(bad.targetZ));
            assert(std::fabs(bad.targetX - (3.0f + kClearance)) < 1e-4f);
            assert(std::fabs(bad.targetZ - 4.0f) < 1e-4f);
        }

        // c) ignore_block_floor: 30 FPS bypass, hitch safety while tracked, release on descent.
        {
            // !nativeMode always returns false.
            assert(!pmcs::ignore_block_floor(false, 1.0f, 5.0f, 4.0f, true, false, 4.0f));
            assert(!pmcs::ignore_block_floor(false, 0.5f, 5.0f, 4.0f, false, false, 0.0f));

            // Untracked items: 30 FPS (delta60 == 2.0f) returns false; high FPS returns currY > prev2Y.
            assert(!pmcs::ignore_block_floor(true, 2.0f, 5.0f, 4.0f, false, false, 0.0f));
            assert(pmcs::ignore_block_floor(true, 1.0f, 5.0f, 4.0f, false, false, 0.0f));
            assert(!pmcs::ignore_block_floor(true, 1.0f, 4.0f, 5.0f, false, false, 0.0f));

            // Tracked card during a frame hitch (delta60 = 3.0f / 4.0f):
            assert(pmcs::ignore_block_floor(true, 3.0f, 4.0f, 4.0f, true, false, 4.0f));
            assert(pmcs::ignore_block_floor(true, 4.0f, 6.0f, 5.0f, true, true, 4.0f));
            assert(pmcs::ignore_block_floor(true, 3.0f, 3.9f, 4.1f, true, true, 4.0f));

            // Post-apex descent above spawnY (even if still tracked) or untracked must NOT suppress floor.
            assert(!pmcs::ignore_block_floor(true, 3.0f, 17.5f, 17.8f, true, true, 4.0f));
            assert(!pmcs::ignore_block_floor(true, 1.0f, 17.5f, 17.8f, false, true, 4.0f));
        }

        // d) End-to-end simulation across 30/40/60/90/110/120/144/180/240 FPS with a mid-rise hitch.
        const int fpsList[] = {30, 40, 60, 90, 110, 120, 144, 180, 240};
        const float speeds[] = {-0.1f, -0.0f, 0.0f, 0.2f};
        const float angles[] = {0.0f, 45.0f, 135.0f, 270.0f};
        for (int fps : fpsList) {
            for (float initSpeed : speeds) {
                for (float initAngle : angles) {
                    const float originX = 12.0f, originY = 10.0f, originZ = -3.0f;
                    const auto launch = pmcs::block_card_launch(initSpeed);
                    assert(launch.speed > 0.0f);
                    float angle = initAngle;
                    if (launch.flipAngle) {
                        angle = std::fmod(angle + 180.0f, 360.0f);
                        if (angle < 0.0f) angle += 360.0f;
                    }
                    const float rad = angle * (kPi / 180.0f);
                    float x = originX + std::sin(rad) * launch.nudge;
                    float z = originZ + std::cos(rad) * launch.nudge;
                    float y = originY;
                    float prevX = x, prevY = y, prevZ = z;
                    float prev2X = x, prev2Y = y, prev2Z = z;
                    float vy = 1.2f; // in 30 Hz units (~0.6 per 60 Hz frame)
                    const float g = -0.08f; // apex ~9 units above origin in ~0.5 s
                    bool tracked = true, rose = false, hitApex = false;
                    const float baseDelta60 = 60.0f / float(fps);
                    bool hitchInjected = false;

                    for (int step = 0; step < fps * 2; ++step) {
                        const float delta60 = (fps > 30 && !hitchInjected && step == std::max(1, fps / 6))
                                                  ? 3.0f
                                                  : baseDelta60;
                        if (delta60 == 3.0f) hitchInjected = true;
                        const float delta30 = delta60 * 0.5f;

                        // f_022609FC history shift
                        prev2X = prevX; prev2Y = prevY; prev2Z = prevZ;
                        prevX = x; prevY = y; prevZ = z;

                        // Vertical integrator
                        const float nextY = y + vy * delta30 + 0.5f * g * delta30 * delta30;
                        const float nextVy = vy + g * delta30;
                        vy = nextVy;

                        // pmcs_card_step
                        if (tracked) {
                            if (nextY > y) {
                                rose = true;
                            } else if (rose && y > originY) {
                                const auto push = pmcs::block_card_push(x, z, originX, originZ, false, 0.0f);
                                if (push.shouldPush) {
                                    const float savedPrevY = prevY, savedPrev2Y = prev2Y;
                                    x = prevX = prev2X = push.targetX;
                                    z = prevZ = prev2Z = push.targetZ;
                                    assert(prevY == savedPrevY && prev2Y == savedPrev2Y);
                                    vy = std::min(vy, -0.08f);
                                }
                                const float maxDist = std::max(std::abs(x - originX), std::abs(z - originZ));
                                assert(maxDist >= kClearance - 1e-4f);
                                assert(std::max(std::abs(prevX - originX), std::abs(prevZ - originZ)) > kBlockHalf);
                                assert(std::max(std::abs(prev2X - originX), std::abs(prev2Z - originZ)) > kBlockHalf);
                                tracked = false;
                                hitApex = true;
                            }
                        }

                        // pmcs_ignore_floor during rise/hitch
                        const bool nativeCheck = (fps != 30);
                        if (tracked && nativeCheck && delta60 >= 2.0f && nextY >= y) {
                            assert(pmcs::ignore_block_floor(true, delta60, nextY, prev2Y, tracked, rose, originY));
                        }

                        // f_022609A8 horizontal motion (requires launch.speed > 0.0f)
                        if (launch.speed > 0.0f) {
                            x += std::sin(rad) * launch.speed * delta30;
                            z += std::cos(rad) * launch.speed * delta30;
                        }
                        y = nextY;

                        if (hitApex && y <= 0.0f) {
                            // Ensure landing position and sweep segment are completely outside [-1.25, +1.25].
                            assert(std::max(std::abs(x - originX), std::abs(z - originZ)) >= kClearance - 1e-4f);
                            assert(std::max(std::abs(prevX - originX), std::abs(prevZ - originZ)) >= kClearance - 1e-4f);
                            break;
                        }
                    }
                    assert(hitApex);
                }
            }
        }
    }

    // 8. wait_msec(16.666666f) + getFieldFrameCount() (RotateBallMario at Port Prisma and 67 scripts).
    {
        constexpr float kMsPerFrame = 16.666666f;
        constexpr float kTotalMs = 1600.0f; // 700 + 300 + 600 ms in TN_PortArea RunArriveTown
        for (int fps : {30, 60, 90, 120, 144, 180, 240}) {
            const float delta60 = 60.0f / float(fps);
            const float stepMs = delta60 * kMsPerFrame;
            pmcs::ScriptWaitFrameDelta tr;
            uint64_t tick = 0;
            float elapsedMs = 0.0f;
            float wallMs = 0.0f;
            bool waiting = false;
            bool first = true;
            float leftMs = 0.0f;
            int waitTicks = 0;
            while (elapsedMs < kTotalMs && tick < 20000) {
                if (!waiting) {
                    leftMs = kMsPerFrame;
                    waiting = true;
                    first = true;
                    waitTicks = 0;
                }
                if (first || leftMs > 0.0f) {
                    const double next = (fps == 30)
                        ? double(leftMs) - double(stepMs)
                        : pmcs::ScriptWaitFrameDelta::step_wait_msec(double(leftMs), double(stepMs));
                    if (fps != 30) {
                        tr.record_wait_msec(double(leftMs), double(delta60), next, double(kMsPerFrame), first, tick);
                    }
                    leftMs = float(next);
                    first = false;
                    ++waitTicks;
                    ++tick;
                    wallMs += stepMs;
                } else {
                    if (fps == 240) {
                        assert(waitTicks == 4);
                    }
                    const float fc = (fps == 30) ? delta60 : tr.consume_frame_count(delta60, tick);
                    elapsedMs += kMsPerFrame * fc;
                    waiting = false;
                }
            }
            // Rotation must finish in sync with the 1.60 s movement at every framerate.
            assert(elapsedMs >= kTotalMs);
            assert(std::fabs(wallMs - kTotalMs) < 50.0f);
        }

        // Long wait_msec(500.0f) must NOT activate tracking or leak stale readyValid.
        {
            pmcs::ScriptWaitFrameDelta tr;
            const double d60 = 0.5;
            const double stepMs = d60 * kMsPerFrame;
            // First arm a valid 1-frame wait:
            tr.record_wait_msec(kMsPerFrame, d60, kMsPerFrame - stepMs, kMsPerFrame, true, 1);
            tr.record_wait_msec(kMsPerFrame - stepMs, d60, 0.0, kMsPerFrame, false, 2);
            // Starting wait_msec(500.0f) must clear readyValid and return raw orig on resume.
            double left = 500.0;
            uint64_t t = 3;
            bool first = true;
            while (left > 0.0) {
                const double next = pmcs::ScriptWaitFrameDelta::step_wait_msec(left, stepMs);
                tr.record_wait_msec(left, d60, next, kMsPerFrame, first, t++);
                left = next;
                first = false;
            }
            assert(std::fabs(tr.consume_frame_count(0.5f, t) - 0.5f) < 1e-6f);
        }

        // Jittered 120 FPS (0.48 + 0.51 + 0.50 = 1.49): returns exact elapsed 60 Hz frames.
        {
            pmcs::ScriptWaitFrameDelta tr;
            double left = kMsPerFrame;
            const double j[3] = {0.48, 0.51, 0.50};
            for (int i = 0; i < 3; ++i) {
                const double step = j[i] * kMsPerFrame;
                const double next = pmcs::ScriptWaitFrameDelta::step_wait_msec(left, step);
                tr.record_wait_msec(left, j[i], next, kMsPerFrame, i == 0, uint64_t(10 + i));
                left = next;
            }
            assert(left <= 0.0);
            assert(std::fabs(tr.consume_frame_count(0.5f, 13) - 1.49f) < 1e-4f);
        }
    }

    // 9. Pull state-machine 30 Hz count-up pacing (FieldEvtTearOff / FieldTearOff / FieldPullTape).
    {
        // a) FieldEvtTearOff parity across 30/60/90/120/144/180/240 FPS
        constexpr uint32_t kPromptFrame = 10u;
        constexpr uint32_t kPullFrames = 45u;
        constexpr uint32_t kRecoverFrames = 60u;
        for (int fps : {30, 60, 90, 120, 144, 180, 240}) {
            const float d30 = 30.0f / float(fps);
            pmcs::IntegerTimer timer;
            uint32_t cur = 0u;
            int promptHits = 0;
            double promptTime = -1.0;
            double phase2Time = -1.0;
            double phase3Time = -1.0;
            int ticks = 0;
            while (phase3Time < 0.0 && ticks < 2000) {
                ++ticks;
                const auto step = pmcs::advance_countup_30hz(timer, cur, d30, kPromptFrame, false);
                cur = step.value;
                const double t = double(ticks) / double(fps);
                if (timer.crossed_up(kPromptFrame)) {
                    ++promptHits;
                    promptTime = t;
                    assert(step.hitTarget);
                } else {
                    assert(!step.hitTarget);
                }
                if (phase2Time < 0.0 && cur > kPullFrames) phase2Time = t;
                if (phase3Time < 0.0 && cur > kRecoverFrames) phase3Time = t;
            }
            const double tol = (1.0 / double(fps)) + 1e-3;
            assert(promptHits == 1);
            assert(std::fabs(promptTime - (10.0 / 30.0)) <= tol);
            assert(std::fabs(phase2Time - (46.0 / 30.0)) <= tol);
            assert(std::fabs(phase3Time - (61.0 / 30.0)) <= tol);
        }

        // b) Hitch resilience (delta30 = 2.0f)
        {
            pmcs::IntegerTimer uncapped;
            uint32_t cur = 9u;
            const auto s = pmcs::advance_countup_30hz(uncapped, cur, 2.0f, 10u, false);
            assert(s.value == 11u);
            assert(s.hitTarget);
            assert(uncapped.crossed_up(10u));
            const auto s2 = pmcs::advance_countup_30hz(uncapped, s.value, 0.25f, 10u, false);
            assert(!s2.hitTarget);
            assert(!uncapped.crossed_up(10u));

            pmcs::IntegerTimer cam4;
            const auto c4 = pmcs::advance_countup_30hz(cam4, 3u, 2.0f, 4u, true);
            assert(c4.value == 4u && c4.hitTarget && cam4.crossed_up(4u));

            pmcs::IntegerTimer cam30;
            const auto c30 = pmcs::advance_countup_30hz(cam30, 29u, 2.0f, 30u, true);
            assert(c30.value == 30u && c30.hitTarget && cam30.crossed_up(30u));
        }

        // c) Consecutive pull reset clears IntegerTimer remainder
        {
            pmcs::IntegerTimer timer;
            const float d30 = 30.0f / 120.0f;
            auto runPull = [&]() {
                uint32_t cur = 0u;
                int promptHits = 0;
                int ticks = 0;
                while (cur <= kRecoverFrames && ticks < 2000) {
                    ++ticks;
                    const auto step = pmcs::advance_countup_30hz(timer, cur, d30, kPromptFrame, false);
                    cur = step.value;
                    if (timer.crossed_up(kPromptFrame)) ++promptHits;
                }
                assert(promptHits == 1);
                return ticks;
            };
            const int firstTicks = runPull();
            // Advance one extra partial tick so remainder is non-zero before resetting cur = 0.
            (void)pmcs::advance_countup_30hz(timer, kRecoverFrames + 1u, d30);
            const int secondTicks = runPull();
            assert(firstTicks == secondTicks);
        }

        // d) Shared counter across phase transitions (FieldTearOff 5->6 and FieldPullTape 4->5)
        for (int fps : {60, 90, 120, 144, 180, 240}) {
            const float d30 = 30.0f / float(fps);
            pmcs::IntegerTimer timer;
            uint32_t cur = 0u;
            double t5 = -1.0;
            double t15 = -1.0;
            int ticks = 0;
            while (t15 < 0.0 && ticks < 1000) {
                ++ticks;
                cur = pmcs::advance_countup_30hz(timer, cur, d30).value;
                const double t = double(ticks) / double(fps);
                if (t5 < 0.0 && cur >= 5u) t5 = t;
                if (t15 < 0.0 && cur >= 15u) t15 = t;
            }
            const double tol = (1.0 / double(fps)) + 1e-3;
            assert(std::fabs(t5 - (5.0 / 30.0)) <= tol);
            assert(std::fabs(t15 - (15.0 / 30.0)) <= tol);
        }
    }
}
