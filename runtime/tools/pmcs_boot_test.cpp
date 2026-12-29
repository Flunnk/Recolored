// Standalone C++20 regression test, build with -Iruntime/src.
#include "pmcs_boot.h"
#include <cassert>

#ifdef NDEBUG
#error "Build this regression with assertions enabled"
#endif

int main() {
    using namespace pmcs;
    WarmupInput gate;
    auto read = [&](uint32_t buttons, bool touch = false) {
        input::PadState pad{};
        pad.buttons = buttons;
        pad.touch = touch;
        pad.lx = 0.7f;
        gate.filter(pad, warming());
        return pad;
    };

    // Warmup disabled: there is no boot-time release requirement.
    assert(read(input::kA).buttons == input::kA);
    warmup = WarmupStage::Compiling;
    assert(warming() && warm_percent() == 0); // still reading recipes
    warm_total = 200;
    warm_done = 93;
    assert(warm_percent() == 46);
    assert(!read(input::kA).buttons);
    assert(!read(0).buttons);
    warm_done = 200;
    assert(warm_percent() == 99 && warming()); // still publishing handles
    auto pad = read(input::kA | input::kPlus, true);
    assert(!pad.buttons && !pad.touch && pad.lx == 0.f);
    warmup = WarmupStage::Drained;
    assert(warming()); // waiting for demand compiles and the swap boundary
    assert(!read(input::kA, true).buttons);

    warmup = WarmupStage::Idle;
    pad = read(input::kA | input::kB, true);
    assert(pad.buttons == input::kB && !pad.touch && pad.lx == 0.7f);
    assert(!read(input::kA).buttons);
    assert(!read(0).buttons);
    pad = read(input::kA, true);
    assert(pad.buttons == input::kA && pad.touch);

    // An empty queue can terminate without a single counter increment.
    warm_total = warm_done = 0;
    warmup = WarmupStage::Drained;
    assert(warming() && warm_percent() == 0);
    assert(!read(0).buttons);
    warmup = WarmupStage::Idle;
    assert(read(input::kA).buttons == input::kA);
}
