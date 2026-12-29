// Real Ultrawide / Expand mode (16:10 .. 21.5:9) for Paper Mario: Color Splash.
// Derived from SomeComputerGuy/paintsplash title_view.cpp, drc_cards.cpp, and drc_lists.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "pmcs_expand.h"
#include "pmcs_expand_math.h"
#include "pmcs_drc_shapes.h"
#include "pmcs_addrs.h"
#include "pmcs_boot.h"
#include "pmcs_pacing.h"
#include "pmcs_state.h"
#include "aspect.h"
#include "gx2/gx2_cmd.h"
#include "runtime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace pmcs::expand {
namespace {

using expand_math::Gap;
using expand_math::Gaps;
using expand_math::LayoutView;
using expand_math::Piece;
using expand_math::Point;
using expand_math::Scale;
using expand_math::View;

constexpr uint32_t kProjectionBytes = 0xACu;
constexpr uint32_t kField = 0x100B5EECu;
constexpr uint32_t kProgress = 0x100B5F54u;
constexpr uint32_t kFieldMenu = 0x100B5F6Cu;
constexpr uint32_t kCardPage = 0x100458F0u;
constexpr uint32_t kBattles = 0x100B5F40u;
constexpr uint32_t kBattleUi = 0x100B5F44u;
constexpr uint32_t kCutouts = 0x100B5F20u;
constexpr uint32_t kMenuOpening = 1u, kMenuOpen = 2u, kMenuClosing = 4u;
constexpr uint32_t kBinAt = 0x29Cu;
constexpr Point kBin{570.0f, 140.0f};
constexpr float kStatusRow = 96.0f, kItemRow = 107.0f;
constexpr uint32_t kRowStep = 0x10130FE8u, kRowLeft = 0x10046598u, kRowRight = 0x100465A0u;
constexpr uint32_t kStatusFloor = 0x100460D4u;
constexpr uint32_t kItemCount = 0x14Cu;
constexpr uint32_t kEnemyMonitorName = 0x1001E62Cu;

constexpr Gap kStatusGaps[] = {{255.0f, 0.3f, 200.0f}, {-97.0f, 0.35f, 200.0f}, {-349.0f, 0.35f, 200.0f}};
constexpr Gap kHelpGaps[] = {{215.0f, 0.5f, -198.0f}, {-195.0f, 0.5f, -198.0f}};
constexpr Gap kSettingGaps[] = {{247.0f, 0.1f, 240.0f}, {72.0f, 0.35f, 220.0f}, {-10.0f, 0.1f, -20.0f}, {-192.0f, 0.3f, -40.0f}, {-270.0f, 0.15f, -110.0f}};
constexpr Gap kItemsGaps[] = {{-349.0f, 1.0f, 200.0f}};

struct Saved {
    uint32_t at = 0;
    std::string bytes;
    Saved(uint32_t a, uint32_t n) : at(a), bytes(reinterpret_cast<const char*>(mem::ptr(a)), n) {}
    void restore() const { std::memcpy(mem::ptr(at), bytes.data(), bytes.size()); }
};

std::atomic<float> g_pub_wide{1.0f};
std::atomic<float> g_pub_tall{1.0f};
std::atomic<float> g_pub_dark_sides{0.0f};
std::atomic<bool> g_pub_full_page{false};

View g_view{};
float g_sides_fade = 0.0f;
std::vector<Saved> g_kept;
std::vector<uint32_t> g_flat;
uint32_t g_tv = 0;
uint32_t g_one_picture = 0;
uint32_t g_root = 0;

Scale g_part{}, g_card{}, g_backdrop{};
int g_row_cards = 7;
float g_slide = 0.0f;
float g_page_slide[4]{};
uint32_t g_monitor_crop = 0;
uint32_t g_coins[2]{};
bool g_row_modified = false;

bool ok(uint32_t p, uint32_t size = 0x100u) {
    return p >= mem::kMem2Start && p <= mem::kMem2End - size && !(p & 3u);
}

const char* cstr(uint32_t p) {
    return (p >= mem::kMem2Start && p < mem::kMem2End - 0x40u)
        ? reinterpret_cast<const char*>(mem::ptr(p)) : "";
}

uint32_t f32_bits(float v) {
    uint32_t b = 0;
    std::memcpy(&b, &v, 4);
    return b;
}

void gx2_set_viewport(float x, float y, float w, float h, float n, float f) {
    gx2::set_reg(0xA10Fu, f32_bits(w * 0.5f));
    gx2::set_reg(0xA110u, f32_bits(x + w * 0.5f));
    gx2::set_reg(0xA111u, f32_bits(h * -0.5f));
    gx2::set_reg(0xA112u, f32_bits(y + h * 0.5f));
    gx2::set_reg(0xA113u, f32_bits((f - n) * 0.5f));
    gx2::set_reg(0xA114u, f32_bits((n + f) * 0.5f));
}

const char* cam_name(uint32_t cam) {
    const uint32_t nm = ok(cam, 0x188u) ? ld32(cam + 0x17Cu) : 0u;
    return cstr(nm);
}

const char* model_name(uint32_t model) {
    const uint32_t nm = ok(model, 0x20u) ? ld32(model + 0x0Cu) : 0u;
    return cstr(nm);
}

std::vector<uint32_t> cameras_for(uint32_t pipeline, uint32_t target) {
    std::vector<uint32_t> out;
    const uint32_t sceneMgr = ok(pipeline, 0x40u) ? ld32(pipeline + 8u) : 0u;
    const uint32_t list = ok(sceneMgr, 0x60u) ? ld32(sceneMgr + 0x54u) : 0u;
    if (!ok(list, 0x10u)) return out;
    for (uint32_t cam = ld32(list), n = 0; ok(cam, 0x190u) && n < 256; cam = ld32(cam + 0x170u), ++n) {
        const uint32_t st = ld32(cam + 0x178u);
        if (ld32(cam + 0x180u) == target && ok(st, 0x20u) && ld8(st + 0x1Du)) {
            out.push_back(cam);
        }
    }
    return out;
}

std::vector<uint32_t> models_in_scene(uint32_t scene) {
    std::vector<uint32_t> out;
    for (uint32_t m = ok(scene, 0x50u) ? ld32(scene + 0x3Cu) : 0u; ok(m, 0x90u) && out.size() < 256; m = ld32(m + 4u)) {
        out.push_back(m);
    }
    return out;
}

bool walls_end() {
    static constexpr const char* kRooms[] = {
        "Fld_B3_LinenRoom", "Fld_B3_Room", "Fld_B4_BaseHall", "Fld_BB_ShuffleFence",
        "Fld_R4_HotSpa", "Fld_RB_TowerTop", "Fld_TN_ArtGallery", "Fld_TN_CardGallery",
        "Fld_TN_GalleryHall", "Fld_TN_GuestHouse", "Fld_TN_Shop", "Fld_TN_SoundGallery",
        "Fld_TN_StoreRoom", "Fld_V3_KinopioRoom",
    };
    const uint32_t progress = ld32(kProgress);
    if (!ok(progress, 0x40u)) return false;
    const char* map = cstr(progress + 0x10u);
    if (!map || !*map) return false;
    return std::any_of(std::begin(kRooms), std::end(kRooms), [&](const char* r) {
        return !std::strncmp(map, r, std::strlen(r));
    });
}

View cover_view() {
    return {1.0f / g_view.up, 1.0f / g_view.wide, 1.0f / g_view.wide};
}

View expand_view_for_cam(uint32_t cam) {
    const char* nm = cam_name(cam);
    if (!std::strcmp(nm, "paperyze_camera_tv_eft")) return cover_view();
    if (!std::strstr(nm, "fade") && !std::strstr(nm, "Fade")) return g_view;
    View v;
    for (uint32_t m : models_in_scene(ld32(cam + 0x184u))) {
        const std::string mn = model_name(m);
        if (mn.starts_with("FadeBtl") || mn.starts_with("FadeGameOver") ||
            (mn.ends_with("_Bg") && g_view.wide == 1.0f)) {
            return cover_view();
        }
        if (mn.ends_with("_Bg")) return g_view;
        if (mn.starts_with("FadeCircle")) v = g_view;
    }
    return v;
}

void project(Cpu* c, uint32_t p) {
    if (!ok(p, kProjectionBytes)) return;
    const uint32_t fn = ld8(p + 0x28u) ? PMCS_ADDR_PROJ_PERSP : PMCS_ADDR_PROJ_ORTHO;
    guest_call(c, fn, {p});
}

void widen_projection(uint32_t p, const View& v) {
    if (!ok(p, kProjectionBytes)) return;
    if (!ld8(p + 0x28u)) {
        stf32(p + 0x08u, ldf32(p + 0x08u) * v.wide);
        stf32(p + 0x0Cu, ldf32(p + 0x0Cu) * v.wide);
        stf32(p + 0x10u, ldf32(p + 0x10u) * v.down);
        stf32(p + 0x14u, ldf32(p + 0x14u) * v.up);
        return;
    }
    const float tall = (v.up + v.down) * 0.5f;
    const float zoom = float(ldf32(p + 0x24u));
    if (zoom != 0.0f) {
        const float fovy = float(ldf32(p + 0x1Cu));
        stf32(p + 0x1Cu, 2.0f * std::atan(tall * std::tan(fovy * zoom * 0.5f)) / zoom);
    }
    stf32(p + 0x20u, float(ldf32(p + 0x20u)) * v.wide / tall);
    if (v.up != v.down) {
        stf32(p + 0x40u, 0.0f);
        stf32(p + 0x44u, v.up / tall - 1.0f);
        stf32(p + 0x48u, 1.0f);
        stf32(p + 0x4Cu, 1.0f);
        st8(p + 0x50u, 0u);
    }
}

void restore_cameras(Cpu* c) {
    if (g_kept.empty()) return;
    const std::vector<Saved> kept = std::exchange(g_kept, {});
    for (const Saved& s : kept) s.restore();
    for (const Saved& s : kept) {
        if (s.bytes.size() == kProjectionBytes) {
            project(c, s.at);
            s.restore();
        }
    }
}

void hide_corners(uint32_t scene) {
    for (uint32_t m : models_in_scene(scene)) {
        const uint32_t count = ld16(m + 0x44u);
        const uint32_t shapes = ld32(m + 0x4Cu);
        const uint32_t seen = ld32(m + 0x80u);
        if (!std::strstr(model_name(m), "LayoutDrc") || !ok(shapes) || !ok(seen, count + 4u)) continue;
        for (uint32_t i = 0; i < count; ++i) {
            const uint32_t shape = ld32(shapes + i * 0x34u);
            const uint32_t at = ok(shape, 8u) ? (shape + 4u + ld32(shape + 4u)) : 0u;
            const char* nm = cstr(at);
            if (std::strncmp(nm, "SdwL0", 5) && std::strncmp(nm, "SdwL1", 5) &&
                std::strncmp(nm, "SdwR0", 5) && std::strncmp(nm, "SdwR1", 5)) {
                continue;
            }
            g_kept.emplace_back(seen + i, 1u);
            st8(seen + i, 0u);
        }
    }
}

void apply_cameras(Cpu* c, const std::vector<uint32_t>& cams) {
    g_flat.clear();
    for (uint32_t cam : cams) {
        const uint32_t p = ld32(cam + 0x160u);
        if (!ok(p, kProjectionBytes)) continue;
        const View v = expand_view_for_cam(cam);
        if (v.wide == 1.0f && v.up == 1.0f) continue;
        if (v.on() && !ld8(p + 0x28u)) g_flat.push_back(ld32(cam + 0x184u));
        g_kept.emplace_back(p, kProjectionBytes);
        widen_projection(p, v);
        project(c, p);
    }
}

bool is_flat_layout(uint32_t layout) {
    return ok(layout, 8u) && std::find(g_flat.begin(), g_flat.end(), ld32(layout + 4u)) != g_flat.end();
}

bool is_full_page_active(uint32_t& outCardsPage) {
    outCardsPage = 0u;
    const uint32_t menu = ld32(kFieldMenu);
    const uint32_t menuState = ok(menu, 0x28u) ? ld32(menu) : 0u;
    if (menuState >= kMenuOpening && menuState <= kMenuClosing) {
        if (menuState == kMenuOpen) {
            const uint32_t pages = ld32(menu + 0x1Cu);
            const uint32_t front = ok(pages, 0x28u) ? ld32(pages + 8u) : 0u;
            if (ok(front, 0x10u) && ld32(front + 8u) == kCardPage && !ld8(pages + 0x24u)) {
                outCardsPage = front - 0x0Cu;
            }
        }
        return true;
    }
    const uint32_t battle = ld32(kBattles);
    const uint32_t ui = ld32(kBattleUi);
    if (ok(battle, 0x20u) && ld8(battle + 0x15u) && ok(ui, 0x2000u) &&
        !ld8(ui + 0x1F44u) && !ld8(ui + 0x1F45u)) {
        return true;
    }
    return false;
}

void update_card_row(bool on, LayoutView layoutView) {
    if (!on) {
        if (g_row_modified) {
            stf32(kRowStep, 159.72f);
            stf32(kRowLeft, -500.0f);
            stf32(kRowRight, 500.0f);
            g_row_modified = false;
        }
        g_row_cards = 7;
        return;
    }
    const float w = 16.0f * g_view.wide;
    const float h = 9.0f * g_view.up;
    const Scale cardS = expand_math::card(layoutView, w, h);
    const Scale partS = expand_math::part(w, h);
    const expand_math::Row r = expand_math::row((layoutView == LayoutView::Menu) ? (cardS.x / partS.x) : 1.0f, partS.x);
    stf32(kRowStep, r.step);
    stf32(kRowLeft, -r.edge);
    stf32(kRowRight, r.edge);
    g_row_cards = r.cards;
    g_row_modified = true;
}

// ---- DRC layout / shape helpers (drc_cards.cpp + title_view.cpp) ----

enum class LayoutKind { Other, Parts, TopBar, Cursor, Whole, Shapes, Page };

LayoutKind layout_kind(uint32_t layout) {
    static constexpr struct { const char* file; LayoutKind kind; } kFiles[] = {
        {"Fld/PanelLayoutDRC.bfres", LayoutKind::Parts},
        {"Fld/Tab.bfres", LayoutKind::TopBar},
        {"Btl/CurPnl.bfres", LayoutKind::Cursor},
        {"Town/ShopLayoutDrc.bfres", LayoutKind::Parts},
        {"Paperyze/PnlLayoutDrc.bfres", LayoutKind::Parts},
        {"Town/CurSell.bfres", LayoutKind::Cursor},
        {"Btl/LayoutDrc.bfres", LayoutKind::Parts},
        {"Btl/AC.bfres", LayoutKind::Shapes},
        {"Btl/WarningEff.bfres", LayoutKind::Shapes},
        {"Btl/WarningKMK.bfres", LayoutKind::Shapes},
        {"Btl/WarningSand.bfres", LayoutKind::Shapes},
        {"Fld/StatusBg.bfres", LayoutKind::Page},
        {"Fld/ItemBg.bfres", LayoutKind::Page},
        {"Fld/BtnItemList.bfres", LayoutKind::Page},
        {"Fld/Manual.bfres", LayoutKind::Page},
        {"Fld/Setting.bfres", LayoutKind::Page},
        {"Cmn/FadeBtlKMK.bfres", LayoutKind::Whole},
        {"Cmn/PMeterLayout.bfres", LayoutKind::Whole},
    };
    const char* path = cstr(ok(layout, 0x10u) ? ld32(layout + 8u) : 0u);
    if (std::strncmp(path, "Graphics/UI/", 12)) return LayoutKind::Other;
    for (const auto& f : kFiles) {
        if (!std::strcmp(path + 12, f.file)) return f.kind;
    }
    if (!std::strncmp(path + 12, "Fld/StatusList.", 15)) return LayoutKind::Page;
    return LayoutKind::Other;
}

bool on_gamepad(uint32_t model) {
    const uint32_t scene = ok(model, 0x10u) ? ld32(model + 8u) : 0u;
    return ok(scene, 0x30u) && std::strstr(cstr(scene + 0x14u), "_drc") != nullptr;
}

void scale_rows(uint32_t matrix, Scale s) {
    for (uint32_t i = 0; i < 3; ++i) {
        stf32(matrix + 4u * i, ldf32(matrix + 4u * i) * s.x);
        stf32(matrix + 16u + 4u * i, ldf32(matrix + 16u + 4u * i) * s.y);
    }
}

Scale part_scale(uint32_t node) {
    const uint32_t inner = ok(node, 0x10u) ? ld32(node + 0x0Cu) : 0u;
    const char* nm = cstr(ok(inner, 0xE8u) ? ld32(inner + 0xE0u) : 0u);
    if (!std::strcmp(nm, "l_Bg")) return g_backdrop;
    if (!std::strcmp(nm, "l_PnlSpace")) return g_card;
    if (!std::strcmp(nm, "l_PnlWdw")) return expand_math::window(g_part, 1.4f);
    if (!std::strcmp(nm, "l_PnlSetSpace")) return {1.0f, g_card.y};
    return g_part;
}

const Gaps* gaps_of(uint32_t layout, int& page) {
    static constexpr struct { const char* file; Gaps gaps; } kPages[] = {
        {"Fld/StatusBg.", kStatusGaps},
        {"Fld/Manual.", kHelpGaps},
        {"Fld/Setting.", kSettingGaps},
        {"Fld/ItemBg.", kItemsGaps},
    };
    const char* path = cstr(ok(layout, 0x10u) ? ld32(layout + 8u) : 0u);
    if (std::strncmp(path, "Graphics/UI/", 12)) return nullptr;
    const char* file = path + 12;
    for (page = 0; page < int(std::size(kPages)); ++page) {
        if (!std::strncmp(file, kPages[page].file, std::strlen(kPages[page].file))) {
            return &kPages[page].gaps;
        }
    }
    return nullptr;
}

float side_extra() {
    return g_view.on() ? expand_math::extra_side(g_part) : 0.0f;
}

float height_extra() {
    return (g_view.on() && g_part.y < 1.0f) ? expand_math::extra_height(g_part) : 0.0f;
}

void widen_page(uint32_t matrix, uint32_t layout, uint32_t model) {
    struct Move {
        const char* bone;
        float share, left, right;
    };
    struct WidePage {
        const char* file;
        int page, pattern;
        std::vector<Move> moves;
    };
    constexpr int kDiamonds = 43;
    static const WidePage kWide[] = {
        {"Fld/StatusBg.", 0, kDiamonds, {
            {"PaintStar", -0.5f, 0, 0}, {"Hammer", -0.5f, 0, 0}, {"PaintStarFont", -0.5f, 0, 0},
            {"StatusSheet", -0.5f, 0, 0}, {"l_StatusScrollBg", 0.0f, -10.0f, 640.0f},
            {"SdwL", -1, 0, 0}, {"SdwLB", -1, 0, 0}, {"SdwLT", -1, 0, 0},
            {"SdwR", 1, 0, 0}, {"SdwRB", 1, 0, 0}, {"dwRT", 1, 0, 0}}},
        {"Fld/Manual.", 1, kDiamonds, {
            {"SRTDJB", -1, 0, 0}, {"l_BtnDJB", -1, 0, 0}, {"SRTBtn2", 1, 0, 0},
            {"SdwL", -1, 0, 0}, {"SdwLB", -1, 0, 0}, {"SdwLT", -1, 0, 0},
            {"SdwR", 1, 0, 0}, {"SdwRB", 1, 0, 0}, {"SdwRT", 1, 0, 0}}},
        {"Fld/ItemBg.", 3, kDiamonds, {
            {"l_pTab", -1, 0, 0}, {"l_ItemScrollBg", -1.0f, -520.0f, 640.0f},
            {"SdwL", -1, 0, 0}, {"SdwLB", -1, 0, 0}, {"SdwLT", -1, 0, 0},
            {"SdwR", 1, 0, 0}, {"SdwRB", 1, 0, 0}, {"SdwRT", 1, 0, 0}}},
    };
    const char* path = cstr(ok(layout, 0x10u) ? ld32(layout + 8u) : 0u);
    if (std::strncmp(path, "Graphics/UI/", 12)) return;
    const char* file = path + 12;
    const float more = side_extra();
    const float x = float(ldf32(matrix + 0x0Cu));
    float share = 0.0f;
    float slide = x;
    const WidePage* wp = nullptr;
    for (const WidePage& w : kWide) {
        if (!std::strncmp(file, w.file, std::strlen(w.file))) { wp = &w; break; }
    }
    if (wp) {
        g_page_slide[wp->page] = x;
        std::vector<drc_shapes::Pose> poses;
        poses.reserve(wp->moves.size());
        for (const Move& m : wp->moves) {
            const float grow = (m.right != 0.0f) ? ((m.right - m.left + (1.0f - m.share) * more) / (m.right - m.left)) : 1.0f;
            poses.push_back({m.bone, {m.right != 0.0f ? (m.right + more - m.right * grow) : (m.share * more), 0.0f}, {grow, 1.0f}});
        }
        drc_shapes::widen_page(model, wp->page, wp->pattern, more);
        drc_shapes::pose(model, poses, more > 0.0f ? 1.0f : 0.0f);
    } else if (!std::strncmp(file, "Fld/StatusList.", 15)) {
        slide = g_page_slide[0];
        share = 0.5f;
    } else if (!std::strncmp(file, "Fld/BtnItemList.", 16)) {
        slide = g_page_slide[3];
        share = (x - slide < 72.0f) ? (-1.0f / 6.0f) : (1.0f / 6.0f);
    }
    if (!(more > 0.0f)) return;
    scale_rows(matrix, {g_part.x, 1.0f});
    stf32(matrix + 0x0Cu, slide + (x - slide + share * more) * g_part.x);
}

void place_page(uint32_t matrix, uint32_t layout, uint32_t model) {
    int page = 0;
    const bool wideMode = side_extra() > 0.0f;
    const Scale p = (g_view.on() && g_part.y < 1.0f) ? g_part : Scale{};
    if (const Gaps* gaps = gaps_of(layout, page)) {
        drc_shapes::fit_page(model, page, *gaps, p, !wideMode);
    }
    widen_page(matrix, layout, model);
    if (wideMode) return;
    scale_rows(matrix, p);
    stf32(matrix + 0x1Cu, expand_math::place_in_top_bar(p, {0.0f, float(ldf32(matrix + 0x1Cu))}).y);
}

// Battle enemy monitor helpers (040c2f7d).
constexpr float kMonitorX = 491.0f, kMonitorSlideY = 136.0f, kMonitorFrames = 14.0f;
constexpr float kAboveButton = 148.0f, kGameAbove = 108.0f, kGameAboveInRoshambo = 84.0f;
constexpr float kCornerRoom = 30.0f;

float monitor_size(uint32_t model) {
    if (!ok(model, 0x80u)) return 0.0f;
    const uint32_t anim = ld32(model + 0x78u);
    const uint32_t st = ok(anim, 0x50u) ? ld32(anim) : 0u;
    if (!ok(st, 0x50u)) return 0.0f;
    const float t = std::clamp(float(ldf32(st + 0x48u)) / kMonitorFrames, 0.0f, 1.0f);
    return std::strcmp(cstr(st + 8u), "LToS") ? t : (1.0f - t);
}

Scale monitor_shape(float size) {
    return {1.0f + (g_view.wide - 1.0f) * size, 1.0f + (g_view.up - 1.0f) * size};
}

void write_crop(uint32_t values, Point mid, Scale p) {
    const float x = mid.x / p.x - 0.5f;
    const float y = mid.y / p.y - 0.5f;
    const float to[] = {
        p.x, p.y, 0.0f,
        -std::clamp(x, 0.0f, std::max(1.0f / p.x - 1.0f, 0.0f)),
        -std::clamp(y, 0.0f, std::max(1.0f / p.y - 1.0f, 0.0f)),
    };
    for (uint32_t i = 0; i < 5; ++i) stf32(values + 4u + 4u * i, to[i]);
}

void place_monitor(uint32_t matrix, uint32_t model, Point at, Scale p) {
    const float sz = monitor_size(model);
    const Scale sh = monitor_shape(sz);
    scale_rows(matrix, {p.x * sh.x, p.y * sh.y});
    stf32(matrix + 0x0Cu, at.x * (1.0f - sz) + kMonitorX * sz * p.x * sh.x);
    stf32(matrix + 0x1Cu, at.y * (1.0f - sz) + kMonitorSlideY * sz * p.y * sh.y);
    const uint32_t values = drc_shapes::changed_value(model, "MtMonitor", "texsrt0");
    if (values && values != g_monitor_crop) {
        write_crop(values, {0.5f, 0.5f}, {sh.x / g_view.wide, sh.y / g_view.up});
    }
}

void find_coins(uint32_t layout, uint32_t model) {
    static constexpr const char* kBattle[] = {"Graphics/UI/Btl/LayoutTv.bfres", "Graphics/UI/Btl/LayoutDrc.bfres"};
    const char* path = cstr(ok(layout, 0x10u) ? ld32(layout + 8u) : 0u);
    for (size_t i = 0; i < 2; ++i) {
        if (!std::strcmp(path, kBattle[i])) g_coins[i] = model;
    }
}

void place_coins(uint32_t model) {
    if ((model != g_coins[0] && model != g_coins[1]) || std::strcmp(drc_shapes::name(model), "Coin")) return;
    const uint32_t anim = ok(model, 0x80u) ? ld32(model + 0x78u) : 0u;
    const uint32_t states = (ok(anim, 8u) && ld32(anim + 4u) >= 3u) ? ld32(anim) : 0u;
    if (!ok(states, 0x300u)) return;
    int blanks = 0;
    for (uint32_t i = 0; i < 3; ++i) {
        blanks += (float(ldf32(states + 0x100u * i + 0x48u)) >= 10.0f) ? 1 : 0;
    }
    const drc_shapes::Pose p[] = {{"Icon", {43.0f + 40.0f * float(blanks - 1), 0.0f}}};
    drc_shapes::pose(model, p, blanks ? 1.0f : 0.0f);
}

bool place_waiting_offscreen(uint32_t matrix, float middle = 0.0f) {
    const float y = float(ldf32(matrix + 0x1Cu));
    const float seen = y + middle;
    const float away = std::clamp((std::fabs(seen) - 380.0f) / 20.0f, 0.0f, 1.0f);
    if (away > 0.0f) stf32(matrix + 0x1Cu, y + std::copysign(away * (g_view.up - 1.0f) * 360.0f, seen));
    const float x = float(ldf32(matrix + 0x0Cu));
    const float aside = std::clamp((std::fabs(x) - 660.0f) / 20.0f, 0.0f, 1.0f);
    if (aside > 0.0f) stf32(matrix + 0x0Cu, x + std::copysign(aside * (g_view.wide - 1.0f) * 640.0f, x));
    return away > 0.0f || aside > 0.0f;
}

void stretch_battle_strip(uint32_t part, uint32_t matrix) {
    struct Strip { const char* name; float inner, height; };
    static constexpr Strip kStrips[] = {{"TvTapeU", -22.0f, 79.0f}, {"TvTapeD", 44.0f, 104.0f}, {"PnlSpace", 233.0f, 482.0f}};
    const char* nm = model_name(part);
    if (!std::strcmp(nm, "Bg")) {
        for (uint32_t at = 0x00u; at < 0x10u; at += 4u) stf32(matrix + at, ldf32(matrix + at) * g_view.wide);
    }
    for (const Strip& s : kStrips) {
        if (std::strcmp(nm, s.name)) continue;
        const float more = (g_view.up - 1.0f) * 360.0f / s.height;
        for (uint32_t at = 0x10u; at < 0x1Cu; at += 4u) stf32(matrix + at, ldf32(matrix + at) * (1.0f + more));
        stf32(matrix + 0x1Cu, ldf32(matrix + 0x1Cu) - more * s.inner);
        for (uint32_t at = 0x00u; at < 0x10u; at += 4u) stf32(matrix + at, ldf32(matrix + at) * g_view.wide);
    }
}

void widen_level_card(uint32_t model) {
    static constexpr const char* kLayers[] = {"Bg", "D_B", "D_M", "D_F", "U_B", "U_M", "U_F"};
    constexpr int kFirst = 18, kUnit = 10, kPicture = 255, kMiddle = 128;
    constexpr float kSlide = 1500.0f;
    const char* nm = model_name(model);
    const size_t len = std::strlen(nm);
    if (len <= 3 || nm[2] != '_') return;
    const auto it = std::find_if(std::begin(kLayers), std::end(kLayers), [&](const char* l) {
        return !std::strcmp(nm + 3, l);
    });
    if (it == std::end(kLayers)) return;
    auto steps = [](float w) {
        return static_cast<int>(std::ceil(std::max(0.0f, (w - 1.0f) * expand_math::kHalfWidth / float(kUnit))));
    };
    static const drc_shapes::Drawing kSheet[] = {{"Frm_", [](Scale p) {
        const int more = static_cast<int>(std::ceil(std::max(0.0f, (1.0f / p.x - 1.0f) * expand_math::kHalfWidth / float(kUnit))));
        std::vector<Piece> pieces;
        auto add = [&](float x, int from, int to) {
            const float right = x + float(to - from) * float(kUnit);
            pieces.push_back({{{{x, -expand_math::kHalfHeight}, uint8_t(from), 255},
                               {{right, -expand_math::kHalfHeight}, uint8_t(to), 255},
                               {{right, expand_math::kHalfHeight}, uint8_t(to), 0},
                               {{x, expand_math::kHalfHeight}, uint8_t(from), 0}}});
        };
        add(-expand_math::kHalfWidth, 0, kMiddle);
        if (more > 0) {
            add(-expand_math::kHalfWidth - float(more * kUnit), kPicture - more, kPicture);
            add(expand_math::kHalfWidth, kMiddle, kMiddle + more);
        }
        return pieces;
    }}};
    static const drc_shapes::Quad kTear[] = {{"End_", -90.0f, 90.0f, 1.0f, 1.0f}};
    const float side = float(steps(g_view.wide) * kUnit);
    drc_shapes::draw(model, kFirst + int(it - std::begin(kLayers)), kSheet, {1.0f / g_view.wide, 1.0f});
    drc_shapes::spread(model, kTear, side);
    if (side <= 0.0f) return;
    const uint32_t count = ld16(model + 0x44u);
    const uint32_t shapes = ld32(model + 0x4Cu);
    if (!ok(shapes)) return;
    auto xptr = [&](uint32_t i) -> uint8_t* {
        const uint32_t m = ld32(shapes + i * 0x34u + 0x30u);
        return ok(m) ? mem::ptr(m + ld8(model + 0x86u) * 0x100u + 0x0Cu) : nullptr;
    };
    float slid = 0.0f;
    for (uint32_t i = 0; i < count; ++i) {
        if (uint8_t* xp = xptr(i)) {
            float at = 0.0f;
            std::memcpy(&at, xp, 4);
            slid = std::min(slid, at);
        }
    }
    for (uint32_t i = 0; slid < 0.0f && i < count; ++i) {
        if (uint8_t* xp = xptr(i)) {
            float at = 0.0f;
            std::memcpy(&at, xp, 4);
            at += slid * 2.0f * side / kSlide;
            std::memcpy(xp, &at, 4);
        }
    }
}

// Character banners (Eyecatch*: Mario, Peach, etc.) undistorted (ff3613db).
void shape_banner(uint32_t model) {
    static constexpr const char* kCovers[] = {"Bg", "Tape", "Confett", "FlowPaper"};
    if (!g_view.on() || std::strncmp(drc_shapes::name(model), "Eyecatch", 8)) return;
    const float cover = std::max(g_view.wide, g_view.up);
    const uint32_t count = ld16(model + 0x44u);
    const uint32_t shapes = ld32(model + 0x4Cu);
    if (!ok(shapes)) return;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t at = shapes + i * 0x34u;
        const uint32_t shape = ld32(at);
        const uint32_t matrix = ld32(at + 0x30u);
        if (!ok(shape, 8u) || !ok(matrix)) continue;
        const char* nm = cstr(shape + 4u + ld32(shape + 4u));
        const bool isCover = std::any_of(std::begin(kCovers), std::end(kCovers), [&](const char* c) {
            return !std::strncmp(nm, c, std::strlen(c));
        });
        const float sz = isCover ? cover : 1.0f;
        float rows[8]{};
        void* const to = mem::ptr(matrix + ld8(model + 0x86u) * 0x100u);
        std::memcpy(rows, to, sizeof rows);
        for (int k = 0; k < 8; ++k) rows[k] *= sz / (k < 4 ? g_view.wide : g_view.up);
        std::memcpy(to, rows, sizeof rows);
    }
}

// Battle Spin light belts reach both sides (0ef4763d).
void widen_belts(uint32_t model) {
    constexpr int kSlot = 25;
    static const drc_shapes::Drawing kBelts[] = {
        {"SlotFrmU__MtSlotFrmU", expand_math::belt},
        {"SlotFrmD__MtSlotFrmD", expand_math::belt},
    };
    if (std::strcmp(drc_shapes::name(model), "SlotFrm")) return;
    drc_shapes::draw(model, kSlot, kBelts, {1.0f / g_view.wide, 1.0f});
}

template <int kCap, int kHalf, int kHalfHeight, int kTop>
std::vector<Piece> tab_sheet(Scale p) {
    return expand_math::three_slices(float(kHalf), float(kHalfHeight), expand_math::extra_side(p) / 3.0f, uint8_t(kCap), uint8_t(kTop));
}

}  // namespace

float on_swap(Cpu* c, float requestedAspect) {
    // Always restore cameras from the frame just built before doing anything else (2e3e020a).
    if (c) restore_cameras(c);

    const float prevAspect = g_view.aspect();
    const bool original = (aspect::mode() == aspect::kOriginal) || pmcs::state::movie.load(std::memory_order_relaxed);
    const View next = original ? View{} : expand_math::view_for_aspect(requestedAspect);
    g_view = next;

    const bool on = g_view.on();
    g_pub_wide.store(g_view.wide, std::memory_order_relaxed);
    g_pub_tall.store(g_view.up, std::memory_order_relaxed);

    const float w = 16.0f * g_view.wide;
    const float h = 9.0f * g_view.up;
    g_part = on ? expand_math::part(w, h) : Scale{};
    g_backdrop = on ? expand_math::backdrop(w, h) : Scale{};

    uint32_t cardsPage = 0u;
    const bool fullPage = on && is_full_page_active(cardsPage);
    g_pub_full_page.store(fullPage, std::memory_order_relaxed);

    const uint32_t menu = ld32(kFieldMenu);
    const uint32_t menuState = ok(menu, 8u) ? ld32(menu) : 0u;
    const LayoutView layoutView = (menuState >= kMenuOpening && menuState <= kMenuClosing)
        ? LayoutView::Menu : LayoutView::Battle;
    g_card = on ? expand_math::card(layoutView, w, h) : Scale{};
    update_card_row(on, layoutView);

    if (cardsPage && ok(cardsPage, kBinAt + 8u)) {
        const Point bin = expand_math::below_top_bar(g_part, kBin);
        stf32(cardsPage + kBinAt, expand_math::across(g_part.x, kBin.x, false));
        stf32(cardsPage + kBinAt + 4u, bin.y);
    }

    const uint32_t battle = ld32(kBattles);
    const bool inBattle = ok(battle, 0x20u) && ld8(battle + 0x15u);
    if (!inBattle) g_coins[0] = g_coins[1] = 0u;

    const bool inMenu = (menuState != 0u);
    const bool dark = g_view.wide > 1.0001f && (!pmcs::scan_ready.load(std::memory_order_relaxed) || walls_end()) &&
                      !inMenu && !inBattle;
    const float step = 0.1f * pmcs::ui_frame_scale();
    g_sides_fade = std::clamp(g_sides_fade + (dark ? step : -step), 0.0f, 1.0f);
    g_pub_dark_sides.store(g_sides_fade, std::memory_order_relaxed);

    return prevAspect;
}

void reset() {
    g_kept.clear();
    g_flat.clear();
    g_tv = 0u;
    g_one_picture = 0u;
    g_root = 0u;
    g_coins[0] = g_coins[1] = 0u;
    g_monitor_crop = 0u;
    g_sides_fade = 0.0f;
    g_pub_dark_sides.store(0.0f, std::memory_order_relaxed);
    drc_shapes::reset_cache();
}

float wide() { return g_pub_wide.load(std::memory_order_relaxed); }
float tall() { return g_pub_tall.load(std::memory_order_relaxed); }
bool active() {
    return g_pub_wide.load(std::memory_order_relaxed) > 1.0001f ||
           g_pub_tall.load(std::memory_order_relaxed) > 1.0001f;
}
bool drc_full_page() { return g_pub_full_page.load(std::memory_order_relaxed); }
float dark_sides() { return g_pub_dark_sides.load(std::memory_order_relaxed); }

bool map_touch(float u, float v, float& tx, float& ty, bool clampOutside) {
    return expand_math::map_touch(u, v, wide(), tall(), drc_full_page(), clampOutside, tx, ty);
}

void map_overlay_point(float gx, float gy,
                       float bx, float by, float bw, float bh,
                       float& sx, float& sy, float& scale,
                       OverlayAnchor anchor, bool pinTop) {
    expand_math::map_overlay_point(gx, gy, bx, by, bw, bh, wide(), tall(), drc_full_page(), sx, sy, scale, anchor, pinTop);
}

}  // namespace pmcs::expand

// ---- Guest hooks (called from patched code_*.c) ----

extern "C" void pmcs_expand_camera_region(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on() || !g_kept.empty() || !ok(c->r[3], 0x100u)) return;
    const uint32_t cam = c->r[3] - 0xE0u;
    if (!ok(cam, 0x190u)) return;
    if (ld32(cam + 0x160u) != c->r[31] || ld32(cam + 0x180u) != g_tv) return;
    const View v = expand_view_for_cam(cam);
    if (!v.on()) return;
    c->f[1].ps0 = c->f[1].ps1 = c->f[1].ps0 * v.up;
    c->f[2].ps0 = c->f[2].ps1 = c->f[2].ps0 * v.down;
    c->f[3].ps0 = c->f[3].ps1 = c->f[3].ps0 * v.wide;
    c->f[4].ps0 = c->f[4].ps1 = c->f[4].ps0 * v.wide;
}

extern "C" void pmcs_expand_title_cameras(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on() || !g_kept.empty()) return;
    const uint32_t pipeline = c->r[30];
    const uint32_t tv = ok(pipeline, 0x40u) ? ld32(pipeline + 0x34u) : 0u;
    if (!tv) return;
    g_tv = tv;
    apply_cameras(c, cameras_for(pipeline, tv));
}

extern "C" void pmcs_expand_one_picture_cameras(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on() || !g_kept.empty()) return;
    const uint32_t pipeline = c->r[29];
    if (!ok(pipeline, 0x70u) || ld32(pipeline + 0x60u) != 2u) return;
    std::vector<uint32_t> cams = cameras_for(pipeline, ld32(pipeline + 0x34u));
    const std::vector<uint32_t> pad = cameras_for(pipeline, ld32(pipeline + 0x38u));
    const bool fullPage = g_pub_full_page.load(std::memory_order_relaxed);
    std::copy_if(pad.begin(), pad.end(), std::back_inserter(cams), [&](uint32_t cam) {
        return !fullPage || std::strstr(cam_name(cam), "fade") != nullptr;
    });
    g_tv = g_one_picture = ld32(pipeline + 0x34u);
    apply_cameras(c, cams);
    for (uint32_t scene : g_flat) hide_corners(scene);
}

extern "C" void pmcs_expand_restore(Cpu* c) {
    pmcs::expand::restore_cameras(c);
}

extern "C" void pmcs_expand_sheet_place(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    widen_level_card(c->r[31]);
    shape_banner(c->r[31]);
    widen_belts(c->r[31]);
}

extern "C" void pmcs_expand_layout_place(Cpu* c) {
    using namespace pmcs::expand;
    const uint32_t layout = c->r[29];
    const uint32_t model = c->r[3];
    const uint32_t matrix = c->r[1] + 0x40u;
    const LayoutKind kind = layout_kind(layout);
    if (kind == LayoutKind::Shapes && g_view.on()) {
        pmcs::drc_shapes::fit(model, g_part, g_backdrop);
    }
    if (kind == LayoutKind::Parts && g_view.on() &&
        std::strstr(cstr(ok(layout, 0x10u) ? ld32(layout + 8u) : 0u), "/PanelLayoutDRC.")) {
        static const pmcs::drc_shapes::Drawing kCardsSheet[] = {
            {"PnlBg__MtBg", [](Scale p) {
                return pmcs::expand_math::wide_picture(pmcs::expand_math::extra_side(p), 43, p.x);
            }},
        };
        pmcs::drc_shapes::draw(model, 17, kCardsSheet, {g_part.x, 1.0f});
    }
    g_slide = float(ldf32(matrix + 0x0Cu));
    if (kind == LayoutKind::Page && g_view.on()) {
        place_page(matrix, layout, model);
    }
    if (g_view.on()) {
        if (kind == LayoutKind::Cursor) scale_rows(matrix, g_card);
        if (kind == LayoutKind::Whole && on_gamepad(model)) {
            scale_rows(matrix, g_part);
            stf32(matrix + 0x0Cu, pmcs::expand_math::across(g_part.x, g_slide, false));
        }
        if (is_flat_layout(layout)) {
            const bool moved = place_waiting_offscreen(matrix, std::strcmp(model_name(model), "BtnMenuDrc") ? 0.0f : -326.0f);
            g_root = moved ? 0u : ld32(model + 0x48u);
        }
    }
}

extern "C" void pmcs_expand_layout_part_place(Cpu* c) {
    using namespace pmcs::expand;
    const uint32_t matrix = c->r[1] + 0x10u;
    if (!g_view.on()) {
        Scale clamp{1.0f, 1.0f};
        if (std::hypot(ldf32(matrix + 0x00u), ldf32(matrix + 0x04u), ldf32(matrix + 0x08u)) < 0.01f)
            clamp.x = 0.0f;
        if (std::hypot(ldf32(matrix + 0x10u), ldf32(matrix + 0x14u), ldf32(matrix + 0x18u)) < 0.01f)
            clamp.y = 0.0f;
        if (clamp.x == 0.0f || clamp.y == 0.0f) scale_rows(matrix, clamp);
        return;
    }
    const uint32_t layout = c->r[29];
    const uint32_t node = c->r[30];
    const LayoutKind kind = layout_kind(layout);
    const uint32_t inner = ok(node, 0x10u) ? ld32(node + 0x0Cu) : 0u;
    const uint32_t partModel = ok(node, 0x14u) ? ld32(node + 0x10u) : 0u;
    const char* nm = cstr(ok(inner, 0xE8u) ? ld32(inner + 0xE0u) : 0u);

    if (kind == LayoutKind::TopBar && partModel) {
        static const pmcs::drc_shapes::Drawing kTabSheets[] = {
            {"Btn__MtStatus", tab_sheet<48, 176, 64, 15>},
            {"Btn__MtPanel", tab_sheet<48, 176, 64, 0>},
            {"Btn__MtItem", tab_sheet<48, 176, 64, 0>},
            {"Sdw__MtStatusSdw", tab_sheet<56, 196, 32, 0>},
            {"Sdw__MtPanelSdw", tab_sheet<56, 196, 32, 0>},
            {"Sdw__MtItemSdw", tab_sheet<56, 196, 32, 0>},
        };
        static const pmcs::drc_shapes::Quad kTabTouch[] = {
            {"a_Status", -175.0f, 175.0f, -1.0f, 1.0f},
            {"a_Panel", -175.0f, 175.0f, -1.0f, 1.0f},
            {"a_Item", -175.0f, 175.0f, -1.0f, 1.0f},
        };
        pmcs::drc_shapes::draw(partModel, 11, kTabSheets, {g_part.x, 1.0f});
        pmcs::drc_shapes::spread(partModel, kTabTouch, side_extra() / 3.0f);
    }

    if (!std::strcmp(nm, "l_Coin") && partModel) find_coins(layout, partModel);

    Point from{float(ldf32(matrix + 0x0Cu)), float(ldf32(matrix + 0x1Cu))};
    const bool isMonitor = !std::strcmp(nm, "l_TvMonitor");
    const bool placed = (kind == LayoutKind::Parts || kind == LayoutKind::TopBar);
    if (isMonitor) {
        from.y += kAboveButton * (placed ? g_part.y : 1.0f) - (kind == LayoutKind::Parts ? kGameAbove : kGameAboveInRoshambo);
    }
    if (placed) {
        Scale sc = part_scale(node);
        Point to = (kind == LayoutKind::TopBar)
            ? pmcs::expand_math::place_in_top_bar(sc, from)
            : (!std::strcmp(nm, "l_DeleteIcon") ? pmcs::expand_math::below_top_bar(sc, from)
                                                : pmcs::expand_math::place(sc, from));
        to.x = g_slide + pmcs::expand_math::across(g_part.x, from.x - g_slide, kind == LayoutKind::TopBar);
        if (!std::strcmp(nm, "l_PnlNumSpace")) {
            to.x -= std::min(kCornerRoom, side_extra()) * g_part.x;
        }
        if (isMonitor) {
            place_monitor(matrix, partModel, to, sc);
        } else {
            if (!std::strcmp(nm, "l_PnlSpace")) sc = pmcs::expand_math::table(sc, to);
            if (std::hypot(ldf32(matrix + 0x00u), ldf32(matrix + 0x04u), ldf32(matrix + 0x08u)) < 0.01f) {
                sc.x = 0.0f;
            }
            if (std::hypot(ldf32(matrix + 0x10u), ldf32(matrix + 0x14u), ldf32(matrix + 0x18u)) < 0.01f) {
                sc.y = 0.0f;
            }
            scale_rows(matrix, sc);
            stf32(matrix + 0x0Cu, to.x);
            stf32(matrix + 0x1Cu, to.y);
        }
    } else if (isMonitor) {
        place_monitor(matrix, partModel, from, {});
    }

    if (is_flat_layout(layout) && partModel) {
        if (g_root && ok(inner, 0x80u) && ld32(inner + 0x74u) == g_root) {
            place_waiting_offscreen(matrix);
        }
        stretch_battle_strip(partModel, matrix);
    }
}

extern "C" void pmcs_expand_cut_line_begin(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    const uint32_t line = c->r[31];
    const uint32_t size = ok(line, 0x30u) ? ld32(line + 0x28u) : 0u;
    if (!size || !ok(size, 0xC0u) || c->r[30] != g_one_picture || !g_one_picture) return;
    const float w = float(ldf32(size + 0xB0u));
    const float h = float(ldf32(size + 0xB4u));
    const float partH = h / g_view.up;
    const float midW = w / g_view.wide;
    gx2_set_viewport((w - midW) * 0.5f, (h - partH) * 0.5f, midW, partH, 0.0f, 1.0f);
}

extern "C" void pmcs_expand_cut_line_end(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    const uint32_t line = c->r[31];
    const uint32_t size = ok(line, 0x30u) ? ld32(line + 0x28u) : 0u;
    if (size && ok(size, 0xC0u) && c->r[30] == g_one_picture && g_one_picture) {
        gx2_set_viewport(0.0f, 0.0f, float(ldf32(size + 0xB0u)), float(ldf32(size + 0xB4u)), 0.0f, 1.0f);
    }
}

extern "C" void pmcs_expand_cut_sheet(unsigned part, float size) {
    using namespace pmcs::expand;
    stf32(part + 0x238u, size);
    if (!g_view.on()) return;
    const uint32_t cutout = ld32(kCutouts);
    if (ok(cutout, 0x60u) && (part == ld32(cutout + 0x50u) || part == ld32(cutout + 0x54u) || part == ld32(cutout + 0x58u))) {
        stf32(part + 0x234u, size * g_view.wide);
        stf32(part + 0x238u, size * g_view.up);
    }
}

extern "C" void pmcs_expand_card_scale(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    const uint32_t cardObj = c->r[31];
    if (!ok(cardObj, 0xF8u)) return;
    const uint32_t owner = ld32(cardObj);
    const uint32_t scene = ok(owner, 0x280u) ? ld32(owner + 0x26Cu) : 0u;
    const uint32_t actor = ld32(cardObj + 0xECu);
    if (!ok(scene, 0x30u) || !std::strstr(cstr(scene + 0x14u), "_drc") || !ok(actor, 0x90u)) return;
    const uint32_t scale = ld32(actor + 0x84u);
    if (!ok(scale, 0x30u)) return;
    stf32(scale + 0x20u, ldf32(scale + 0x20u) * g_card.x);
    stf32(scale + 0x24u, ldf32(scale + 0x24u) * g_card.y);
    st8(ld32(scale + 0x10u), 1u);
}

extern "C" void pmcs_expand_actor_scale(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    const uint32_t models = c->r[27] + 0x38u;
    if (!ok(models, 0x200u)) return;
    for (uint32_t i = 0; i < 10; ++i) {
        const uint32_t model = ld32(models + 0x28u * i);
        const uint32_t scene = ok(model, 0x10u) ? ld32(model + 8u) : 0u;
        if (!ok(scene, 0x30u) || !std::strstr(cstr(scene + 0x14u), "_drc_2d")) continue;
        c->f[22].ps0 = c->f[22].ps1 = c->f[22].ps0 * g_part.x;
        c->f[23].ps0 = c->f[23].ps1 = c->f[23].ps0 * g_part.y;
        return;
    }
}

extern "C" int pmcs_expand_row_cards(void) {
    return pmcs::expand::g_row_cards;
}

extern "C" int pmcs_expand_enemies(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return 0;
    constexpr float kLeast = 0.17f;
    const float width = float(c->f[7].ps0);
    const float height = float(c->f[8].ps0);
    g_monitor_crop = c->r[30];
    const uint32_t part = guest_call(c, PMCS_ADDR_PART_OF, {c->r[29] + 0x288u, kEnemyMonitorName, 0u});
    const Scale sh = monitor_shape(monitor_size(part));
    const float share = std::clamp(std::max(width / sh.x, height / sh.y), kLeast, 1.0f);
    const float x = float(ldf32(c->r[1] + 100u)) / (2.0f * pmcs::expand_math::kHalfWidth);
    const float y = float(ldf32(c->r[1] + 104u)) / (2.0f * pmcs::expand_math::kHalfHeight);
    write_crop(c->r[30],
               {0.5f + x / g_view.wide, 0.5f + y / g_view.up},
               {share * sh.x / g_view.wide, share * sh.y / g_view.up});
    return 1;
}

extern "C" void pmcs_expand_pose(Cpu* c) {
    using namespace pmcs::expand;
    if (!g_view.on()) return;
    place_coins(c->r[31]);
}

extern "C" void pmcs_expand_status_floor(Cpu* c) {
    using namespace pmcs::expand;
    const float v = float(ldf32(kStatusFloor)) - height_extra();
    c->f[27].ps0 = c->f[27].ps1 = v;
}

extern "C" int pmcs_expand_status_rows(int base) {
    using namespace pmcs::expand;
    return base - 6 - int(height_extra() / kStatusRow);
}

extern "C" int pmcs_expand_item_rows(unsigned page) {
    using namespace pmcs::expand;
    const int count = ok(page, kItemCount + 4u) ? int(ld32(page + kItemCount)) : 0;
    return std::max(0, (count + 1) / 2 - 5 - int(height_extra() / kItemRow));
}
