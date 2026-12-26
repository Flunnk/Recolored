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
}
