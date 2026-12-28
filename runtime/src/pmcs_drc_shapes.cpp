// Dynamic BFRES shape rewriting for Color Splash Expand mode (16:10 .. 21.5:9).
// Derived from SomeComputerGuy/paintsplash runtime/src/drc_shapes.cpp (MPL-2.0).
// Allocates scratch geometry exclusively in host-only memory (mem::host_alloc) so
// MEM2 and save-state ABI (CNFE01-2.2-abi1) are never altered.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "pmcs_drc_shapes.h"

#include "runtime.h"
#include "write_watch.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pmcs::drc_shapes {
namespace {

using expand_math::Piece;
using expand_math::Point;
using expand_math::Scale;

constexpr uint32_t kVertex = 16;
constexpr uint32_t kNormal = 4;
constexpr uint32_t kVerticesHdr = 0x40;
constexpr uint32_t kHalfs = 0x80F;
constexpr uint32_t kFloats = 0x811;

uint32_t g_memory = 0;

bool ok(uint32_t p) { return p >= 0x10000000u && p < 0xF0000000u; }

uint32_t follow(uint32_t at) {
    const uint32_t rel = ld32(at);
    return rel ? (at + rel) : 0;
}

uint16_t to_half(float v) {
    if (std::fabs(v) < 1.0f / 1024.0f) return 0;
    int e = 0;
    const float m = std::frexp(std::fabs(v), &e);
    return static_cast<uint16_t>((v < 0.0f ? 0x8000 : 0) + ((e + 14) << 10) +
                                 static_cast<int>(std::lround((2.0f * m - 1.0f) * 1024.0f)));
}

float from_half(uint16_t h) {
    if (!(h & 0x7FFF)) return 0.0f;
    const float v = std::ldexp(1.0f + (h & 1023) / 1024.0f, ((h >> 10) & 31) - 15);
    return (h & 0x8000) ? -v : v;
}

struct Shape {
    uint32_t at = 0;
    uint32_t vertices() const { return follow(at + 0x20u); }
    uint32_t buffer(int i) const { return follow(vertices() + 0x18u) + 0x18u * uint32_t(i); }
    uint32_t mesh() const { return follow(at + 0x24u); }
    uint32_t bone(uint32_t model) const {
        return follow(follow(model + 0x0Cu) + 0x14u) + 0x40u * ld16(at + 0x10u);
    }
    void set_box(float left, float right) const {
        const uint32_t box = follow(at + 0x30u);
        for (uint32_t i = 0; ok(box) && i < 2; ++i) {
            stf32(box + 24u * i, (left + right) * 0.5f);
            stf32(box + 24u * i + 12u, (right - left) * 0.5f);
        }
    }
};

struct Vertices {
    uint32_t data = 0, stride = 0, count = 0, format = 0, buffer = 0;

    explicit Vertices(Shape s)
        : data(ld32(s.buffer(0))),
          stride(ld16(s.buffer(0) + 0x0Cu)),
          count(ld32(s.vertices() + 8u)),
          format(ld32(follow(s.vertices() + 0x10u) + 8u)),
          buffer(s.buffer(0)) {}

    bool usable() const {
        return ok(data) && stride >= 12 && ld32(buffer + 4u) >= stride * count &&
               (format == kHalfs || format == kFloats);
    }
    uint32_t at(uint32_t i) const { return data + i * stride; }
    Point get(uint32_t i) const {
        const uint32_t p = at(i);
        if (format == kHalfs) return {from_half(ld16(p)), from_half(ld16(p + 2u))};
        return {float(ldf32(p)), float(ldf32(p + 4u))};
    }
    Point picture(uint32_t i) const {
        const uint32_t p = at(i) + ((format == kHalfs) ? 8u : 12u);
        return {ld8(p) / 255.0f, ld8(p + 1u) / 255.0f};
    }
    void set(uint32_t i, Point v) const {
        const Point old = get(i);
        if (std::fabs(old.x - v.x) < 0.3f && std::fabs(old.y - v.y) < 0.3f) return;
        const uint32_t p = at(i);
        if (format == kHalfs) {
            st16(p, to_half(v.x));
            st16(p + 2u, to_half(v.y));
        } else {
            stf32(p, v.x);
            stf32(p + 4u, v.y);
        }
        wwatch::hint(p, 8);
    }
};

struct Block {
    uint32_t at = 0;
    uint32_t vertices = 0;
    constexpr uint32_t positions() const { return at + kVerticesHdr; }
    constexpr uint32_t normals() const { return positions() + vertices * kVertex; }
    constexpr uint32_t indices() const { return normals() + vertices * kNormal; }
    constexpr uint32_t size() const {
        return kVerticesHdr + vertices * (kVertex + kNormal) + (vertices / 4) * 6 * 2;
    }
};

constexpr Block kFrame{0, expand_math::kMostPieces * 4};
constexpr Block kPage{0, expand_math::kMostPagePieces * 4};
constexpr uint32_t kFrameMemory = (kFrame.size() + 0x3Fu) & ~0x3Fu;
constexpr uint32_t kPageMemory = (kPage.size() + 0x3Fu) & ~0x3Fu;
constexpr uint32_t kMostPages = 4;
constexpr uint32_t kLists = kFrameMemory + kMostPages * kPageMemory;
constexpr uint32_t kMostLists = 27;
constexpr uint32_t kTotalMemory = kLists + kMostLists * kPageMemory;

constexpr uint32_t kUnmoved = 0x08000000u;
constexpr uint32_t kUnscaled = 0x03000000u;
constexpr uint32_t kPosed = 1u;
constexpr uint32_t kLocalX = 28u;
constexpr uint32_t kLocalY = 44u;
constexpr uint32_t kMostBones = 48u;
constexpr float kShadowHalf = 320.0f;
constexpr float kShadeWidth = 1.3f;

uint32_t ensure_memory() {
    if (!g_memory) {
        g_memory = mem::host_alloc(kTotalMemory, 0x8000u);
    }
    return g_memory;
}

template <class Make>
void redraw(Shape shape, Block block, uint32_t picture, Scale part, Make make) {
    const uint32_t positions = shape.buffer(0);
    const uint32_t normals = shape.buffer(1);
    const uint32_t mesh = shape.mesh();
    const uint32_t range = follow(mesh + 0x10u);
    const uint32_t indices = follow(mesh + 0x14u);
    const bool ours = g_memory && (ld32(positions) == block.positions());
    if (!ours && part.x == 1.0f && part.y == 1.0f) return;
    if (!ensure_memory()) return;
    if (!ours && (ld16(positions + 0x0Cu) != kVertex || ld16(normals + 0x0Cu) != kNormal ||
                  ld32(mesh + 4u) != 4u || !ok(ld32(normals)))) {
        return;
    }
    if (ours && ldf32(block.at) == part.x && ldf32(block.at + 4u) == part.y && ld32(block.at + 8u) == picture) {
        return;
    }
    const std::vector<Piece> pieces = make(part);
    if (pieces.empty() || pieces.size() * 4 > block.vertices) return;
    const uint32_t normal = ld32(ld32(normals));
    uint32_t vertex = block.positions();
    uint32_t index = block.indices();
    uint32_t count = 0;
    for (const auto& piece : pieces) {
        for (int i : {0, 1, 2, 0, 2, 3}) {
            st16(index, static_cast<uint16_t>(count + uint32_t(i)));
            index += 2;
        }
        for (const auto& corner : piece) {
            st16(vertex, to_half(corner.at.x));
            st16(vertex + 2u, to_half(corner.at.y));
            st32(vertex + 4u, to_half(1.0f));
            st8(vertex + 8u, corner.u);
            st8(vertex + 9u, corner.v);
            st32(block.normals() + kNormal * count, normal);
            vertex += kVertex;
            ++count;
        }
    }
    stf32(block.at, part.x);
    stf32(block.at + 4u, part.y);
    st32(block.at + 8u, picture);
    wwatch::hint(block.at, block.size());
    const uint32_t used = index - block.indices();
    st32(positions, block.positions());
    st32(positions + 4u, count * kVertex);
    st32(normals, block.normals());
    st32(normals + 4u, count * kNormal);
    st32(indices, block.indices());
    st32(indices + 4u, used);
    st32(mesh + 8u, used / 2u);
    st32(range + 4u, used / 2u);
}

void touch_border(Shape shape, Scale part) {
    const Vertices v(shape);
    if (!v.usable()) return;
    for (uint32_t i = 0; i < v.count; ++i) {
        v.set(i, expand_math::touch_border(part, v.get(i)));
    }
}

void corner(Shape shape, const char* nm, uint32_t file, Scale part) {
    const Vertices v(shape);
    if (!v.usable()) return;
    const uint32_t bone = shape.bone(file);
    const Scale size{float(ldf32(bone + 0x14u)), float(ldf32(bone + 0x18u))};
    const Point place{float(ldf32(bone + 0x30u)), float(ldf32(bone + 0x34u))};
    if (!(size.x > 0.0f) || !(size.y > 0.0f)) return;
    const bool shadow = nm[2] == 'S';
    const float width = !shadow ? 204.0f : (nm[1] == 'U' ? 87.0f : 64.0f);
    const float height = shadow ? 64.0f : 128.0f;
    for (uint32_t i = 0; i < v.count; ++i) {
        const Point uv = v.picture(i);
        const Point to = expand_math::keep_to_edges(
            part, {place.x + size.x * width * (2.0f * uv.x - 1.0f),
                   place.y + size.y * height * (1.0f - 2.0f * uv.y)});
        v.set(i, {(to.x - place.x) / size.x, (to.y - place.y) / size.y});
    }
}

void backdrop_shape(Shape shape, Scale backdrop) {
    const Vertices v(shape);
    if (!v.usable()) return;
    for (uint32_t i = 0; i < v.count; ++i) {
        const Point p = v.get(i);
        v.set(i, {std::copysign(expand_math::kHalfWidth * backdrop.x, p.x),
                  std::copysign(expand_math::kHalfHeight * backdrop.y, p.y)});
    }
}

void edge_shadow(Shape shape, float extra) {
    const Vertices v(shape);
    if (!v.usable()) return;
    for (uint32_t i = 0; i < v.count; ++i) {
        const Point p = v.get(i);
        v.set(i, {p.x, std::copysign(kShadowHalf + extra * 0.5f, p.y)});
    }
}

template <class Each>
void each_shape(uint32_t file, Each each) {
    const uint32_t shapes = follow(file + 0x14u);
    if (!ok(shapes)) return;
    const uint32_t count = ld32(shapes + 4u);
    for (uint32_t i = 1; i <= count && i < 256; ++i) {
        const uint32_t entry = shapes + 8u + 16u * i;
        each(i, reinterpret_cast<const char*>(mem::ptr(follow(entry + 8u))), Shape{follow(entry + 12u)});
    }
}

void move_bones(uint32_t model, uint32_t file, expand_math::Gaps gaps, float extra) {
    const uint32_t holder = ld32(model + 0x7Cu);
    const uint32_t skeleton = ok(holder) ? ld32(holder + 24u) : 0;
    const uint32_t bones = follow(follow(file + 0x0Cu) + 0x14u);
    const uint32_t count = ok(skeleton) ? std::min<uint32_t>(ld16(skeleton + 44u), kMostBones) : 0;
    const uint32_t local = count ? ld32(skeleton + 12u) : 0;
    if (!ok(local)) return;
    float height[kMostBones]{};
    float moved[kMostBones]{};
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t bone = bones + 0x40u * i;
        const uint32_t at = local + 64u * i;
        const uint32_t parent = ld16(bone + 6u);
        const char* nm = reinterpret_cast<const char*>(mem::ptr(follow(bone)));
        const float y = float(ldf32(bone + 0x34u));
        const float above = (parent < i) ? height[parent] : 0.0f;
        const float aboveMoved = (parent < i) ? moved[parent] : 0.0f;
        height[i] = above + y;
        moved[i] = (!std::strcmp(nm, "List") || !std::strcmp(nm, "SdwL") || !std::strcmp(nm, "SdwR"))
            ? (extra * 0.5f)
            : (y != 0.0f ? expand_math::drop(gaps, extra, height[i]) : aboveMoved);
        const float to = y - (moved[i] - aboveMoved);
        if (std::fabs(float(ldf32(at + kLocalY)) - to) < 0.01f) continue;
        stf32(at + kLocalY, to);
        st32(at, ld32(at) & ~kUnmoved);
        st16(skeleton + 4u, ld16(skeleton + 4u) | 4u);
    }
}

struct LowerCache {
    uint32_t at = 0;
    float game = 0.0f;
    float ours = 0.0f;
} g_lower{};

}  // namespace

void reset_cache() {
    g_lower = {};
}

uint32_t file_of(uint32_t model) {
    const uint32_t file = ok(model) ? ld32(model + 0x30u) : 0;
    return (ok(file) && !std::memcmp(mem::ptr(file), "FMDL", 4)) ? file : 0;
}

const char* name(uint32_t model) {
    const uint32_t file = file_of(model);
    return file ? reinterpret_cast<const char*>(mem::ptr(follow(file + 4u))) : "";
}

void fit(uint32_t model, Scale part, Scale backdrop) {
    const uint32_t file = file_of(model);
    if (!file) return;
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        if (!std::strcmp(nm, "DotLine__MtDotLine")) {
            redraw(shape, {ensure_memory(), kFrame.vertices}, 0, part, expand_math::dashed_frame);
        } else if (!std::strcmp(nm, "Touch__MtTouch")) {
            touch_border(shape, part);
        } else if (std::strstr(nm, "__MtWarning") && std::strcmp(nm, "Sand__MtWarning")) {
            corner(shape, nm, file, part);
        } else if (!std::strcmp(nm, "Bg__MtBg") || !std::strcmp(nm, "Sand__MtWarning")) {
            backdrop_shape(shape, backdrop);
        }
    });
}

void fit_shade(uint32_t model, Scale window) {
    const uint32_t file = file_of(model);
    if (!file) return;
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        if (!std::strcmp(nm, "Sdw__MtSdw")) {
            backdrop_shape(shape, {(window.x > 1.0f ? kShadeWidth : 1.0f) / window.x, 1.0f / window.y});
        }
    });
}

void draw(uint32_t model, int slot, std::span<const Drawing> drawings, Scale part) {
    const uint32_t file = drawings.empty() ? 0 : file_of(model);
    if (!file) return;
    if (part.x == 1.0f && part.y == 1.0f && !g_memory) return;
    const uint32_t base = ensure_memory();
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        for (size_t i = 0; i < drawings.size(); ++i) {
            const size_t n = std::strlen(drawings[i].shape);
            const bool match = (n > 0 && drawings[i].shape[n - 1] == '_')
                ? !std::strncmp(nm, drawings[i].shape, n)
                : !std::strcmp(nm, drawings[i].shape);
            if (match && slot >= 0 && uint32_t(slot + i) < kMostLists) {
                redraw(shape, {base + kLists + uint32_t(slot + i) * kPageMemory, kPage.vertices},
                       0, part, drawings[i].make);
            }
        }
    });
}

void pose(uint32_t model, std::span<const Pose> poses, float amount) {
    const uint32_t file = poses.empty() ? 0 : file_of(model);
    const uint32_t holder = file ? ld32(model + 0x7Cu) : 0;
    const uint32_t skeleton = ok(holder) ? ld32(holder + 24u) : 0;
    if (!ok(skeleton)) return;
    const uint32_t bones = follow(follow(file + 0x0Cu) + 0x14u);
    const uint32_t count = ld16(skeleton + 44u);
    const uint32_t local = ld32(skeleton + 12u);
    if (!ok(local)) return;
    for (uint32_t i = 0; i < count && i < 128; ++i) {
        const uint32_t bone = bones + 0x40u * i;
        const uint32_t at = local + 64u * i;
        const char* nm = reinterpret_cast<const char*>(mem::ptr(follow(bone)));
        const auto p = std::find_if(poses.begin(), poses.end(), [&](const Pose& q) {
            return !std::strcmp(nm, q.bone);
        });
        if (p == poses.end() || (amount == 0.0f && !(ld32(at) & kPosed))) continue;
        const float grown = std::min(amount, 1.0f);
        struct Update { uint32_t off; float val; uint32_t flag; };
        const Update values[] = {
            {kLocalX, float(ldf32(bone + 0x30u)) + p->move.x * amount, kUnmoved},
            {kLocalY, float(ldf32(bone + 0x34u)) + p->move.y * amount, kUnmoved},
            {4u, float(ldf32(bone + 0x14u)) * (1.0f + (p->grow.x - 1.0f) * grown), kUnscaled},
            {8u, float(ldf32(bone + 0x18u)) * (1.0f + (p->grow.y - 1.0f) * grown), kUnscaled},
        };
        for (const auto& v : values) {
            stf32(at + v.off, v.val);
            st32(at, ld32(at) & ~v.flag);
        }
        st32(at, (amount == 0.0f) ? (ld32(at) & ~kPosed) : (ld32(at) | kPosed));
        st16(skeleton + 4u, ld16(skeleton + 4u) | 4u);
    }
}

uint32_t changed_value(uint32_t model, const char* material, const char* value) {
    if (!ok(model)) return 0;
    const uint32_t materials = ld32(model + 0x50u);
    const uint32_t count = ld16(model + 0x46u);
    for (uint32_t i = 0; ok(materials) && i < count; ++i) {
        const uint32_t at = materials + 0x3Cu * i;
        const uint32_t file = ld32(at);
        if (!ok(file)) continue;
        const uint32_t values = follow(file + 0x34u);
        const uint32_t changed = ld32(at + 0x0Cu);
        if (std::strcmp(reinterpret_cast<const char*>(mem::ptr(follow(file + 4u))), material)) continue;
        const uint32_t vCount = ld16(file + 0x12u);
        for (uint32_t k = 0; k < vCount; ++k) {
            const uint32_t entry = values + 20u * k;
            if (std::strcmp(reinterpret_cast<const char*>(mem::ptr(follow(entry + 16u))), value)) continue;
            for (uint32_t n : {k, uint32_t(ld16(entry + 12u))}) {
                if (int32_t(ld32(values + 20u * n + 4u)) >= 0) {
                    st32(changed + (n / 32u) * 4u, ld32(changed + (n / 32u) * 4u) | (1u << (n % 32u)));
                }
            }
            st16(at + 4u, ld16(at + 4u) | 4u);
            return ld32(at + 0x28u) + ld16(entry + 2u);
        }
    }
    return 0;
}

void lower(uint32_t model, const char* boneName, float closed, float extra) {
    const uint32_t file = file_of(model);
    const uint32_t holder = file ? ld32(model + 0x7Cu) : 0;
    const uint32_t skeleton = ok(holder) ? ld32(holder + 24u) : 0;
    if (!ok(skeleton)) return;
    const uint32_t bones = follow(follow(file + 0x0Cu) + 0x14u);
    const uint32_t count = ld16(skeleton + 44u);
    const uint32_t local = ld32(skeleton + 12u);
    if (!ok(local)) return;
    for (uint32_t i = 0; i < count && i < 128; ++i) {
        const uint32_t from = bones + 0x40u * i;
        const uint32_t at = local + 64u * i;
        if (std::strcmp(reinterpret_cast<const char*>(mem::ptr(follow(from))), boneName)) continue;
        const float open = float(ldf32(from + 0x34u));
        const float now = float(ldf32(at + kLocalY));
        const float game = (at == g_lower.at && now == g_lower.ours) ? g_lower.game : now;
        const float denom = open - closed;
        const float frac = (denom != 0.0f) ? std::clamp((open - game) / denom, 0.0f, 1.0f) : 0.0f;
        g_lower = {at, game, game - extra * frac};
        if (now == g_lower.ours) return;
        stf32(at + kLocalY, g_lower.ours);
        st32(at, ld32(at) & ~kUnmoved);
        st16(skeleton + 4u, ld16(skeleton + 4u) | 4u);
        return;
    }
}

void spread(uint32_t model, std::span<const Quad> quads, float side) {
    const uint32_t file = file_of(model);
    if (!file) return;
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        for (const Quad& q : quads) {
            if (std::strncmp(nm, q.shape, std::strlen(q.shape))) continue;
            const Vertices v(shape);
            if (!v.usable() || v.count != 4) continue;
            const float middle = (v.get(0).x + v.get(1).x) * 0.5f;
            for (uint32_t i = 0; i < v.count; ++i) {
                const Point p = v.get(i);
                v.set(i, {p.x < middle ? (q.left + side * q.left_share) : (q.right + side * q.right_share), p.y});
            }
            shape.set_box(q.left + side * q.left_share, q.right + side * q.right_share);
        }
    });
}

void widen_page(uint32_t model, int page, int pattern, float side) {
    const uint32_t file = file_of(model);
    if (!file || page < 0 || uint32_t(page) >= kMostPages) return;
    if (side <= 0.0f && !g_memory) return;
    const uint32_t base = ensure_memory();
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        if (side > 0.0f && (!std::strcmp(nm, "Bg__MtBg") || !std::strcmp(nm, "Manual__MtBg"))) {
            redraw(shape, {base + kFrameMemory + uint32_t(page) * kPageMemory, kPage.vertices},
                   0, {expand_math::kHalfWidth / (expand_math::kHalfWidth + side), 1.0f},
                   [&](Scale) { return expand_math::wide_picture(side, pattern); });
        }
    });
    constexpr float kShadow = 600.0f;
    constexpr Quad kShadows[] = {{"SdwT__", -kShadow, kShadow, -1.0f, 1.0f},
                                 {"SdwB__", -kShadow, kShadow, -1.0f, 1.0f}};
    spread(model, kShadows, side);
}

void fit_page(uint32_t model, int page, expand_math::Gaps gaps, Scale part, bool sheet) {
    const uint32_t file = file_of(model);
    if (!file || page < 0 || uint32_t(page) >= kMostPages) return;
    const float extra = expand_math::extra_height(part);
    move_bones(model, file, gaps, extra);
    if (extra == 0.0f && !g_memory) return;
    const uint32_t base = ensure_memory();
    each_shape(file, [&](uint32_t, const char* nm, Shape shape) {
        if (!std::strcmp(nm, "SdwL__MtSdw0") || !std::strcmp(nm, "SdwR__MtSdw0")) {
            edge_shadow(shape, extra);
        } else if (!std::strcmp(nm, "Dlg__MtDlg") ||
                   (sheet && (!std::strcmp(nm, "Bg__MtBg") || !std::strcmp(nm, "Manual__MtBg")))) {
            redraw(shape, {base + kFrameMemory + uint32_t(page) * kPageMemory, kPage.vertices},
                   0, part, [&](Scale) { return expand_math::tall_picture(gaps, extra); });
        }
    });
}

}  // namespace pmcs::drc_shapes
