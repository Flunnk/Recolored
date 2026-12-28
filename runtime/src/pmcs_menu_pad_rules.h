// Geometric box navigation and FPS-independent repeat rules for touch menus.
// Derived from SomeComputerGuy/paintsplash runtime/src/menu_pad.h and menu_pad_rules.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace pmcs::menupad {

enum class Dir : uint8_t {
    None = 0,
    Left = 1,
    Right = 2,
    Up = 3,
    Down = 4,
};

struct Box {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;

    float cx() const { return (x0 + x1) * 0.5f; }
    float cy() const { return (y0 + y1) * 0.5f; }
    float w() const { return x1 - x0; }
    float h() const { return y1 - y0; }
};

inline int next_box(const Box* boxes, size_t n, const Box& from, Dir dir) {
    if (!boxes || n == 0 || dir == Dir::None) return -1;
    int best = -1;
    float least = 0.0f;
    const bool sideways = (dir == Dir::Left || dir == Dir::Right);
    const float sign = (dir == Dir::Left || dir == Dir::Up) ? -1.0f : 1.0f;
    for (size_t i = 0; i < n; ++i) {
        const Box& b = boxes[i];
        const float ahead = sign * (sideways ? (b.cx() - from.cx()) : (b.cy() - from.cy()));
        const float half = (sideways ? (from.w() + b.w()) : (from.h() + b.h())) * 0.5f;
        if (ahead <= half * 0.5f) continue;
        const float gap = sideways
            ? std::max(b.y0 - from.y1, from.y0 - b.y1)
            : std::max(b.x0 - from.x1, from.x0 - b.x1);
        const float off = std::fabs(sideways ? (b.cy() - from.cy()) : (b.cx() - from.cx()));
        const float cost = std::max(ahead - half, 0.0f) + 3.0f * std::max(gap, 0.0f) + 0.3f * off;
        if (best < 0 || cost < least) {
            best = static_cast<int>(i);
            least = cost;
        }
    }
    return best;
}

inline Dir direction_from_input(uint32_t buttons, float lx, float ly, Dir last,
                                uint32_t kLeft, uint32_t kRight, uint32_t kUp, uint32_t kDown) {
    if (buttons & kLeft) return Dir::Left;
    if (buttons & kRight) return Dir::Right;
    if (buttons & kUp) return Dir::Up;
    if (buttons & kDown) return Dir::Down;
    const float need = (last == Dir::None) ? 0.50f : 0.35f;
    const float ax = std::fabs(lx);
    const float ay = std::fabs(ly);
    if (std::max(ax, ay) < need) return Dir::None;
    const bool wasSideways = (last == Dir::Left || last == Dir::Right);
    const bool wasUpright = (last == Dir::Up || last == Dir::Down);
    const bool sideways = wasSideways ? (ax * 1.3f >= ay)
                        : wasUpright  ? (ax > ay * 1.3f)
                                      : (ax >= ay);
    if (sideways) return (lx < 0.0f) ? Dir::Left : Dir::Right;
    return (ly > 0.0f) ? Dir::Up : Dir::Down;
}

// FPS-independent repeat matching Paint Splash's kFirst = 10, kNext = 4 at 30 Hz.
struct Repeat {
    static constexpr uint64_t kFirstMs = 333;
    static constexpr uint64_t kNextMs = 133;

    Dir last = Dir::None;
    uint64_t nextAtMs = 0;

    void reset() {
        last = Dir::None;
        nextAtMs = 0;
    }

    Dir step_ms(Dir now, uint64_t nowMs) {
        if (now != last) {
            last = now;
            nextAtMs = (now != Dir::None) ? (nowMs + kFirstMs) : 0;
            return now;
        }
        if (now == Dir::None || nowMs < nextAtMs) return Dir::None;
        nextAtMs = nowMs + kNextMs;
        return now;
    }
};

}  // namespace pmcs::menupad
