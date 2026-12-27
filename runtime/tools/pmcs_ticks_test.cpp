// Standalone C++20 regression tests. No game data or renderer required.
#include "../src/pmcs_ticks.h"
#include <cassert>
#include <initializer_list>
#ifdef NDEBUG
#error "Build this standalone test with assertions enabled"
#endif

int main() {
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
}
