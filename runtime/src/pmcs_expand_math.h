// Pure math and layout geometry helpers for real Ultrawide / Expand mode (16:10 .. 21.5:9).
// Derived from SomeComputerGuy/paintsplash title_view.h, card_layout.cpp, and list_layout.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

namespace pmcs::expand_math {

inline constexpr float kGameAspect = 16.0f / 9.0f;
inline constexpr float kMinExpandAspect = 16.0f / 10.0f;
inline constexpr float kMaxExpandAspect = 21.5f / 9.0f;
inline constexpr float kHalfWidth = 640.0f;
inline constexpr float kHalfHeight = 360.0f;
inline constexpr int kMostPieces = 260;
inline constexpr int kMostPagePieces = 128;

struct View {
    float wide = 1.0f;
    float up = 1.0f;
    float down = 1.0f;

    bool on() const { return wide > 1.0001f || (up + down) > 2.0002f; }
    float aspect() const { return kGameAspect * wide / ((up + down) * 0.5f); }
};

inline View whole_rows(const View& v) {
    auto snap = [](float side, float half) {
        return 1.0f + std::round((side - 1.0f) * half / 4.0f) * 4.0f / half;
    };
    return {snap(v.wide, kHalfWidth), snap(v.up, kHalfHeight), snap(v.down, kHalfHeight)};
}

inline View view_for_aspect(float requestedAspect) {
    if (!std::isfinite(requestedAspect) || requestedAspect <= 0.0f) return {};
    const float a = std::clamp(requestedAspect, kMinExpandAspect, kMaxExpandAspect);
    const float k = a / kGameAspect;
    View v;
    if (k > 1.01f) {
        v.wide = k;
    } else if (k < 0.99f) {
        const float tall = 1.0f / k;
        v.up = tall;
        v.down = tall;
    }
    return whole_rows(v);
}

inline bool map_touch(float u, float v, float wide, float tall,
                      bool fullPage, bool clampOutside, float& tx, float& ty) {
    if (fullPage || (wide <= 1.0001f && tall <= 1.0001f)) {
        if (!clampOutside && (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f)) return false;
        tx = std::clamp(u, 0.0f, 1.0f);
        ty = std::clamp(v, 0.0f, 1.0f);
        return true;
    }
    const float x = 0.5f + (u - 0.5f) * wide;
    const float y = 0.5f + (v - 0.5f) * tall;
    if (!clampOutside && (x < 0.0f || x > 1.0f || y < 0.0f || y > 1.0f)) return false;
    tx = std::clamp(x, 0.0f, 1.0f);
    ty = std::clamp(y, 0.0f, 1.0f);
    return true;
}

enum class OverlayAnchor : uint8_t { Guest, Center, Left, Right };

inline void map_overlay_point(float gx, float gy,
                              float bx, float by, float bw, float bh,
                              float wide, float tall, bool fullPage,
                              float& sx, float& sy, float& scale,
                              OverlayAnchor anchor = OverlayAnchor::Guest,
                              bool pinTop = false) {
    const float safeWide = (wide > 0.01f) ? wide : 1.0f;
    const float safeTall = (tall > 0.01f) ? tall : 1.0f;
    scale = std::min(bw / (1280.0f * safeWide), bh / (720.0f * safeTall));
    if (fullPage) {
        switch (anchor) {
        case OverlayAnchor::Left:
            sx = bx + gx * scale;
            break;
        case OverlayAnchor::Right:
            sx = bx + bw - (1280.0f - gx) * scale;
            break;
        case OverlayAnchor::Center:
            sx = bx + bw * 0.5f + (gx - 640.0f) * scale;
            break;
        case OverlayAnchor::Guest:
        default:
            sx = bx + (gx / 1280.0f) * bw;
            break;
        }
        sy = pinTop ? (by + gy * scale) : (by + (gy / 720.0f) * bh);
    } else {
        sx = bx + bw * 0.5f + (gx - 640.0f) * scale;
        sy = by + bh * 0.5f + (gy - 360.0f) * scale;
    }
}

struct Scale {
    float x = 1.0f;
    float y = 1.0f;
};

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

struct Corner {
    Point at;
    uint8_t u = 0;
    uint8_t v = 0;
};

using Piece = std::array<Corner, 4>;

enum class LayoutView { Battle, Menu };

struct Row {
    float step = 159.72f;
    float edge = 500.0f;
    int cards = 7;
};

struct Gap {
    float y;
    float share;
    float plain;
};
using Gaps = std::span<const Gap>;

struct Sheet {
    float half_width = kHalfWidth;
    float half_height = kHalfHeight;
    int pattern = 40;
    int periods = 1;
    float unit() const { return 2.0f * half_height / 255.0f; }
    float at(int v) const { return half_height - v * unit(); }
};

inline Scale room(float width, float height) {
    if (!(width > 0.0f) || !(height > 0.0f)) return {};
    const float k = width / height / kGameAspect;
    return {std::max(k, 1.0f), std::max(1.0f / k, 1.0f)};
}

inline Scale part(float width, float height) {
    const Scale r = room(width, height);
    return {1.0f / r.x, 1.0f / r.y};
}

inline Scale window(Scale p, float largest) {
    const float size = std::min(1.0f / p.y, largest);
    return {size * p.x, size * p.y};
}

inline Scale card(LayoutView view, float width, float height) {
    constexpr float kLargestCard = 1.54f;
    const Scale r = room(width, height);
    const float size = (view == LayoutView::Menu) ? std::min(r.y, kLargestCard) : 1.0f;
    return {size / r.x, size / r.y};
}

inline Row row(float size, float partX) {
    constexpr float kCardStep = 159.72f;
    constexpr float kHalfCard = 82.36f;
    constexpr float kRowEdge = 500.0f;
    constexpr float kBeside = 16.0f;
    const float step = kCardStep * size * partX;
    const float edge = std::min(kHalfWidth - (kHalfWidth - kRowEdge) * partX,
                                kHalfWidth - kBeside - kHalfCard * size);
    if (partX == 1.0f) return {step, edge, 1 + static_cast<int>(2.0f * edge / step)};
    const int beside = static_cast<int>(edge / step);
    return {step, std::min(edge, beside * step + (kRowEdge - 3.0f * kCardStep) * partX), 1 + 2 * beside};
}

inline Scale backdrop(float width, float height) {
    const Scale r = room(width, height);
    return {r.y, r.x};
}

inline Point place(Scale p, Point pt) {
    const float x = std::clamp(pt.x, -kHalfWidth, kHalfWidth);
    const float y = std::clamp(pt.y, -kHalfHeight, kHalfHeight);
    return {x + (pt.x - x) * p.x, y + (pt.y - y) * p.y};
}

inline Point place_in_top_bar(Scale p, Point pt) {
    return {pt.x * p.x, kHalfHeight - (kHalfHeight - pt.y) * p.y};
}

inline Point below_top_bar(Scale p, Point pt) {
    return {place(p, pt).x, place_in_top_bar(p, pt).y};
}

inline float across(float partX, float x, bool tab) {
    constexpr float kSide = 440.0f;
    constexpr float kMiddleTab = 19.0f;
    constexpr float kThirdOfTabs = 525.0f;
    const float more = kHalfWidth * (1.0f - partX);
    return x * partX + (std::fabs(x) > kSide ? std::copysign(more, x)
                       : tab ? (more * (x - kMiddleTab) / kThirdOfTabs) : 0.0f);
}

inline float keep_to_edge(float p, float half, float v) {
    return (v == 0.0f) ? 0.0f : std::copysign(half - (half - std::fabs(v)) * p, v);
}

inline Point keep_to_edges(Scale p, Point pt) {
    return {keep_to_edge(p.x, kHalfWidth, pt.x), keep_to_edge(p.y, kHalfHeight, pt.y)};
}

inline Scale table(Scale cardScale, Point& centre) {
    constexpr float kTableHalfHeight = 240.0f * 1.04f;
    constexpr float kTableBelow = 8.0f;
    const float half = kTableHalfHeight * cardScale.y;
    const float upper = centre.y + half;
    const float grow = std::max(1.0f / cardScale.x, (upper + kHalfHeight + kTableBelow) / (2.0f * half));
    if (grow <= 1.0f) return cardScale;
    centre.y = upper - half * grow;
    return {cardScale.x * grow, cardScale.y * grow};
}

inline Point touch_border(Scale p, Point pt) {
    auto line = [](float scale, float half, float width, float v) {
        if (std::fabs(v) < 1.0f || std::fabs(v) > half - 1.0f) return v;
        return std::copysign(half - width * scale, v);
    };
    return {line(p.x, kHalfWidth, 112.0f, pt.x), line(p.y, kHalfHeight, 96.0f, pt.y)};
}

inline float extra_height(Scale p) { return 2.0f * kHalfHeight * (1.0f / p.y - 1.0f); }
inline float extra_side(Scale p) { return kHalfWidth * (1.0f / p.x - 1.0f); }

inline std::vector<Piece> three_slices(float half, float half_height, float side, uint8_t cap, uint8_t top) {
    const uint8_t end = 255;
    const float corner = 2.0f * half * cap / 255.0f;
    const float left = -half - side;
    const float right = half + side;
    std::vector<Piece> pieces;
    auto add = [&](float x0, float x1, uint8_t u0, uint8_t u1) {
        pieces.push_back({{{{x0, -half_height}, u0, end}, {{x1, -half_height}, u1, end},
                           {{x1, half_height}, u1, top}, {{x0, half_height}, u0, top}}});
    };
    add(left, left + corner, 0, cap);
    add(left + corner, right - corner, cap, static_cast<uint8_t>(end - cap));
    add(right - corner, right, static_cast<uint8_t>(end - cap), end);
    return pieces;
}

inline std::vector<Piece> wide_picture(float side, int pattern, float size = 1.0f) {
    constexpr float kUnit = 2.0f * kHalfWidth / 255.0f;
    const int end = 255;
    const int more = static_cast<int>(std::ceil(std::max(0.0f, side) / kUnit));
    std::vector<Piece> pieces;
    auto add = [&](float x, int from, int to) {
        const float left = x * size;
        const float right = (x + (to - from) * kUnit) * size;
        pieces.push_back({{{{left, -kHalfHeight}, static_cast<uint8_t>(from), 255},
                           {{right, -kHalfHeight}, static_cast<uint8_t>(to), 255},
                           {{right, kHalfHeight}, static_cast<uint8_t>(to), 0},
                           {{left, kHalfHeight}, static_cast<uint8_t>(from), 0}}});
    };
    add(-kHalfWidth, 0, end);
    for (int done = 0; done < more; done += pattern) {
        const int slice = std::min(pattern, more - done);
        add(-kHalfWidth - (done + slice) * kUnit, pattern - slice, pattern);
        add(kHalfWidth + done * kUnit, end - pattern, end - pattern + slice);
    }
    return pieces;
}

inline float drop(Gaps gaps, float extra, float y) {
    float share = 0.0f;
    for (const Gap& g : gaps) {
        if (y < g.y) share += g.share;
    }
    return share * extra;
}

inline std::vector<Piece> tall_picture(Gaps gaps, float extra, Sheet sheet = {}) {
    const float unit = sheet.unit();
    const float half = sheet.half_width;
    std::vector<Piece> pieces;
    float at = sheet.half_height;
    auto add = [&](int from, int to, float height) {
        pieces.push_back({{{{-half, at - height}, 0, static_cast<uint8_t>(to)},
                           {{half, at - height}, 255, static_cast<uint8_t>(to)},
                           {{half, at}, 255, static_cast<uint8_t>(from)},
                           {{-half, at}, 0, static_cast<uint8_t>(from)}}});
        at -= height;
    };
    auto rowIdx = [&](float y) { return static_cast<int>(std::lround((sheet.half_height - y) / unit)); };
    int from = 0;
    for (const Gap& g : gaps) {
        const int to = rowIdx(g.y);
        const int plain = rowIdx(g.plain);
        add(from, to, (to - from) * unit);
        from = to;
        const float height = extra * g.share;
        const float period = sheet.pattern * unit / sheet.periods;
        if (height < 1.0f) continue;
        const int rows = static_cast<int>(std::lround(std::max(1.0f, std::round(height / period)) * sheet.pattern / sheet.periods));
        for (int done = 0, v = plain + ((to - plain) % sheet.pattern + sheet.pattern) % sheet.pattern; done < rows; v = plain) {
            const int slice = std::min(plain + sheet.pattern - v, rows - done);
            add(v, v + slice, height * slice / rows);
            done += slice;
        }
    }
    add(from, 255, at + sheet.half_height + extra);
    return pieces;
}

inline std::vector<Piece> dashed_frame(Scale p) {
    constexpr float kFrameWidth = 1128.0f;
    constexpr float kFrameHeight = 608.0f;
    constexpr float kPicture = 255.0f;
    constexpr float kFrameLeft = kHalfWidth - kFrameWidth / 2.0f;
    constexpr float kFrameTop = kHalfHeight - kFrameHeight / 2.0f;
    static constexpr int kMostDashes = 47;
    constexpr uint8_t kUpperGaps[] = {12, 27, 42, 58, 74, 89, 105, 121, 137, 153, 168, 183, 198, 212, 227, 241};
    constexpr uint8_t kLowerGaps[] = {14, 29, 44, 60, 77, 93, 109, 126, 143, 159, 176, 192, 208, 223, 239};
    constexpr uint8_t kLeftGaps[] = {25, 50, 76, 102, 128, 155, 182, 209, 235};
    constexpr uint8_t kRightGaps[] = {20, 42, 65, 88, 111, 136, 160, 185, 210, 234};
    constexpr uint8_t kUpperDepth = 14, kLowerDepth = 13, kLeftDepth = 7, kRightDepth = 7;

    struct Span { float at; uint8_t from, to; };
    auto dashes = [](std::span<const uint8_t> gaps, float unit, float extra) {
        const int have = static_cast<int>(gaps.size()) - 1;
        const float length = (gaps.back() - gaps.front()) * unit;
        const int count = std::min(static_cast<int>(std::lround(have * (length + extra) / length)), kMostDashes);
        float used = 0.0f;
        for (int i = 0; i < count; ++i) used += (gaps[i % have + 1] - gaps[i % have]) * unit;
        const float spread = (length + extra - used) / count;
        std::vector<Span> spans;
        float at = gaps.front() * unit + spread / 2.0f;
        for (int i = 0; i < count; ++i) {
            spans.push_back({at, gaps[i % have], gaps[i % have + 1]});
            at += (gaps[i % have + 1] - gaps[i % have]) * unit + spread;
        }
        return spans;
    };

    const float unitX = kFrameWidth / kPicture;
    const float unitY = kFrameHeight / kPicture;
    const float extraX = 2.0f * kHalfWidth / p.x - 2.0f * kHalfWidth;
    const float extraY = 2.0f * kHalfHeight / p.y - 2.0f * kHalfHeight;
    std::vector<Piece> pieces;
    auto add = [&](float x, float y, uint8_t u0, uint8_t u1, uint8_t v0, uint8_t v1) {
        const float left = -kHalfWidth + (kFrameLeft + x) * p.x;
        const float top = kHalfHeight - (kFrameTop + y) * p.y;
        const float right = left + (u1 - u0) * unitX * p.x;
        const float low = top - (v1 - v0) * unitY * p.y;
        pieces.push_back({{{{left, low}, u0, v1}, {{right, low}, u1, v1},
                           {{right, top}, u1, v0}, {{left, top}, u0, v0}}});
    };
    const uint8_t end = 255, right = end - kRightDepth, low = end - kLowerDepth;
    auto far_x = [&](uint8_t u) { return u * unitX + extraX; };
    auto far_y = [&](uint8_t v) { return v * unitY + extraY; };
    const uint8_t upperEnd = kUpperGaps[std::size(kUpperGaps) - 1];
    const uint8_t lowerEnd = kLowerGaps[std::size(kLowerGaps) - 1];
    const uint8_t leftEnd = kLeftGaps[std::size(kLeftGaps) - 1];
    const uint8_t rightEnd = kRightGaps[std::size(kRightGaps) - 1];
    add(0, 0, 0, kUpperGaps[0], 0, kLeftGaps[0]);
    add(far_x(upperEnd), 0, upperEnd, end, 0, kRightGaps[0]);
    add(0, far_y(leftEnd), 0, kLowerGaps[0], leftEnd, end);
    add(far_x(lowerEnd), far_y(rightEnd), lowerEnd, end, rightEnd, end);
    for (const Span& s : dashes(kUpperGaps, unitX, extraX)) add(s.at, 0, s.from, s.to, 0, kUpperDepth);
    for (const Span& s : dashes(kLowerGaps, unitX, extraX)) add(s.at, far_y(low), s.from, s.to, low, end);
    for (const Span& s : dashes(kLeftGaps, unitY, extraY)) add(0, s.at, 0, kLeftDepth, s.from, s.to);
    for (const Span& s : dashes(kRightGaps, unitY, extraY)) add(far_x(right), s.at, right, end, s.from, s.to);
    return pieces;
}

// Battle Spin belt of lights (commit 0ef4763d).
inline std::vector<Piece> belt(Scale p) {
    constexpr int kPicture = 255, kThree = 40, kLeft = 82, kRight = 160;
    constexpr float kUnit = 2.0f * kHalfWidth / kPicture, kHalf = 40.0f;
    const int groups = static_cast<int>(std::ceil(std::max(0.0f, extra_side(p)) / (kThree * kUnit)));
    std::vector<Piece> pieces;
    auto add = [&](int from, int to, int moved) {
        const float left = (from + moved * kThree) * kUnit - kHalfWidth;
        const float right = left + (to - from) * kUnit;
        pieces.push_back({{{{left, -kHalf}, static_cast<uint8_t>(from), kPicture},
                           {{right, -kHalf}, static_cast<uint8_t>(to), kPicture},
                           {{right, kHalf}, static_cast<uint8_t>(to), 0},
                           {{left, kHalf}, static_cast<uint8_t>(from), 0}}});
    };
    if (!groups) {
        add(0, kPicture, 0);
        return pieces;
    }
    add(0, kLeft + kThree, -groups);
    for (int i = groups - 1; i > 0; --i) add(kLeft, kLeft + kThree, -i);
    add(kLeft, kRight + kThree, 0);
    for (int i = 1; i < groups; ++i) add(kRight, kRight + kThree, i);
    add(kRight, kPicture, groups);
    return pieces;
}

}  // namespace pmcs::expand_math
