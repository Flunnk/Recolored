// Geometric box navigation for touch-dependent Color Splash menus (Museum/Gallery, Help tab).
// Derived from SomeComputerGuy/paintsplash runtime/src/menu_pad.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "pmcs_menu_pad.h"

#include "gfx/renderer.h"
#include "input.h"
#include "pmcs_addrs.h"
#include "pmcs_pacing.h"
#include "runtime.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace pmcs::menupad {
namespace {

constexpr float kWidth = 1280.0f;
constexpr float kHeight = 720.0f;
constexpr float kHeader = 100.0f;
constexpr uint32_t kWindowOk = 7;
constexpr uint32_t kPageBack = 4;
constexpr uint32_t kPageNext = 5;
constexpr uint32_t kCardName = 23;
constexpr uint32_t kDonateState = 0x19Au;
constexpr uint32_t kDirsMask = input::kUp | input::kDown | input::kLeft | input::kRight;
constexpr uint32_t kShouldersMask = input::kL | input::kR | input::kZL | input::kZR;

constexpr uint32_t kWindows = 0x100B5F74u;
constexpr uint32_t kSystem = 0x100B5F60u;
constexpr uint32_t kGalleryGroup = 0x1008BE8Cu;

constexpr uint64_t kTapMs = 167;     // ~5 frames at 30 Hz
constexpr uint64_t kDragMs = 500;    // ~15 frames at 30 Hz
constexpr uint64_t kDragMoveMs = 333;
constexpr uint64_t kDragStartDelayMs = 133;
constexpr uint64_t kMissingMs = 667; // ~20 frames at 30 Hz

struct Target {
    uint32_t layout = 0;
    uint32_t id = 0;
    Box box{};
    bool enabled = false;
    uint32_t group = 0;
    bool is(uint32_t l, uint32_t i) const { return layout == l && id == i; }
};

struct Finger {
    bool active = false;
    uint64_t startMs = 0;
    uint64_t durationMs = 0;
    bool isDrag = false;
    bool hold = false;
    float x0 = 0.0f, y0 = 0.0f;
    float x1 = 0.0f, y1 = 0.0f;
};

std::mutex g_focus_mu;
FocusHudState g_focus{};
uint64_t g_focus_until_ms = 0;

Repeat g_repeat{};
Finger g_finger{};
Target g_at{};
uint32_t g_active_page = 0;
uint32_t g_prev_buttons = 0;
uint64_t g_missing_since_ms = 0;
bool g_touch_used = false;
bool g_kept_a = false;

bool ok(uint32_t p, uint32_t size = 0x400u) {
    return p >= mem::kMem2Start && p <= mem::kMem2End - size && !(p & 3u);
}

float read_f32(uint32_t p) {
    const uint32_t bits = ld32(p);
    float f = 0.0f;
    std::memcpy(&f, &bits, 4);
    return f;
}

void publish_focus(bool on, const Box& box, uint64_t nowMs) {
    std::lock_guard<std::mutex> lk(g_focus_mu);
    g_focus.active = on;
    g_focus.box = box;
    g_focus_until_ms = on ? (nowMs + 150) : 0;
}

void clear_focus() {
    std::lock_guard<std::mutex> lk(g_focus_mu);
    g_focus = {};
    g_focus_until_ms = 0;
}

void write_touch(uint32_t status, float x, float y) {
    const float cx = std::clamp(x, 0.0f, 1279.0f);
    const float cy = std::clamp(y, 0.0f, 719.0f);
    const uint16_t rawX = static_cast<uint16_t>(92.0f + std::ceil(3883.0f * cx / kWidth));
    const uint16_t rawY = static_cast<uint16_t>(3841.0f - std::ceil(3694.0f * cy / kHeight));
    for (uint32_t off : {0x52u, 0x5Au, 0x62u}) {
        st16(status + off, rawX);
        st16(status + off + 2u, rawY);
        st16(status + off + 4u, 1);
        st16(status + off + 6u, 0);
    }
}

void start_touch(const Box& from, const Box& to, uint64_t nowMs, bool hold = false) {
    const bool drag = (&from != &to) &&
        (std::fabs(from.cx() - to.cx()) > 1.0f || std::fabs(from.cy() - to.cy()) > 1.0f);
    g_finger.active = true;
    g_finger.startMs = nowMs;
    g_finger.durationMs = drag ? kDragMs : kTapMs;
    g_finger.isDrag = drag;
    g_finger.hold = hold;
    g_finger.x0 = from.cx();
    g_finger.y0 = from.cy();
    g_finger.x1 = to.cx();
    g_finger.y1 = to.cy();
}

bool step_finger(uint32_t status, uint32_t heldButtons, uint64_t nowMs) {
    if (!g_finger.active) return false;
    const uint64_t elapsed = (nowMs >= g_finger.startMs) ? (nowMs - g_finger.startMs) : 0;
    float k = 0.0f;
    if (g_finger.isDrag) {
        if (elapsed > kDragStartDelayMs) {
            k = std::clamp(float(elapsed - kDragStartDelayMs) / float(kDragMoveMs), 0.0f, 1.0f);
        }
    }
    write_touch(status,
                g_finger.x0 + (g_finger.x1 - g_finger.x0) * k,
                g_finger.y0 + (g_finger.y1 - g_finger.y0) * k);
    if (elapsed >= g_finger.durationMs && !(g_finger.hold && (heldButtons & input::kA))) {
        g_finger.active = false;
    }
    return true;
}

uint32_t entry_of(uint32_t layout, uint32_t body) {
    const uint32_t head = ld32(layout + 0xD0u);
    uint32_t p = ok(head, 0x40u) ? ld32(head + 4u) : 0;
    for (int n = 0; n < 32 && ok(p, 0x40u) && p != head; ++n) {
        const uint32_t key = ld32(p + 0x0Cu);
        if (key == body) return p;
        p = ld32(key < body ? p + 8u : p);
    }
    return 0;
}

bool box_of(uint32_t body, Box& out) {
    float a[6]{};
    const uint32_t kind = ld32(body + 0xB4u);
    const uint32_t at = (kind == 1u) ? ld32(body + 0xD0u) : (body + 0xB8u);
    if (kind == 2u) {
        for (int i = 0; i < 6; ++i) a[i] = read_f32(at + 4u * i);
        const uint32_t m = ld32(body + 0xD4u);
        if (ok(m, 0x40u)) {
            for (int i = 0; i < 6; i += 3) {
                const float x = a[i], y = a[i + 1], z = a[i + 2];
                a[i] = read_f32(m) * x + read_f32(m + 4u) * y + read_f32(m + 8u) * z + read_f32(m + 12u);
                a[i + 1] = read_f32(m + 16u) * x + read_f32(m + 20u) * y + read_f32(m + 24u) * z + read_f32(m + 28u);
            }
        }
    } else if (kind == 1u && ok(at, 0x20u)) {
        for (int i = 0; i < 5; ++i) a[i] = read_f32(at + 4u * i);
    } else {
        return false;
    }
    out = {
        std::min(a[0], a[3]) + kWidth * 0.5f,
        kHeight * 0.5f - std::max(a[1], a[4]),
        std::max(a[0], a[3]) + kWidth * 0.5f,
        kHeight * 0.5f - std::min(a[1], a[4]),
    };
    return (out.w() > 8.0f) && (out.h() > 8.0f) &&
           std::isfinite(out.x0) && std::isfinite(out.y0) &&
           std::isfinite(out.x1) && std::isfinite(out.y1);
}

bool is_shown(uint32_t body) {
    const uint32_t node = ld32(body + 0x8Cu);
    return (ld32(body + 0x70u) & 0x33u) &&
           !(ok(node, 0x90u) && (ld8(node + 0x84u) & 0x7Cu) && !((ld32(node + 0x88u) >> 26) & 1u));
}

template <class F>
void each_body(F f) {
    const uint32_t windows = ld32(kWindows);
    if (!ok(windows, 0x60u)) return;
    for (uint32_t w = ld32(windows + 0x38u), n = 0; ok(w, 0x160u) && n < 16; w = ld32(w + 0x14Cu), ++n) {
        for (uint32_t b = ld32(w + 0x154u), k = 0; ok(b, 0xF0u) && k < 512; b = ld32(b + 0xE4u), ++k) {
            const uint32_t layout = ld32(b + 4u);
            if (ok(layout, 0xF0u)) f(b, layout);
        }
    }
}

std::vector<Target> collect_targets() {
    std::vector<Target> all;
    each_body([&](uint32_t b, uint32_t layout) {
        if (!is_shown(b) || ld32(b + 0x84u)) return;
        const uint32_t entry = entry_of(layout, b);
        Target t{};
        t.layout = layout;
        t.id = entry ? ld32(entry + 0x10u) : ~0u;
        t.group = ld32(b + 0x1Cu);
        if (t.id > 31u || !box_of(b, t.box)) return;
        t.enabled = !((ld32(layout + 0xE0u) >> t.id) & 1u) && !ld8(layout + 0xE9u);
        all.push_back(t);
    });
    return all;
}

uint32_t find_caller_object(uint32_t function) {
    uint32_t found = 0;
    each_body([&](uint32_t b, uint32_t layout) {
        if (found) return;
        const uint32_t entry = entry_of(layout, b);
        if (entry && ld32(entry + 0x20u) == function) {
            found = ld32(entry + 0x18u);
        }
    });
    return ok(found, 0x80u) ? found : 0;
}

const Target* find_target(const std::vector<Target>& all, uint32_t layout, uint32_t id) {
    for (const Target& t : all) {
        if (t.is(layout, id)) return &t;
    }
    return nullptr;
}

bool seen(const Box& b, float top = kHeader) {
    return b.cx() > 0.0f && b.cx() < kWidth && b.cy() > top && b.cy() < kHeight;
}

const Target* choose_target(const std::vector<Target>& all, uint64_t nowMs, float top = kHeader) {
    if (const Target* t = find_target(all, g_at.layout, g_at.id)) {
        g_missing_since_ms = 0;
        return t;
    }
    if (g_at.layout) {
        if (g_missing_since_ms == 0) g_missing_since_ms = nowMs;
        if (nowMs - g_missing_since_ms < kMissingMs) return nullptr;
    }
    g_missing_since_ms = 0;
    const Target* best = nullptr;
    auto area = [](const Target& t) { return t.box.w() * t.box.h(); };
    for (const Target& t : all) {
        if (!seen(t.box, top)) continue;
        const float d = best ? (area(t) - area(*best)) : 1.0f;
        if (!best || d > 1.0f || (d > -1.0f && (t.box.y0 < best->box.y0 - 1.0f ||
            (t.box.y0 < best->box.y0 + 1.0f && t.box.x0 < best->box.x0)))) {
            best = &t;
        }
    }
    return best;
}

const Target* step_target(const std::vector<Target>& all, const Box& from, Dir dir) {
    std::vector<Box> boxes;
    boxes.reserve(all.size());
    for (const Target& t : all) boxes.push_back(t.box);
    const int idx = next_box(boxes.data(), boxes.size(), from, dir);
    return (idx < 0) ? nullptr : &all[size_t(idx)];
}

template <class Pred>
void keep_targets(std::vector<Target>& all, Pred pred) {
    all.erase(std::remove_if(all.begin(), all.end(), [&](const Target& t) { return !pred(t); }), all.end());
}

uint32_t card_at(uint32_t panel, uint32_t index) {
    const uint32_t first = ld32(panel + 4u);
    const uint32_t end = ld32(panel + 8u);
    if (!ok(first, 4u) || !ok(end, 4u) || end < first) return 0;
    const uint32_t n = (end - first) / 4u;
    if (index >= n) return 0;
    const uint32_t card = ld32(first + 4u * index);
    return ok(card, 0x40u) ? card : 0;
}

bool card_box(uint32_t panel, Box& out) {
    const uint32_t card = card_at(panel, ld32(panel + 0x5Cu));
    if (!card) return false;
    const float x = read_f32(card + 0x10u) + kWidth * 0.5f;
    const float y = kHeight * 0.5f - read_f32(card + 0x28u);
    out = {x - 78.0f, y - 108.0f, x + 78.0f, y + 108.0f};
    return true;
}

void move_card(Cpu* c, uint32_t panel, uint32_t status, Dir dir) {
    const uint32_t system = ld32(kSystem);
    const uint32_t settings = ok(system, 0x20u) ? ld32(system + 0x10u) : 0;
    const uint32_t live = ok(settings, 0x20u) ? ld32(settings) : 0;
    if (!ok(live, 0x20u)) return;
    const uint32_t state = ld32(panel + 0x68u);
    const uint32_t type = ld32(live + 8u);
    if (state != 3u && state != 4u && state != 5u) return;

    uint32_t hold = ld32(status + 0u) & ~(kDirsMask | input::kA);
    uint32_t trig = ld32(status + 4u) & ~(kDirsMask | input::kA);
    uint32_t rel = ld32(status + 8u) & ~(kDirsMask | input::kA);
    if (dir == Dir::Left) { hold |= input::kLeft; trig |= input::kLeft; }
    if (dir == Dir::Right) { hold |= input::kRight; trig |= input::kRight; }
    st32(status + 0u, hold);
    st32(status + 4u, trig);
    st32(status + 8u, rel);
    stf32(status + 0x0Cu, 0.0f);
    stf32(status + 0x10u, 0.0f);

    if (dir == Dir::Left || dir == Dir::Right) {
        st32(live + 8u, 1u);
        st32(panel + 0x68u, 1u);
        guest_call(c, PMCS_ADDR_CARD_BUTTONS, {panel});
        if (ld32(panel + 0x68u) == 1u) st32(panel + 0x68u, state);
        st32(live + 8u, type);
    }
}

void strip_nav(uint32_t status, uint32_t mask) {
    for (uint32_t off : {0u, 4u, 8u}) {
        st32(status + off, ld32(status + off) & ~mask);
    }
    stf32(status + 0x0Cu, 0.0f);
    stf32(status + 0x10u, 0.0f);
}

void update_touch_preference(uint32_t status, uint32_t held, float lx, float ly) {
    if (ld16(status + 0x56u)) {
        g_touch_used = true;
    } else if (held || std::hypot(lx, ly) > 0.5f) {
        g_touch_used = false;
    }
}

}  // namespace

bool focus_hud_state(FocusHudState& out) {
    const uint64_t nowMs = pmcs::monotonic_ms();
    std::lock_guard<std::mutex> lk(g_focus_mu);
    if (!g_focus.active || nowMs > g_focus_until_ms) {
        out = {};
        return false;
    }
    out = g_focus;
    return true;
}

void reset() {
    g_repeat.reset();
    g_finger = {};
    g_at = {};
    g_active_page = 0;
    g_prev_buttons = 0;
    g_missing_since_ms = 0;
    g_touch_used = false;
    g_kept_a = false;
    clear_focus();
}

bool step_help(uint32_t status, uint32_t page) {
    if (!ok(page, 0x220u)) {
        clear_focus();
        return false;
    }
    const uint64_t nowMs = pmcs::monotonic_ms();
    const uint32_t held = ld32(status + 0u);
    const uint32_t pressed = ld32(status + 4u);
    const float lx = ldf32(status + 0x0Cu);
    const float ly = ldf32(status + 0x10u);
    g_prev_buttons = held;

    // Hardware mouse/touch always takes immediate priority.
    if (ld16(status + 0x56u)) {
        g_finger.active = false;
        g_touch_used = true;
        clear_focus();
        return true;
    }
    update_touch_preference(status, held & (kDirsMask | input::kA | input::kB), lx, ly);

    if (step_finger(status, held, nowMs)) {
        strip_nav(status, kDirsMask | input::kA);
        return true;
    }

    if (g_active_page != page) {
        g_active_page = page;
        g_at = {};
        g_repeat.reset();
        g_missing_since_ms = 0;
    }

    std::vector<Target> all = collect_targets();
    const uint32_t window = page + 0x110u;
    const bool modalOpen = std::any_of(all.begin(), all.end(), [&](const Target& t) {
        return t.layout == window && t.enabled;
    });
    keep_targets(all, [&](const Target& t) {
        return modalOpen ? (t.layout == window) : (t.layout == page + 0x18u && t.enabled);
    });

    if (modalOpen && (pressed & input::kB)) {
        if (const Target* okBtn = find_target(all, window, kWindowOk)) {
            start_touch(okBtn->box, okBtn->box, nowMs);
            strip_nav(status, kDirsMask | input::kA | input::kB);
            clear_focus();
            return true;
        }
    }

    const Dir rawDir = direction_from_input(held, lx, ly, g_repeat.last,
                                            input::kLeft, input::kRight, input::kUp, input::kDown);
    const Dir dir = g_repeat.step_ms(rawDir, nowMs);
    const Target* at = choose_target(all, nowMs);
    if (!at) {
        clear_focus();
        return false;
    }
    if (dir != Dir::None) {
        if (const Target* to = step_target(all, at->box, dir)) at = to;
    }
    g_at = *at;
    if ((pressed & input::kA) && at->enabled && seen(at->box)) {
        start_touch(at->box, at->box, nowMs, true);
        write_touch(status, at->box.cx(), at->box.cy());
    }
    strip_nav(status, kDirsMask | input::kA);
    publish_focus(!g_touch_used, at->box, nowMs);
    return true;
}

bool step_gallery(Cpu* c, uint32_t status) {
    const uint64_t nowMs = pmcs::monotonic_ms();
    const uint32_t held = ld32(status + 0u);
    const uint32_t pressed = ld32(status + 4u) | (held & ~g_prev_buttons);
    const float lx = ldf32(status + 0x0Cu);
    const float ly = ldf32(status + 0x10u);
    g_prev_buttons = held;
    if (!(held & input::kA)) g_kept_a = false;

    // Hardware mouse/touch always takes immediate priority.
    if (ld16(status + 0x56u)) {
        g_finger.active = false;
        g_touch_used = true;
        clear_focus();
        return false;
    }

    std::vector<Target> all = collect_targets();
    const bool open = std::any_of(all.begin(), all.end(), [](const Target& t) {
        return t.group == kGalleryGroup;
    });
    const uint32_t object = open ? find_caller_object(PMCS_ADDR_GALLERY_PAGES) : 0;
    if (!object) {
        if (g_active_page && !ok(g_active_page, 0x220u)) {
            g_active_page = 0;
        }
        g_finger.active = false;
        clear_focus();
        return false;
    }

    update_touch_preference(status, held & (kDirsMask | kShouldersMask | input::kA | input::kX), lx, ly);

    if (step_finger(status, held, nowMs)) {
        strip_nav(status, kDirsMask | kShouldersMask | input::kA | input::kX);
        return true;
    }

    if (g_active_page != object) {
        g_active_page = object;
        g_at = {};
        g_repeat.reset();
        g_missing_since_ms = 0;
    }

    const Dir rawDir = direction_from_input(held, lx, ly, g_repeat.last,
                                            input::kLeft, input::kRight, input::kUp, input::kDown);
    const Dir dir = g_repeat.step_ms(rawDir, nowMs);
    const bool pick = (pressed & input::kA) != 0 && !g_kept_a;

    // Prisma Museum card donation state (0x19A).
    if (ld32(object + 0x38u) == kDonateState) {
        const uint32_t panel = ld32(object + 0x70u);
        Box card{};
        if (!ok(panel, 0x80u) || !card_box(panel, card)) {
            clear_focus();
            return false;
        }
        const Target* nameBtn = find_target(all, ld32(object + 0x58u), kCardName);
        if (nameBtn && (((pressed & input::kX) != 0) || (pick && ld8(panel + 0x6Cu)))) {
            start_touch(nameBtn->box, nameBtn->box, nowMs);
            write_touch(status, nameBtn->box.cx(), nameBtn->box.cy());
            g_kept_a = pick;
        } else if (pick) {
            static const Box kDonateZone{560.0f, 180.0f, 720.0f, 380.0f};
            start_touch(card, kDonateZone, nowMs);
            write_touch(status, card.cx(), card.cy());
            g_kept_a = true;
        }
        move_card(c, panel, status, dir);
        strip_nav(status, input::kX);
        clear_focus();
        return true;
    }

    // Gallery list / viewer pages (Cards, Enemy Cards, Things, Sound, Art).
    if (pressed & kShouldersMask) {
        const bool back = (pressed & (input::kL | input::kZL)) != 0;
        if (const Target* pageBtn = find_target(all, ld32(object + 0x54u), back ? kPageBack : kPageNext);
            pageBtn && pageBtn->enabled && seen(pageBtn->box, 0.0f)) {
            start_touch(pageBtn->box, pageBtn->box, nowMs);
            write_touch(status, pageBtn->box.cx(), pageBtn->box.cy());
            strip_nav(status, kDirsMask | kShouldersMask | input::kA);
            publish_focus(!g_touch_used, pageBtn->box, nowMs);
            return true;
        }
    }

    keep_targets(all, [](const Target& t) { return t.enabled && seen(t.box, 0.0f); });
    const Target* at = choose_target(all, nowMs, 0.0f);
    if (!at) {
        clear_focus();
        return false;
    }
    if (dir != Dir::None) {
        if (const Target* to = step_target(all, at->box, dir)) at = to;
    }
    g_at = *at;
    if (pick) {
        start_touch(at->box, at->box, nowMs);
        write_touch(status, at->box.cx(), at->box.cy());
        g_kept_a = true;
    }
    strip_nav(status, kDirsMask | kShouldersMask | input::kA);
    publish_focus(!g_touch_used, at->box, nowMs);
    return true;
}

}  // namespace pmcs::menupad
