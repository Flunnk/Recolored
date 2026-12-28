// Unit tests for pure Block 3 logic: Cutout lane assist, geometric box navigation, and Expand math.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "../src/pmcs_cutout_assist.h"
#include "../src/pmcs_menu_pad_rules.h"
#include "../src/pmcs_expand_math.h"

namespace {

bool approx(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

void test_cutout_assist() {
    using namespace pmcs::cutout_assist;

    // Straight L-shape: (100,100) -> (200,100) -> (200,200)
    const Line path = {{100.0f, 100.0f}, {200.0f, 100.0f}, {200.0f, 200.0f}};
    assert(approx(seg_len(path, 0), 100.0f));
    assert(approx(total_len(path), 200.0f));
    assert(approx(along(path, 0, 1.0f, 0.0f), 1.0f));
    assert(approx(along(path, 0, 0.0f, 1.0f), 0.0f));
    assert(approx(along(path, 1, 0.0f, 1.0f), 1.0f));

    // Far from corner: only segment 0 counts.
    assert(approx(fit(path, 20.0f, 0.0f, 1.0f), 0.0f));
    assert(approx(fit(path, 20.0f, 1.0f, 0.0f), 1.0f));

    // Within kCorner (30 px) of corner at x=200: downward stick aligns with segment 1.
    assert(approx(until_corner(path, 85.0f), 15.0f));
    assert(approx(fit(path, 85.0f, 0.0f, 1.0f), 1.0f));
    assert(approx(fit(path, 65.0f, 0.0f, 1.0f), 0.0f));  // 35 px before corner -> not yet in corner window

    // LaneGuide forward progression + corner traversal (VPAD +Y is up, screen +Y is down).
    LaneGuide guide;
    Point target{};
    const Line empty{};
    bool ok = guide.step({100.0f, 100.0f}, path, empty, 1.0f, 0.0f, 12.0f, 1000, target);
    assert(ok && guide.active());
    assert(approx(target.y, 100.0f) && target.x > 100.0f && target.x <= 132.0f);

    // Opposite stick on segment 0 cancels assist immediately.
    ok = guide.step({120.0f, 100.0f}, path, empty, -1.0f, 0.0f, 12.0f, 1016, target);
    assert(!ok && !guide.active());

    // Re-engage, move up to near corner, and push Down (VPAD stickY = -1) to turn onto segment 1.
    ok = guide.step({100.0f, 100.0f}, path, empty, 1.0f, 0.0f, 12.0f, 1020, target);
    assert(ok && guide.active());
    ok = guide.step({190.0f, 100.0f}, path, empty, 0.0f, -1.0f, 12.0f, 1033, target);
    assert(ok && guide.active());
    assert(target.x >= 180.0f && target.x <= 200.0f);

    // Opposite stick on segment 1 (VPAD stickY = +1, i.e., screen Up) cancels assist immediately.
    ok = guide.step({200.0f, 120.0f}, path, empty, 0.0f, 1.0f, 12.0f, 1066, target);
    assert(!ok && !guide.active());

    // Reverse closed loop selection (back path: w[0] precedes scissors at w[1], matching cut_line(true)).
    const Line backPath = {{200.0f, 100.0f}, {100.0f, 100.0f}, {100.0f, 200.0f}};
    ok = guide.step({100.0f, 100.0f}, path, backPath, 0.0f, -1.0f, 10.0f, 2000, target);
    assert(ok && guide.active());
    assert(approx(target.x, 100.0f) && target.y > 100.0f);

    // Off-line scissors detach after settle window.
    guide.reset();
    ok = guide.step({100.0f, 100.0f}, path, empty, 1.0f, 0.0f, 10.0f, 3000, target);
    assert(ok);
    ok = guide.step({100.0f, 220.0f}, path, empty, 1.0f, 0.0f, 10.0f, 3033, target);
    assert(!ok && !guide.active());

    // Deadzone resets guide.
    ok = guide.step({100.0f, 100.0f}, path, empty, 1.0f, 0.0f, 10.0f, 4000, target);
    assert(ok);
    ok = guide.step({100.0f, 100.0f}, path, empty, 0.05f, 0.0f, 10.0f, 4033, target);
    assert(!ok && !guide.active());

    std::puts("[ok] test_cutout_assist");
}

void test_menu_pad_rules() {
    using namespace pmcs::menupad;

    // 2x2 grid + irregular right tall box
    const Box boxes[] = {
        {0, 0, 100, 100},     // 0 top-left
        {120, 0, 220, 100},   // 1 top-right
        {0, 120, 100, 220},   // 2 bottom-left
        {120, 120, 220, 220}, // 3 bottom-right
        {260, 20, 360, 200},  // 4 tall side target
    };

    assert(next_box(boxes, 5, boxes[0], Dir::Right) == 1);
    assert(next_box(boxes, 5, boxes[0], Dir::Down) == 2);
    assert(next_box(boxes, 5, boxes[0], Dir::Left) == -1);
    assert(next_box(boxes, 5, boxes[0], Dir::Up) == -1);
    assert(next_box(boxes, 5, boxes[1], Dir::Right) == 4);
    assert(next_box(boxes, 5, boxes[3], Dir::Right) == 4);
    assert(next_box(boxes, 5, boxes[4], Dir::Left) >= 0);

    // Direction hysteresis (D-pad wins, stick holds direction until below 0.35).
    constexpr uint32_t kL = 1, kR = 2, kU = 4, kD = 8;
    assert(direction_from_input(kL, 0.9f, 0.0f, Dir::None, kL, kR, kU, kD) == Dir::Left);
    assert(direction_from_input(0, 0.40f, 0.0f, Dir::None, kL, kR, kU, kD) == Dir::None);
    assert(direction_from_input(0, 0.40f, 0.0f, Dir::Right, kL, kR, kU, kD) == Dir::Right);
    assert(direction_from_input(0, 0.25f, 0.0f, Dir::Right, kL, kR, kU, kD) == Dir::None);
    assert(direction_from_input(0, 0.60f, 0.65f, Dir::Right, kL, kR, kU, kD) == Dir::Right);

    // FPS-independent Repeat across 30, 60, 120, and 240 Hz over 1000 ms.
    auto count_repeats = [](double hz) {
        Repeat rep;
        int fires = 0;
        const double stepMs = 1000.0 / hz;
        for (int frame = 0; frame < static_cast<int>(hz); ++frame) {
            const uint64_t tMs = static_cast<uint64_t>(std::llround(frame * stepMs));
            if (rep.step_ms(Dir::Right, tMs) == Dir::Right) ++fires;
        }
        return fires;
    };
    const int c30 = count_repeats(30.0);
    const int c60 = count_repeats(60.0);
    const int c120 = count_repeats(120.0);
    const int c240 = count_repeats(240.0);
    // Initial press + ~5 repeats in 1s (333 + 5*133 = 998ms). Allow +/-1 quantization at 30 Hz.
    assert(c30 >= 5 && c30 <= 7);
    assert(std::abs(c60 - c30) <= 1);
    assert(std::abs(c120 - c60) <= 1);
    assert(std::abs(c240 - c120) <= 1);

    std::puts("[ok] test_menu_pad_rules");
}

void test_expand_math() {
    using namespace pmcs::expand_math;

    // Original 16:9 stays strictly off.
    const View v169 = view_for_aspect(16.0f / 9.0f);
    assert(!v169.on() && approx(v169.wide, 1.0f) && approx(v169.up, 1.0f) && approx(v169.down, 1.0f));

    // 16:10 expands vertically (tall).
    const View v1610 = view_for_aspect(16.0f / 10.0f);
    assert(v1610.on() && approx(v1610.wide, 1.0f) && v1610.up > 1.1f && approx(v1610.up, v1610.down));

    // 21:9 expands horizontally (wide).
    const View v219 = view_for_aspect(21.0f / 9.0f);
    assert(v219.on() && v219.wide > 1.3f && approx(v219.up, 1.0f) && approx(v219.down, 1.0f));

    // Clamping extremes (32:9 -> 21.5:9, 4:3 -> 16:10).
    const View v329 = view_for_aspect(32.0f / 9.0f);
    assert(v329.wide <= (21.5f / 9.0f) / (16.0f / 9.0f) + 0.02f);
    const View v43 = view_for_aspect(4.0f / 3.0f);
    assert(v43.up <= (16.0f / 9.0f) / (16.0f / 10.0f) + 0.02f);

    // map_touch: identity in 16:9 and fullPage; margin reject & clamp in centered wide menu.
    float tx = 0.0f, ty = 0.0f;
    assert(map_touch(0.25f, 0.75f, 1.0f, 1.0f, false, false, tx, ty));
    assert(approx(tx, 0.25f) && approx(ty, 0.75f));
    assert(map_touch(0.10f, 0.50f, 1.35f, 1.0f, true, false, tx, ty));
    assert(approx(tx, 0.10f) && approx(ty, 0.50f));
    assert(!map_touch(0.05f, 0.50f, 1.35f, 1.0f, false, false, tx, ty));
    assert(map_touch(0.05f, 0.50f, 1.35f, 1.0f, false, true, tx, ty) && approx(tx, 0.0f));
    assert(map_touch(0.50f, 0.50f, 1.35f, 1.0f, false, false, tx, ty) && approx(tx, 0.5f) && approx(ty, 0.5f));

    // map_overlay_point keeps center centered on 21:9 (non-fullPage).
    float sx = 0.0f, sy = 0.0f, sc = 0.0f;
    map_overlay_point(640.0f, 360.0f, 0.0f, 0.0f, 2560.0f, 1080.0f, 1.333333f, 1.0f, false, sx, sy, sc);
    assert(approx(sx, 1280.0f) && approx(sy, 540.0f));

    // map_overlay_point anchor modes in 21:9 fullPage (2560x1080 -> scale = 1.5).
    const float kWide219 = 1.333333f;
    map_overlay_point(274.0f, 324.0f, 0.0f, 0.0f, 2560.0f, 1080.0f, kWide219, 1.0f, true, sx, sy, sc, OverlayAnchor::Left);
    assert(approx(sc, 1.5f) && approx(sx, 274.0f * 1.5f) && approx(sy, 324.0f * 1.5f));
    map_overlay_point(1008.0f, 324.0f, 0.0f, 0.0f, 2560.0f, 1080.0f, kWide219, 1.0f, true, sx, sy, sc, OverlayAnchor::Right);
    assert(approx(sx, 2560.0f - (1280.0f - 1008.0f) * 1.5f));
    map_overlay_point(824.0f, 62.0f, 0.0f, 0.0f, 2560.0f, 1080.0f, kWide219, 1.0f, true, sx, sy, sc, OverlayAnchor::Center);
    assert(approx(sx, 1280.0f + (824.0f - 640.0f) * 1.5f));
    map_overlay_point(640.0f, 360.0f, 0.0f, 0.0f, 2560.0f, 1080.0f, kWide219, 1.0f, true, sx, sy, sc, OverlayAnchor::Guest);
    assert(approx(sx, 1280.0f) && approx(sy, 540.0f));
    // pinTop keeps Y unstretched when tall > 1.
    map_overlay_point(162.0f, 86.0f, 0.0f, 0.0f, 1920.0f, 1200.0f, 1.0f, 1.111111f, true, sx, sy, sc, OverlayAnchor::Left, true);
    assert(approx(sc, 1.5f) && approx(sx, 162.0f * 1.5f) && approx(sy, 86.0f * 1.5f));

    // Wide battle card row holds more cards than 16:9.
    const Row r169 = row(1.0f, 1.0f);
    const Row r219 = row(1.0f, 1.0f / v219.wide);
    assert(r219.cards >= r169.cards);

    // Battle Spin belt produces 1 piece at 16:9 and multiple seamless pieces at 21:9.
    const auto b169 = belt({1.0f, 1.0f});
    const auto b219 = belt({1.0f / v219.wide, 1.0f});
    assert(b169.size() == 1);
    assert(b219.size() >= 3);

    std::puts("[ok] test_expand_math");
}

}  // namespace

int main() {
    test_cutout_assist();
    test_menu_pad_rules();
    test_expand_math();
    std::puts("All Block 3 pure logic tests passed.");
    return 0;
}
