// Optional lane-assist geometry for interactive Cutout tracing with the Right Stick.
// Derived from SomeComputerGuy/paintsplash runtime/src/desktop/stick_pointer.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pmcs::cutout_assist {

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

using Line = std::vector<Point>;

inline constexpr float kDead = 0.18f;
inline constexpr float kCorner = 30.0f;
inline constexpr float kAgrees = 0.5f;
inline constexpr float kCancel = -0.35f;
inline constexpr float kReach = 70.0f;
inline constexpr float kLeadCap = 32.0f;
inline constexpr float kOnLine = 6.0f;
inline constexpr float kTurnFrom = 42.0f;
inline constexpr float kTurnTo = 49.0f;
inline constexpr float kBackward = 64.0f;
inline constexpr uint64_t kSettleMs = 250;
inline constexpr float kMaxX = 1279.0f;
inline constexpr float kMaxY = 719.0f;

inline float dist(const Point& a, const Point& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

inline float seg_len(const Line& way, size_t i) {
    return (i + 1 < way.size()) ? dist(way[i], way[i + 1]) : 0.0f;
}

inline float total_len(const Line& way) {
    float sum = 0.0f;
    for (size_t i = 0; i + 1 < way.size(); ++i) sum += seg_len(way, i);
    return sum;
}

inline size_t seg_at(const Line& way, float at) {
    if (way.size() < 2) return 0;
    size_t i = 0;
    float end = seg_len(way, 0);
    while (i + 2 < way.size() && at >= end - 0.01f) {
        ++i;
        end += seg_len(way, i);
    }
    return i;
}

inline float dist_before(const Line& way, size_t seg) {
    float sum = 0.0f;
    const size_t limit = std::min(seg, way.size() > 0 ? way.size() - 1 : 0);
    for (size_t i = 0; i < limit; ++i) sum += seg_len(way, i);
    return sum;
}

inline float along(const Line& way, size_t i, float dx, float dy) {
    const float l = seg_len(way, i);
    if (l <= 0.0f) return 0.0f;
    return ((way[i + 1].x - way[i].x) * dx + (way[i + 1].y - way[i].y) * dy) / l;
}

inline float until_corner(const Line& way, float at) {
    if (way.size() < 2) return 0.0f;
    const size_t i = seg_at(way, at);
    return std::max(0.0f, dist_before(way, i) + seg_len(way, i) - at);
}

inline float fit(const Line& way, float at, float dx, float dy) {
    if (way.size() < 2) return 0.0f;
    const size_t i = seg_at(way, at);
    const float fits = along(way, i, dx, dy);
    const float rest = until_corner(way, at);
    if (rest <= 0.0f) return 0.0f;
    if (rest < kCorner && i + 2 < way.size()) {
        return std::max(fits, along(way, i + 1, dx, dy));
    }
    return fits;
}

inline Point point_at(const Line& way, float at) {
    if (way.empty()) return {};
    if (way.size() == 1) return way[0];
    const size_t i = seg_at(way, at);
    const float l = seg_len(way, i);
    if (l <= 0.0f) return way[i];
    const float k = std::clamp((at - dist_before(way, i)) / l, 0.0f, 1.0f);
    return {way[i].x + (way[i + 1].x - way[i].x) * k,
            way[i].y + (way[i + 1].y - way[i].y) * k};
}

class LaneGuide {
public:
    void reset() {
        way_.clear();
        hasStart_ = false;
        gone_ = 0.0f;
        settledUntilMs_ = 0;
    }

    bool active() const { return !way_.empty(); }

    // stickX/stickY use VPAD axes (+X right, +Y up). Output coordinates are DRC pixels.
    bool step(Point scissors, const Line& ahead, const Line& back,
              float stickX, float stickY, float maxStepPx, uint64_t nowMs, Point& outTarget) {
        const float mag = std::hypot(stickX, stickY);
        if (!(mag > kDead)) {
            reset();
            return false;
        }
        const float dx = stickX / mag;
        const float dy = -stickY / mag;

        if (way_.empty()) {
            if (!try_begin(ahead, back, dx, dy, nowMs)) {
                return false;
            }
            if (!ahead.empty()) {
                start_ = ahead.front();
                hasStart_ = true;
            } else if (!back.empty()) {
                start_ = back.front();
                hasStart_ = true;
            } else {
                hasStart_ = false;
            }
        } else {
            if (!follow(scissors, nowMs)) {
                return false;
            }
            if (fit(way_, gone_, dx, dy) < kCancel) {
                reset();
                return false;
            }
        }

        if (way_.size() < 2) {
            reset();
            return false;
        }

        float to = gone_;
        float left = std::max(0.0f, maxStepPx);
        while (left > 0.0f && fit(way_, to, dx, dy) > kAgrees) {
            const float stepDist = std::min(left, until_corner(way_, to));
            if (stepDist <= 0.0f) break;
            to += stepDist;
            left -= stepDist;
        }

        if (hasStart_) {
            for (int guard = 0; guard < 16; ++guard) {
                const float dStart = dist(point_at(way_, to), start_);
                if (!(dStart > kTurnFrom && dStart < kTurnTo)) break;
                const float rest = until_corner(way_, to);
                if (rest <= 0.0f) break;
                to += std::min(1.0f, rest);
            }
        }

        const Point candidate = point_at(way_, to);
        if (dist(candidate, scissors) <= kReach) {
            gone_ = to;
        }

        Point target = point_at(way_, gone_);
        const float lead = dist(target, scissors);
        if (lead > kLeadCap && lead > 0.0f) {
            const float s = kLeadCap / lead;
            target.x = scissors.x + (target.x - scissors.x) * s;
            target.y = scissors.y + (target.y - scissors.y) * s;
        }
        outTarget.x = std::clamp(target.x, 0.0f, kMaxX);
        outTarget.y = std::clamp(target.y, 0.0f, kMaxY);
        return true;
    }

private:
    bool try_begin(const Line& ahead, const Line& back, float dx, float dy, uint64_t nowMs) {
        const Line* options[2] = {&ahead, &back};
        float best = kAgrees;
        int chosen = -1;
        float chosenStart = 0.0f;
        for (int i = 0; i < 2; ++i) {
            const Line& w = *options[i];
            if (w.size() < 2) continue;
            const float from = i ? seg_len(w, 0) : 0.0f;
            const float f = fit(w, from, dx, dy);
            if (f <= best) continue;
            best = f;
            chosen = i;
            chosenStart = i ? std::min(from + kBackward, total_len(w)) : 0.0f;
        }
        if (chosen < 0) return false;
        way_ = *options[chosen];
        gone_ = chosenStart;
        settledUntilMs_ = chosen ? (nowMs + kSettleMs) : 0;
        return true;
    }

    bool follow(Point scissors, uint64_t nowMs) {
        float begin = 0.0f;
        for (size_t i = 0; i + 1 < way_.size(); begin += seg_len(way_, i), ++i) {
            const float l = seg_len(way_, i);
            const float proj = std::clamp(along(way_, i, scissors.x - way_[i].x, scissors.y - way_[i].y), 0.0f, l);
            const float on = begin + proj;
            if (std::fabs(on - gone_) > 2.0f * kReach) continue;
            if (dist(point_at(way_, on), scissors) > kOnLine) continue;
            if (on > gone_ + kCorner) gone_ = on;
            return true;
        }
        if (nowMs >= settledUntilMs_) {
            reset();
            return false;
        }
        return true;
    }

    Line way_;
    Point start_{};
    bool hasStart_ = false;
    float gone_ = 0.0f;
    uint64_t settledUntilMs_ = 0;
};

}  // namespace pmcs::cutout_assist
