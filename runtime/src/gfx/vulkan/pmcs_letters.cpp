// Adapted from SomeComputerGuy/paintsplash v0.7.1-rc1, runtime/src/letters.cpp and letters.h.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include <algorithm>
#include <cstddef>
#include <cstring>

#include "pmcs_letters.h"
#include "bc_reference.h"

namespace pmcs::letters {
namespace {
constexpr float kNear[4] = {-0.0703125f, 0.8671875f, 0.2265625f, -0.0234375f};
constexpr int kBand = 64, kReach = 8;

float step(float v) { return std::min(1.f, std::max(0.f, 2 * v - 0.5f)); }

void doubled(const float* in, int n, std::ptrdiff_t by, float* before, float* after) {
    for (int i = 0; i < n; i++) {
        const float a = in[i - 2 * by], b = in[i - by], c = in[i], d = in[i + by], e = in[i + 2 * by];
        before[i] = a * kNear[3] + b * kNear[2] + c * kNear[1] + d * kNear[0];
        after[i] = b * kNear[0] + c * kNear[1] + d * kNear[2] + e * kNear[3];
    }
}

void band(const uint8_t* in, int w, int h, int from, int to, uint8_t* out, bool crisp) {
    const int first = std::max(0, from - kReach), rows = std::min(h, to + kReach) - first, wide = w + 4;
    const size_t n = (size_t)wide * (rows + 4);
    std::vector<float> all(8 * n);
    float *small = &all[0], *left = small + n, *mid[2] = {left + n, left + 2 * n}, *big[4];
    for (int k = 0; k < 4; k++) big[k] = mid[1] + (k + 1) * n;
    const auto at = [&](float* p, int y) { return p + (size_t)(y + 2) * wide + 2; };
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < w; x++) at(small, y)[x] = in[(size_t)(first + y) * w + x] / 255.f;
    std::copy(small, small + n, left);
    std::vector<float> more(2 * (size_t)w);
    for (int pass = 0; pass < 4; pass++) {
        if (pass)
            for (size_t i = 0; i < n; i++) left[i] = small[i] - (step(big[0][i]) + step(big[1][i]) + step(big[2][i]) + step(big[3][i])) / 4;
        // UI panels can be opaque right up to the last texel. Clamp the
        // filter footprint so touching tiles don't acquire transparent seams.
        for (int y = 0; y < rows; y++) {
            float* row = at(left, y);
            row[-2] = row[-1] = row[0];
            row[w+1] = row[w] = row[w-1];
            doubled(row, w, 1, at(mid[0], y), at(mid[1], y));
        }
        for (auto* p : mid)
            for (int d = 1; d <= 2; ++d) {
                std::copy_n(at(p, 0), w, at(p, -d));
                std::copy_n(at(p, rows-1), w, at(p, rows-1+d));
            }
        for (int k = 0; k < 2; k++)
            for (int y = 0; y < rows; y++) {
                float *up = &more[0], *down = &more[w], *a = at(big[k], y), *b = at(big[k + 2], y);
                doubled(at(mid[k], y), w, wide, up, down);
                for (int x = 0; x < w; x++) a[x] = std::min(1.f, std::max(0.f, a[x] + up[x])), b[x] = std::min(1.f, std::max(0.f, b[x] + down[x]));
            }
    }
    for (int y = from; y < to; y++)
        for (int k = 0; k < 4; k++) {
            const float* p = at(big[k], y - first);
            uint8_t* o = out + (size_t)(2 * y + k / 2) * 2 * w + k % 2;
            for (int x = 0; x < w; x++) o[2 * x] = (uint8_t)(255 * (crisp ? step(p[x]) : p[x]) + 0.5f);
        }
}

using Plane = std::vector<float>;

Plane twice(const Plane& in, int w, int h) {
    const int wide = 2 * w;
    std::vector<float> row(w + 4), before(w), after(w);
    Plane across((size_t)wide * h), out((size_t)wide * 2 * h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w + 4; x++) row[x] = in[(size_t)y * w + std::clamp(x - 2, 0, w - 1)];
        doubled(&row[2], w, 1, before.data(), after.data());
        float* to = &across[(size_t)y * wide];
        for (int x = 0; x < w; x++) to[2 * x] = before[x], to[2 * x + 1] = after[x];
    }
    for (int y = 0; y < 2 * h; y++) {
        const int side = y % 2 ? 1 : -1;
        const auto at = [&](int k) { return &across[(size_t)std::clamp(y / 2 + k * side, 0, h - 1) * wide]; };
        const float *a = at(-1), *b = at(0), *c = at(1), *d = at(2);
        float* to = &out[(size_t)y * wide];
        for (int x = 0; x < wide; x++) to[x] = a[x] * kNear[0] + b[x] * kNear[1] + c[x] * kNear[2] + d[x] * kNear[3];
    }
    return out;
}

template <class Pick> Plane extreme(const Plane& in, int w, int h, int reach, Pick pick) {
    std::vector<float> row(w + 2 * reach);
    Plane across(in.size()), out(in.size());
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w + 2 * reach; x++) row[x] = in[(size_t)y * w + std::clamp(x - reach, 0, w - 1)];
        float* to = &across[(size_t)y * w];
        std::copy(row.begin(), row.begin() + w, to);
        for (int k = 1; k <= 2 * reach; k++)
            for (int x = 0; x < w; x++) to[x] = pick(to[x], row[x + k]);
    }
    for (int y = 0; y < h; y++) {
        float* to = &out[(size_t)y * w];
        std::copy(&across[(size_t)y * w], &across[(size_t)y * w] + w, to);
        for (int k = std::max(0, y - reach); k <= std::min(h - 1, y + reach); k++)
            for (int x = 0; x < w; x++) to[x] = pick(to[x], across[(size_t)k * w + x]);
    }
    return out;
}

Plane lowest(const Plane& in, int w, int h, int reach) {
    return extreme(in, w, h, reach, [](float a, float b) { return b < a ? b : a; });
}

Plane highest(const Plane& in, int w, int h, int reach) {
    return extreme(in, w, h, reach, [](float a, float b) { return b > a ? b : a; });
}

Plane smooth(const Plane& in, int w, int h) {
    const int wide = 2 * w;
    const Plane low = lowest(in, w, h, 1), high = highest(in, w, h, 1);
    Plane left = in, out(4 * in.size());
    for (int pass = 0; pass < 5; pass++) {
        if (pass)
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    const float* p = &out[(size_t)2 * y * wide + 2 * x];
                    left[(size_t)y * w + x] = in[(size_t)y * w + x] - (p[0] + p[1] + p[wide] + p[wide + 1]) / 4;
                }
        const Plane more = twice(left, w, h);
        for (int y = 0; y < 2 * h; y++)
            for (int x = 0; x < wide; x++) {
                const size_t i = (size_t)y * wide + x, from = (size_t)(y / 2) * w + x / 2;
                out[i] = std::clamp(out[i] + more[i], low[from], high[from]);
            }
    }
    return out;
}

Plane steeper(const Plane& in, int w, int h, float strength) {
    const Plane low = lowest(in, w, h, 2), high = highest(in, w, h, 2);
    Plane out(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        const float span = high[i] - low[i], at = span > 0.001f ? (in[i] - low[i]) / span : 0.5f;
        const float flank = std::clamp((at - 0.5f) * 2.6f + 0.5f, 0.f, 1.f), part = std::clamp((span - 0.12f) * 4, 0.f, 1.f);
        out[i] = low[i] + span * (at + strength * part * (flank * flank * (3 - 2 * flank) - at));
    }
    return out;
}

void spread(Plane* planes, int count, std::vector<uint8_t> known, int w, int h) {
    for (int round = 0; round < 6; round++) {
        const std::vector<uint8_t> before = known;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const size_t to = (size_t)y * w + x;
                if (before[to]) continue;
                float sum[3] = {}, n = 0;
                for (int v = std::max(0, y - 1); v <= std::min(h - 1, y + 1); v++)
                    for (int u = std::max(0, x - 1); u <= std::min(w - 1, x + 1); u++) {
                        const size_t i = (size_t)v * w + u;
                        if (!before[i]) continue;
                        for (int c = 0; c < count; c++) sum[c] += planes[c][i];
                        n++;
                    }
                if (!n) continue;
                for (int c = 0; c < count; c++) planes[c][to] = sum[c] / n;
                known[to] = 1;
            }
    }
}

Plane brightness(const Plane* colour) {
    Plane out(colour[0].size());
    for (size_t i = 0; i < out.size(); i++) out[i] = 0.3f * colour[0][i] + 0.59f * colour[1][i] + 0.11f * colour[2][i];
    return out;
}
}

void enlarge(const uint8_t* in, int w, int h, uint8_t* out, bool crisp) {
    std::fill(out, out + (size_t)w * h * 4, (uint8_t)0);
    for (int y = 0; y < h; y += kBand) {
        const uint8_t *from = in + (size_t)std::max(0, y - 2) * w, *to = in + (size_t)std::min(h, y + kBand + 2) * w;
        if (std::any_of(from, to, [](uint8_t v) { return v != 0; })) band(in, w, h, y, std::min(h, y + kBand), out, crisp);
    }
}

void enlarge_picture(const uint8_t* rgba, int w, int h, uint8_t* out) {
    const size_t texels = (size_t)w * h;
    Plane colour[3], alpha(texels), paper(texels), shadow(texels);
    std::vector<uint8_t> solid(texels), open(texels);
    for (Plane& c : colour) c.resize(texels);
    for (size_t i = 0; i < texels; i++) {
        for (int c = 0; c < 3; c++) colour[c][i] = rgba[4 * i + c] / 255.f;
        alpha[i] = rgba[4 * i + 3] / 255.f;
        solid[i] = alpha[i] > 0.97f;
    }
    const Plane seen = brightness(colour);
    spread(colour, 3, solid, w, h);
    const Plane full = brightness(colour);
    for (size_t i = 0; i < texels; i++) {
        // Spreading opaque colours into the border helps separate drop shadows,
        // but a brighter translucent detail cannot be reconstructed from a
        // darker neighbour. Keep its original colour and coverage in that case.
        if (!solid[i] && alpha[i] > 0 && seen[i] > full[i]) {
            for (int c = 0; c < 3; c++) colour[c][i] = rgba[4 * i + c] / 255.f;
        }
        paper[i] = solid[i] || seen[i] >= full[i] ? alpha[i] : alpha[i] * (seen[i] / full[i]);
        open[i] = paper[i] < 0.9f;
        if (open[i]) shadow[i] = (alpha[i] - paper[i]) / (1 - paper[i]);
    }
    spread(&shadow, 1, open, w, h);
    for (Plane* p : {&colour[0], &colour[1], &colour[2], &paper, &shadow}) *p = smooth(*p, w, h);
    // The original counter sprites need the full effect. Keep some smooth
    // coverage along the long, shallow edges of larger panels and balloons.
    const float strength = w > 104 || h > 64 ? 0.68f : 1.f;
    const Plane light = brightness(colour), crisp = steeper(light, 2 * w, 2 * h, strength);
    paper = steeper(paper, 2 * w, 2 * h, strength);
    for (size_t i = 0; i < 4 * texels; i++) {
        const float cover = paper[i] + (1 - paper[i]) * shadow[i];
        // A fixed denominator floor dims dark artwork even at constant intensity.
        const float gain = light[i] > 0 ? crisp[i] / light[i] : 1.f;
        const float part = cover > 1 / 255.f ? paper[i] / cover : 1;
        for (int c = 0; c < 3; c++) out[4 * i + c] = (uint8_t)(255 * std::min(1.f, colour[c][i] * gain) * part + 0.5f);
        out[4 * i + 3] = (uint8_t)(255 * cover + 0.5f);
    }
}

std::vector<uint8_t> packed(const std::vector<uint8_t>* planes, int count, int w, int h) {
    std::vector<uint8_t> out((size_t)w * h / 2 * count);
    uint8_t* to = out.data();
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w; x += 4)
            for (int p = 0; p < count; p++, to += 8) {
                uint8_t v[16];
                for (int r = 0; r < 4; r++) memcpy(v + 4 * r, &planes[p][(size_t)(y + r) * w + x], 4);
                const int high = *std::max_element(v, v + 16), low = *std::min_element(v, v + 16), span = high - low;
                to[0] = (uint8_t)high;
                to[1] = (uint8_t)low;
                if (!span) continue;
                uint64_t bits = 0;
                for (int i = 0; i < 16; i++) {
                    const int t = ((high - v[i]) * 14 + span) / (2 * span);
                    bits |= (uint64_t)(t == 0 ? 0 : t == 7 ? 1 : t + 1) << (3 * i);
                }
                for (int i = 0; i < 6; i++) to[2 + i] = (uint8_t)(bits >> (8 * i));
            }
    return out;
}
}

// Vulkan-independent texture preparation. Preserve all array layers and keep the
// original image as mip 1 for small labels. Only aligned coverage sheets can use
// the Paint Splash block encoder. Colour art is always kept in sRGB.
namespace pmcs::letters {
bool picture(uint64_t hash, uint32_t width, uint32_t height, uint32_t format, bool* preserveTones) {
    struct Picture { uint64_t key; uint16_t width, height, format; };
    static constexpr Picture pictures[] = {
#include "pmcs_ui_catalog.inc"
    };
    auto p = std::lower_bound(std::begin(pictures), std::end(pictures), hash,
                              [](const Picture& a, uint64_t b) { return a.key < b; });
    const bool match = p != std::end(pictures) && p->key == hash && p->width == width &&
                       p->height == height && p->format == format;
    // Catalogued BC4/BC5 artwork stores continuous luminance and, for BC5,
    // opacity. Actual font sheets are identified separately by hd_ui::font.
    if (preserveTones) *preserveTones = match && (format == 0x34 || format == 0x35);
    return match;
}

uint32_t prepare(Sheet& sheet, bool compress) {
    const unsigned w = sheet.width, h = sheet.height, layers = sheet.layers, fmt = sheet.format;
    if (!w || !h || !layers || w > 1280 || h > 1280 || layers > 4 ||
        (fmt != 0x433 && fmt != 0x41a && fmt != 0x34 && fmt != 0x35)) return 0;
    const size_t area = size_t(w) * h;
    if (fmt == 0x433 || fmt == 0x41a) {
        if (layers != 1 || area > 512 * 1024) return 0;
        if (fmt == 0x433) sheet.original = gfxvk::bc::decode(sheet.original, w, h, 1, 3);
        if (sheet.original.size() != area * 4) return 0;
        prompts::TargetKind kind = sheet.promptKind;
        if (kind == prompts::TargetKind::TxtMaybe224) {
            kind = prompts::detect_txt_224(sheet.original.data(), int(w), int(h));
            sheet.promptKind = kind;
            if (kind == prompts::TargetKind::None && (!sheet.enlarge2x || !sheet.allowHdFallback)) return 0;
        } else if (kind == prompts::TargetKind::TitlePushAMaybe) {
            kind = prompts::detect_title_push_a(sheet.original.data(), int(w), int(h));
            sheet.promptKind = kind;
            if (kind == prompts::TargetKind::None && (!sheet.enlarge2x || !sheet.allowHdFallback)) return 0;
        }
        const bool doPatch = (kind != prompts::TargetKind::None && sheet.promptConfig.active());
        if (!sheet.enlarge2x) {
            if (!doPatch) return 0;
            if (!prompts::patch_picture(kind, sheet.promptConfig, sheet.original.data(), int(w), int(h), 1))
                return 0;
            sheet.enlarged.clear();
            return 0x41a;
        }
        sheet.enlarged.resize(area * 16);
        enlarge_picture(sheet.original.data(), w, h, sheet.enlarged.data());
        if (doPatch) {
            prompts::patch_picture(kind, sheet.promptConfig, sheet.enlarged.data(), int(2 * w), int(2 * h), 2);
            prompts::patch_picture(kind, sheet.promptConfig, sheet.original.data(), int(w), int(h), 1);
        }
        return 0x41a;
    }
    const unsigned channels = fmt == 0x34 ? 1 : 2;
    const auto rgba = gfxvk::bc::decode(sheet.original, w, h, layers, fmt & 15);
    const bool doFontPatch = (layers == 1 && fmt == 0x34 && !sheet.fontLayout.cells.empty() &&
                              sheet.promptConfig.active());
    if (!sheet.enlarge2x) {
        if (!doFontPatch) return 0;
        sheet.original.resize(area);
        for (size_t i = 0; i < area; ++i) sheet.original[i] = rgba[i * 4];
        prompts::patch_font_sheet(sheet.fontLayout, sheet.promptConfig, sheet.original.data(), 1);
        sheet.enlarged.clear();
        return 0x01;
    }
    // Preserve the original luminance and opacity of painted surfaces. The
    // glyph filter thresholds both channels and can turn dark gray into black.
    // Keep the filtered channels in R8/RG8 to avoid a second lossy encode.
    // Keep prompt-patched font sheets in R8 so crisp SDF shapes never get BC4 ringing.
    compress = compress && !sheet.preserveTones && !doFontPatch && !(w % 4) && !(h % 4);
    if (!compress) {
        sheet.original.resize(area * layers * channels);
        for (size_t i = 0; i < area * layers; ++i)
            for (unsigned c = 0; c < channels; ++c) sheet.original[i * channels + c] = rgba[i * 4 + c];
    }
    sheet.enlarged.clear();
    sheet.enlarged.reserve(4 * sheet.original.size());
    Bytes plane(area), big[2];
    for (unsigned layer = 0; layer < layers; ++layer) {
        for (unsigned c = 0; c < channels; ++c) {
            for (size_t i = 0; i < area; ++i) plane[i] = rgba[(area * layer + i) * 4 + c];
            big[c].resize(4 * area);
            if (sheet.preserveTones) {
                const Plane tones(plane.begin(), plane.end());
                const Plane filtered = smooth(tones, w, h);
                for (size_t i = 0; i < filtered.size(); ++i)
                    big[c][i] = uint8_t(filtered[i] + 0.5f);
            } else {
                enlarge(plane.data(), w, h, big[c].data(), true);
            }
        }
        if (doFontPatch && layer == 0) {
            prompts::patch_font_sheet(sheet.fontLayout, sheet.promptConfig, big[0].data(), 2);
            prompts::patch_font_sheet(sheet.fontLayout, sheet.promptConfig, sheet.original.data(), 1);
        }
        if (compress) {
            const auto blocks = packed(big, channels, 2*w, 2*h);
            sheet.enlarged.insert(sheet.enlarged.end(), blocks.begin(), blocks.end());
        } else {
            const auto offset = sheet.enlarged.size();
            sheet.enlarged.resize(offset + area * 4 * channels);
            for (size_t i = 0; i < area * 4; ++i)
                for (unsigned c = 0; c < channels; ++c) sheet.enlarged[offset + i * channels + c] = big[c][i];
        }
    }
    return compress ? fmt : channels == 1 ? 0x01 : 0x07;
}
}
