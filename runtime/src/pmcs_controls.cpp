#include "runtime.h"
#include "input.h"
#include "gfx/renderer.h"
#include "overlay/hostui.h"
#include "pmcs_controls.h"
#include "pmcs_cutout_assist.h"
#include "pmcs_menu_pad.h"
#include "pmcs_state.h"
#include "pmcs_pacing.h"
#include <atomic>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

namespace pmcs {
static std::atomic<int> selected{-1};
static std::atomic<int> battlePromptsPref{-1};
static std::atomic<int> battleDialoguePref{-1};
static std::atomic<int> cutoutAssistPref{-1};
static std::atomic<uint32_t> g_battle_epoch{1};
int menu_key() {
    int current = selected.load();
    if (current >= 0) return current;
    std::string value;
    const int initial = hostui::get("pmcsMenuDoubleTap",value) && value.size()==1 &&
        value[0]>='0' && value[0]<='4' ? value[0]-'0' : 0;
    selected.compare_exchange_strong(current,initial);
    return selected.load();
}
void set_menu_key(int key) {
    if (key<0 || key>4) return;
    selected.store(key);
    hostui::set("pmcsMenuDoubleTap",std::to_string(key));
}
static bool load_bool_pref(std::atomic<int>& cache, const char* key, bool def) {
    int cur = cache.load(std::memory_order_relaxed);
    if (cur >= 0) return cur != 0;
    std::string value;
    bool on = def;
    if (hostui::get(key, value)) {
        if (value == "0" || value == "false") on = false;
        else if (value == "1" || value == "true") on = true;
    }
    cache.compare_exchange_strong(cur, on ? 1 : 0);
    return cache.load(std::memory_order_relaxed) != 0;
}
bool battle_prompts_enabled() {
    return load_bool_pref(battlePromptsPref, "pmcsBattlePrompts", true);
}
void set_battle_prompts_enabled(bool enabled) {
    battlePromptsPref.store(enabled ? 1 : 0, std::memory_order_relaxed);
    hostui::set("pmcsBattlePrompts", enabled ? "1" : "0");
}
bool battle_dialogue_enabled() {
    return load_bool_pref(battleDialoguePref, "pmcsBattleDialogue", true);
}
void set_battle_dialogue_enabled(bool enabled) {
    battleDialoguePref.store(enabled ? 1 : 0, std::memory_order_relaxed);
    hostui::set("pmcsBattleDialogue", enabled ? "1" : "0");
}
bool cutout_assist_enabled() {
    return load_bool_pref(cutoutAssistPref, "pmcsCutoutAssist", true);
}
void set_cutout_assist_enabled(bool enabled) {
    cutoutAssistPref.store(enabled ? 1 : 0, std::memory_order_relaxed);
    hostui::set("pmcsCutoutAssist", enabled ? "1" : "0");
}
}

namespace {
std::mutex g_battle_mu;
uint64_t g_battle_until = 0;
pmcs::BattleHudState g_battle_state{};

struct BattleTalk {
    uint32_t win = 0;
    uint64_t until = 0;
    std::string text;
};
BattleTalk g_battle_talk{};

void append_utf8(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(char(cp));
    } else if (cp < 0x800u) {
        out.push_back(char(0xC0u | (cp >> 6)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(char(0xE0u | (cp >> 12)));
        out.push_back(char(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(char(0xF0u | (cp >> 18)));
        out.push_back(char(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(char(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    }
}

std::string trim_talk(std::string s) {
    auto is_ws = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && is_ws(s.front())) s.erase(s.begin());
    while (!s.empty() && is_ws(s.back())) s.pop_back();
    return s;
}

std::string decode_talk_window(uint32_t win) {
    const uint32_t base = win + 0x0102u;
    const uint16_t cursor = ld16(win + 0x1904u);
    constexpr uint32_t kMaxUnits = 1536u;

    struct Page {
        uint32_t startUnit;
        uint32_t endUnit;
        std::string text;
    };
    std::vector<Page> pages;
    pages.push_back({0, 0, {}});

    for (uint32_t i = 0; i < kMaxUnits;) {
        const uint16_t u = ld16(base + i * 2u);
        if (u == 0u) {
            pages.back().endUnit = i;
            break;
        }
        if (u == 0x000Au) {
            pages.back().text.push_back('\n');
            ++i;
            continue;
        }
        if (u == 0x000Eu) {
            if (i + 4u > kMaxUnits) break;
            const uint16_t group = ld16(base + (i + 1u) * 2u);
            const uint16_t type = ld16(base + (i + 2u) * 2u);
            const uint16_t byteLen = ld16(base + (i + 3u) * 2u);
            uint32_t skip = 4u + ((uint32_t(byteLen) + 1u) / 2u);
            if (group == 0u && type == 0u && i + 4u < kMaxUnits) {
                const uint16_t extraBytes = ld16(base + (i + 4u) * 2u);
                const uint32_t totalSkip = skip + ((uint32_t(extraBytes) + 1u) / 2u);
                if (i + totalSkip <= kMaxUnits) skip = totalSkip;
            }
            if (group == 1u && type == 1u) {
                pages.back().endUnit = i;
                pages.push_back({i + skip, 0, {}});
            } else if (group == 0u && type == 4u) {
                if (!pages.back().text.empty() && pages.back().text.back() != '\n')
                    pages.back().text.push_back('\n');
            }
            i += std::max<uint32_t>(skip, 4u);
            continue;
        }
        if (u == 0x000Fu) {
            i += 3u;
            continue;
        }
        if (u >= 0xD800u && u <= 0xDBFFu && i + 1u < kMaxUnits) {
            const uint16_t lo = ld16(base + (i + 1u) * 2u);
            if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                const uint32_t cp = 0x10000u + (((uint32_t(u) - 0xD800u) << 10) | (uint32_t(lo) - 0xDC00u));
                append_utf8(pages.back().text, cp);
                i += 2u;
                continue;
            }
        }
        if (u >= 0x0020u && (u < 0xD800u || u > 0xDFFFu)) {
            append_utf8(pages.back().text, u);
        }
        ++i;
    }
    if (pages.back().endUnit == 0 && !pages.back().text.empty())
        pages.back().endUnit = kMaxUnits;

    const Page* chosen = nullptr;
    for (const auto& p : pages) {
        if (cursor >= p.startUnit && cursor <= p.endUnit && !trim_talk(p.text).empty()) {
            chosen = &p;
            break;
        }
    }
    if (!chosen) {
        for (const auto& p : pages) {
            if (!trim_talk(p.text).empty()) {
                chosen = &p;
                break;
            }
        }
    }
    return chosen ? trim_talk(chosen->text) : std::string{};
}
}

static bool layout_part_visible(uint32_t layout, const char* targetName) {
    auto ptr_ok = [](uint32_t p, uint32_t sz) {
        return p >= mem::kMem2Start && p <= mem::kMem2End - sz && !(p & 3u);
    };
    if (!ptr_ok(layout, 0x44u)) return false;
    const uint32_t sentinel = ld32(layout + 0x40u);
    if (!ptr_ok(sentinel, 0x18u)) return false;
    uint32_t node = ld32(sentinel + 0x00u);
    const size_t targetLen = std::strlen(targetName);
    for (int iter = 0; iter < 256 && node != sentinel; ++iter) {
        if (!ptr_ok(node, 0x18u)) return false;
        const uint32_t keyObj = ld32(node + 0x0Cu);
        if (ptr_ok(keyObj, 0xE4u)) {
            const uint32_t namePtr = ld32(keyObj + 0xE0u);
            if (namePtr >= 0x0E000000u && namePtr < mem::kMem2End - 32u) {
                bool match = true;
                for (size_t i = 0; i <= targetLen; ++i) {
                    if (ld8(namePtr + uint32_t(i)) != uint8_t(targetName[i])) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    const uint32_t part = ld32(node + 0x10u);
                    if (!ptr_ok(part, 0x8Cu)) return false;
                    const uint8_t b84 = ld8(part + 0x84u);
                    if ((b84 & 0x7Cu) == 0u) return true;
                    return ((ld32(part + 0x88u) >> 26) & 1u) != 0u;
                }
            }
        }
        if (ld8(node + 0x15u) != 0u) break;
        const uint32_t right = ld32(node + 0x08u);
        if (ptr_ok(right, 0x18u) && ld8(right + 0x15u) == 0u) {
            node = right;
            for (int d = 0; d < 64; ++d) {
                const uint32_t left = ld32(node + 0x00u);
                if (!ptr_ok(left, 0x18u) || ld8(left + 0x15u) != 0u) break;
                node = left;
            }
        } else {
            uint32_t parent = ld32(node + 0x04u);
            for (int u = 0; u < 64 && ptr_ok(parent, 0x18u) && ld8(parent + 0x15u) == 0u; ++u) {
                if (node != ld32(parent + 0x08u)) break;
                node = parent;
                parent = ld32(parent + 0x04u);
            }
            node = parent;
        }
    }
    return false;
}

extern "C" void pmcs_battle_phase_tick(unsigned ctrl, int phase) {
    const uint32_t mgr = ld32(0x100B5F44u);
    if (!ctrl || !mgr || phase < 1 || phase > 4) return;
    pmcs::BattleHudState st{};
    st.phase = static_cast<pmcs::BattlePhase>(phase);
    st.substate = ld32(ctrl + 0x2C2Cu);
    st.selectedCount = ld32(ctrl + 0x2C24u);
    st.flags = ld32(mgr + 0x1F34u);
    const bool rawOpp = (ld8(mgr + 0x1F44u) != 0) || (ld8(mgr + 0x1F45u) != 0);
    const bool modalOpen = ld8(mgr + 0x08DBu) != 0;
    const bool inputLocked = ld8(mgr + 0x08D8u) != 0;
    const bool opponentsOpen = rawOpp && modalOpen;
    const bool cardScreenHidden = rawOpp && !modalOpen;
    st.opponentsOpen = opponentsOpen;
    st.detailsOpen = ld8(mgr + 0x06D4u) != 0;
    st.handBusy = (phase == 1 || phase == 2) && (ld8(mgr + 0x0668u + 0x271u) != 0);
    if ((phase == 1 || phase == 2) && st.selectedCount == 0u && (st.flags & 0x4000u) == 0u) {
        st.slotVisible = layout_part_visible(mgr + 0x0288u, "l_BtnSlot");
    }
    if (phase == 1 || phase == 2) {
        const uint32_t hand = mgr + 0x0668u;
        const uint32_t begin = ld32(hand + 0x04u);
        const uint32_t end = ld32(hand + 0x08u);
        const int32_t focusIdx = static_cast<int32_t>(ld32(hand + 0x5Cu));
        if (begin && end > begin && focusIdx >= 0 && static_cast<uint32_t>(focusIdx) < (end - begin) / 4u) {
            const uint32_t cardObj = ld32(begin + static_cast<uint32_t>(focusIdx) * 4u);
            const uint32_t layout = cardObj ? ld32(cardObj + 0xECu) : 0u;
            const uint32_t xform = layout ? ld32(layout + 0x80u) : 0u;
            if (xform) {
                const float lx = ldf32(xform + 0x20u);
                const float ly = ldf32(xform + 0x24u);
                if (std::isfinite(lx) && std::isfinite(ly) && std::fabs(lx) <= 640.0f && std::fabs(ly) <= 360.0f) {
                    st.focusCardValid = true;
                    st.focusCardX = 640.0f + lx;
                    st.focusCardY = 360.0f - ly;
                }
            }
        }
    }
    st.active = !inputLocked && !cardScreenHidden;
    const uint64_t until = st.active ? (render::frame_count() + pmcs::frames_from_30hz(3)) : 0u;
    std::lock_guard<std::mutex> lk(g_battle_mu);
    g_battle_state = st;
    g_battle_until = until;
}

extern "C" void pmcs_battle_talk_tick(unsigned win) {
    if (!win) return;
    const uint32_t anim = ld32(win + 0x190Cu);
    const uint32_t st = ld32(win + 0x1910u);
    if (st == 0u || anim == 0u || anim >= 6u) {
        std::lock_guard<std::mutex> lk(g_battle_mu);
        if (g_battle_talk.win == win) {
            g_battle_talk = {};
        }
        return;
    }
    std::string decoded = decode_talk_window(win);
    if (decoded.empty()) return;
    const uint64_t until = render::frame_count() + pmcs::frames_from_30hz(4);
    std::lock_guard<std::mutex> lk(g_battle_mu);
    g_battle_talk.win = win;
    g_battle_talk.until = until;
    g_battle_talk.text = std::move(decoded);
}

void pmcs::on_battle_start() {
    g_battle_epoch.fetch_add(1u, std::memory_order_relaxed);
}

uint32_t pmcs::battle_epoch() {
    return g_battle_epoch.load(std::memory_order_relaxed);
}

bool pmcs::battle_hud_state(BattleHudState& out) {
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_battle_mu);
    if (!frame || frame > g_battle_until || !g_battle_state.active) return false;
    out = g_battle_state;
    return true;
}

bool pmcs::battle_dialogue(std::string& out) {
    if (!battle_dialogue_enabled()) return false;
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_battle_mu);
    if (!frame || frame > g_battle_until || !g_battle_state.active) return false;
    if (g_battle_state.substate != 2u || g_battle_state.opponentsOpen || g_battle_state.detailsOpen) return false;
    if (frame > g_battle_talk.until || g_battle_talk.text.empty()) return false;
    out = g_battle_talk.text;
    return true;
}

// TraceMain is the guest's interactive scissors state. Expire the
// input when the guest stops ticking it, including on scene changes.
static std::atomic<uint64_t> traceUntil{}, menuUntil{};
static std::atomic<uint32_t> scissors{};
static std::atomic<uint32_t> traceState{};
static std::atomic<float> traceStickX{0.0f}, traceStickY{0.0f};
static pmcs::cutout_assist::LaneGuide g_cutout_guide;
static std::atomic<uint32_t> g_help_page{0};
static bool mem2_ok(uint32_t p, uint32_t size = 0x400u) {
    return p >= mem::kMem2Start && p <= mem::kMem2End - size && !(p & 3u);
}
static uint32_t mem2_follow(uint32_t p) { return mem2_ok(p, 4u) ? ld32(p) : 0u; }
static pmcs::cutout_assist::Point cutout_piece_end(uint32_t piece, bool from) {
    const uint32_t at = piece + (from ? 44u : 52u);
    return {float(ldf32(at)), float(ldf32(at + 4u))};
}
// Adapted from SomeComputerGuy/paintsplash game_state::cut_line() (MPL-2.0).
static pmcs::cutout_assist::Line read_cutout_line(bool back, float sx, float sy) {
    constexpr uint32_t kCutouts = 0x100B5F20u;
    constexpr uint32_t kCutting = 4u, kCutWaits = 2u, kCutRuns = 3u;
    constexpr uint32_t kCourses = 40u, kCourse = 84u, kPieceState = 28u, kPieceDone = 2u;
    constexpr float kTurns = 42.0f, kStartsHere = 8.0f;
    const uint32_t scene = ld32(kCutouts);
    const uint32_t steps = mem2_ok(scene, 0x30u) ? ld32(scene + 4u) : 0u;
    const uint32_t step = (mem2_ok(steps, 0x60u) && ld32(steps + 0x4Cu) == kCutting)
        ? ld32(steps + 4u + 4u * kCutting) : 0u;
    if (!mem2_ok(step, 0xC50u)) return {};
    const uint32_t st = ld32(step + 0x0Cu);
    if (st != kCutWaits && st != kCutRuns) return {};

    uint32_t course = mem2_follow(mem2_follow(step) + kCourse);
    if (!mem2_ok(course, 0x48u)) {
        course = 0u;
        uint32_t cand = mem2_follow(mem2_follow(mem2_follow(scene + kCourses)));
        for (int n = 0; mem2_ok(cand, 0x48u) && n < 32; cand = ld32(cand + 4u), ++n) {
            const uint32_t first = mem2_follow(ld32(cand + 0x1Cu));
            if (!ld8(cand + 0x0Cu) || !mem2_ok(first, 0x40u)) continue;
            const auto p0 = cutout_piece_end(first, true);
            if (std::hypot(p0.x - sx, p0.y - sy) < kStartsHere) {
                course = cand;
                break;
            }
        }
    }
    if (!course) return {};
    const uint32_t first = mem2_follow(ld32(course + 0x1Cu));
    const uint32_t last = mem2_follow(ld32(course + 0x20u));
    if (!mem2_ok(first, 0x40u) || !mem2_ok(last, 0x40u)) return {};
    uint32_t piece = ld32(course + 0x38u);
    bool turned = piece && ld32(course + 0x3Cu);
    if (!piece) piece = first;

    pmcs::cutout_assist::Line line;
    line.reserve(16);
    line.push_back({sx, sy});
    if (back) {
        const auto start = cutout_piece_end(first, true);
        const auto end = cutout_piece_end(last, false);
        if (std::fabs(start.x - end.x) > 0.5f || std::fabs(start.y - end.y) > 0.5f) return {};
        if (piece != (turned ? last : first)) return {};
        if (std::hypot(sx - start.x, sy - start.y) > kTurns) return {};
        line.push_back(start);
        turned = !turned;
        piece = turned ? last : first;
    }
    for (int n = 0; mem2_ok(piece, 0x40u) && n < 256; ++n) {
        if (ld32(piece + kPieceState) >= kPieceDone && line.size() > 1) break;
        line.push_back(cutout_piece_end(piece, turned));
        piece = ld32(piece + (turned ? 0u : 4u));
    }
    return line;
}
static uint32_t pack(float x,float y) {
    return 0x80000000u | (uint32_t(y)<<12) | uint32_t(x);
}
extern "C" void pmcs_trace_tick(unsigned self) {
    // TraceMain state 2 waits for contact, 3 traces the polygon.
    // 02312D3C and 023131EC store the current point in DRC pixels.
    const auto state=ld32(self+12);
    if (state!=2 && state!=3) {
        traceUntil.store(0);
        scissors.store(0);
        traceState.store(0);
        traceStickX.store(0.0f, std::memory_order_relaxed);
        traceStickY.store(0.0f, std::memory_order_relaxed);
        return;
    }
    traceState.store(state, std::memory_order_relaxed);
    const float x=ldf32(self+0xc2c), y=ldf32(self+0xc30);
    if (x>=0 && x<=1280 && y>=0 && y<=720)
        scissors.store(pack(std::min(x,1279.f),std::min(y,719.f)));
    const auto frame=render::frame_count();
    const auto hold=pmcs::frames_from_30hz(3);
    if (traceUntil.exchange(frame+hold)<frame) TRACE("[pmcs] scissors active at %.1f %.1f",x,y);
}

bool pmcs::cutout_hud_state(CutoutHudState& out) {
    out = {};
    const uint64_t frame = render::frame_count();
    const uint32_t st = traceState.load(std::memory_order_relaxed);
    const uint32_t pt = scissors.load(std::memory_order_relaxed);
    if (!frame || frame > traceUntil.load(std::memory_order_relaxed) || (st != 2u && st != 3u) || !pt)
        return false;
    out.active = true;
    out.tracing = (st == 3u);
    out.scissorsX = float(pt & 4095u);
    out.scissorsY = float((pt >> 12) & 4095u);
    out.stickX = traceStickX.load(std::memory_order_relaxed);
    out.stickY = traceStickY.load(std::memory_order_relaxed);
    return true;
}

static std::atomic<uint64_t> menuSession{}, worldReady{}, worldPress{};
static std::atomic<bool> worldMenu{};

// A field update can still run while a scripted actor or a talk window
// owns input. Match TalkMgr's idle states and reject secondary talks too.
// Layout and input masks from Project-Lumen-Etherion v1.5.0 (MPL-2.0).
static bool dialogue_idle() {
    const auto mgr = ld32(0x100b5f7c);
    if (!mem2_ok(mgr, 0x1c) || ld32(mgr + 0x10) != mgr + 0x10) return false;
    const auto handle = ld32(mgr + 0x18);
    if (!mem2_ok(handle, 8)) return false;
    const auto window = ld32(handle + 4);
    if (!mem2_ok(window, 0x1914)) return false;
    // Native BusyTalk (USA 025EC190, EUR 025EC26C) only tests the state.
    // The byte at +0x1930 can stay set after the window closes, even in saves.
    const auto state = ld32(window + 0x1910);
    return state == 0 || state == 14;
}

static bool can_open_menu(bool world) {
    const auto menu = ld32(0x100b5f6c);
    if (!mem2_ok(menu, 0x25) || !dialogue_idle() || pmcs::help_visible() ||
        traceUntil.load() >= render::frame_count()) return false;
    const auto state = ld32(menu);
    if (state && !(world && state == 4 && ld8(menu + 0x24))) return false;
    if (world) return true;
    const auto mgr = ld32(0x100b5ef0);
    if (!mem2_ok(mgr, 16)) return false;
    const auto entry = mem2_follow(ld32(mgr + 12));
    if (!mem2_ok(entry, 8)) return false;
    const auto actor = ld32(entry + 4);
    return mem2_ok(actor, 0xcd6) && (ld32(actor + 0x520) & 1) &&
           !(ld32(actor + 0x97c) & 0x626) && !(ld32(actor + 0xc58) & 4) &&
           !ld16(actor + 0xcd4) && !ld16(actor + 0xcc4);
}

// Only the interactive world-map state polls the menu button at 0265D934.
// Join its normal success branch, which pauses movement and owns menu exit.
extern "C" void pmcs_world_request(Cpu* c, unsigned) {
    const auto frame=render::frame_count();
    worldReady.store(frame+pmcs::frames_from_30hz(2));
    const auto until=worldPress.exchange(0);
    if (until && frame<=until && can_open_menu(true)) c->r[3]=1;
    else if (c->r[3] && !dialogue_idle()) c->r[3]=0;
}
extern "C" void pmcs_world_open(Cpu*, unsigned) {
    worldReady.store(0);
    worldMenu.store(true);
    menuSession.store(render::frame_count()+pmcs::frames_from_30hz(90));
    LOG("[Plus] Weltkarte | Menue angefordert");
}

namespace {
std::atomic<uint64_t> helpUntil{};
std::mutex g_pause_mu;
uint64_t g_pause_until = 0;
pmcs::PauseHudState g_pause_state{};
std::atomic<uint32_t> g_pause_presses{0};
std::atomic<uint32_t> g_pause_dir{0};
std::atomic<uint8_t> g_pause_tab{0};
std::atomic<bool> g_pause_modal{false};
std::atomic<int> g_items_slot{0};
std::atomic<uint8_t> g_items_last_subtab{0xFFu};

std::mutex g_card_shop_mu;
uint64_t g_card_shop_until = 0;
pmcs::CardShopHudState g_card_shop_state{};
std::atomic<uint32_t> g_card_shop_presses{0};

void clear_card_shop_state() {
    g_card_shop_presses.store(0u, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(g_card_shop_mu);
    g_card_shop_until = 0u;
    g_card_shop_state = {};
}

std::mutex g_paperyze_mu;
uint64_t g_paperyze_until = 0;
pmcs::PaperyzeHudState g_paperyze_state{};
std::atomic<uint32_t> g_paperyze_presses{0};

uint64_t g_battle_spin_until = 0;
pmcs::BattleSpinHudState g_battle_spin_state{};

void clear_paperyze_state() {
    g_paperyze_presses.store(0u, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(g_paperyze_mu);
    g_paperyze_until = 0u;
    g_paperyze_state = {};
}

bool pause_try_switch_tab(int curTab, uint32_t keys, bool allow) {
    if (!allow) return false;
    int dir = 0;
    if (keys & (input::kL | input::kZL)) dir = -1;
    else if (keys & (input::kR | input::kZR)) dir = 1;
    if (!dir) return false;
    const uint32_t menu = ld32(0x100B5F6Cu);
    const uint32_t tabBar = menu ? ld32(menu + 0x18u) : 0u;
    if (!tabBar) return false;
    const uint32_t disabled = ld32(tabBar + 0xE0u);
    for (int step = 1; step <= 3; ++step) {
        const int next = (curTab + dir * step + 4) & 3;
        if (!(disabled & (1u << next))) {
            st32(tabBar + 0xDCu, ld32(tabBar + 0xDCu) | (1u << next));
            return true;
        }
    }
    return false;
}

uint32_t pause_consume_dir_step(uint64_t frame, uint32_t allowedMask) {
    static thread_local uint32_t prevDir = 0;
    static thread_local uint64_t nextRepeat = 0;
    static thread_local unsigned epoch = 0;
    if (epoch != pmcs::state::generation) {
        epoch = pmcs::state::generation;
        prevDir = 0;
        nextRepeat = 0;
    }
    const uint32_t dir = g_pause_dir.load(std::memory_order_relaxed) & allowedMask;
    if (!dir) {
        prevDir = 0;
        nextRepeat = 0;
        return 0;
    }
    if (dir != prevDir || frame >= nextRepeat) {
        const bool repeated = (dir == prevDir);
        prevDir = dir;
        nextRepeat = frame + pmcs::frames_from_30hz(repeated ? 5 : 14);
        return dir;
    }
    return 0;
}

void publish_pause_state(const pmcs::PauseHudState& st, uint64_t frame) {
    const uint64_t until = st.active ? (frame + pmcs::frames_from_30hz(3)) : 0u;
    std::lock_guard<std::mutex> lk(g_pause_mu);
    g_pause_state = st;
    g_pause_until = until;
}

void clear_pause_state() {
    g_pause_presses.store(0u, std::memory_order_relaxed);
    g_pause_dir.store(0u, std::memory_order_relaxed);
    g_pause_tab.store(uint8_t(pmcs::PauseTab::None), std::memory_order_relaxed);
    g_pause_modal.store(false, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lk(g_pause_mu);
    g_pause_until = 0u;
    g_pause_state = {};
}
}

bool pmcs::pause_hud_state(PauseHudState& out) {
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_pause_mu);
    if (!frame || frame > g_pause_until || !g_pause_state.active) return false;
    out = g_pause_state;
    return true;
}

bool pmcs::card_shop_hud_state(CardShopHudState& out) {
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_card_shop_mu);
    if (!frame || frame > g_card_shop_until || !g_card_shop_state.active) return false;
    out = g_card_shop_state;
    return true;
}

bool pmcs::paperyze_hud_state(PaperyzeHudState& out) {
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_paperyze_mu);
    if (!frame || frame > g_paperyze_until || !g_paperyze_state.active) return false;
    out = g_paperyze_state;
    return true;
}

void pmcs::battle_spin_tick(unsigned slot) {
    if (!mem2_ok(slot, 0x1040u)) return;
    const bool running = (ld32(slot + 0x0254u) == 2u);
    const uint32_t state = ld32(slot + 0x1008u);
    const uint32_t step = ld32(slot + 0x1018u);
    const uint32_t btnDisabled = ld32(slot + 0x0350u);
    const bool waitingSlow = (ld8(slot + 0x101Cu) != 0u);
    const bool frontReady = (step == 0u) && ((btnDisabled & 0x0001u) == 0u);
    const bool slowReady = (step == 1u) && !waitingSlow && ((btnDisabled & 0x0002u) == 0u);

    BattleSpinHudState st{};
    st.active = running;
    st.canPressR = running && (state == 10u) && (frontReady || slowReady);
    const uint64_t until = st.canPressR ? (render::frame_count() + pmcs::frames_from_30hz(3)) : 0u;
    std::lock_guard<std::mutex> lk(g_battle_mu);
    g_battle_spin_state = st;
    g_battle_spin_until = until;
}

bool pmcs::battle_spin_hud_state(BattleSpinHudState& out) {
    const uint64_t frame = render::frame_count();
    std::lock_guard<std::mutex> lk(g_battle_mu);
    if (!frame || frame > g_battle_spin_until || !g_battle_spin_state.active || !g_battle_spin_state.canPressR) return false;
    out = g_battle_spin_state;
    return true;
}

extern "C" void pmcs_paperyze_write_anim_names(unsigned dst, int mode) {
    static constexpr const char kPart[] = "l_BtnPnlName";
    const char* anim = (mode == 1) ? "TabToDecide" : "HeadToDecide";
    for (uint32_t i = 0; i < sizeof(kPart); ++i) st8(dst + i, uint8_t(kPart[i]));
    uint32_t j = 0;
    do {
        st8(dst + 0x10u + j, uint8_t(anim[j]));
    } while (anim[j++] != '\0');
}

extern "C" int pmcs_paperyze_tick(unsigned panel) {
    if (!mem2_ok(panel, 0x440u)) {
        clear_paperyze_state();
        return 0;
    }
    const uint32_t state = ld32(panel);
    if (state != 2u) {
        clear_paperyze_state();
        return 0;
    }
    const uint64_t frame = render::frame_count();
    if (!frame) return 0;
    const bool detailsOpen = (ld8(panel + 0x430u) != 0u);
    const uint32_t dis = ld32(panel + 0x3B0u);
    const bool canCancel = !detailsOpen && ((dis & 0x02u) == 0u);
    const bool canDetails = (dis & 0x04u) == 0u;

    int toggleAnim = 0;
    const uint32_t keys = g_paperyze_presses.exchange(0u, std::memory_order_relaxed);
    if ((keys & input::kX) && canDetails) {
        st32(panel + 0x3ACu, ld32(panel + 0x3ACu) | 0x04u);
        st32(panel + 0x3B4u, ld32(panel + 0x3B4u) ^ 0x04u);
        toggleAnim = detailsOpen ? 2 : 1;
    }

    pmcs::PaperyzeHudState st{};
    st.active = true;
    st.detailsOpen = detailsOpen;
    st.canCancel = canCancel;
    st.canDetails = canDetails;

    if (!detailsOpen) {
        const uint32_t hand = panel + 0x18u;
        const uint32_t accepted = ld32(hand + 0x138u);
        const bool handLocked = (ld8(hand + 0x273u) != 0u);
        if (!handLocked && accepted == 0xFFFFFFFFu) {
            const uint32_t begin = ld32(hand + 0x04u);
            const uint32_t end = ld32(hand + 0x08u);
            const uint32_t count = (begin && end > begin) ? (end - begin) / 4u : 0u;
            const int32_t focusIdx = static_cast<int32_t>(ld32(hand + 0x5Cu));
            if (mem2_ok(begin, 4u) && focusIdx >= 0 && static_cast<uint32_t>(focusIdx) < count) {
                const uint32_t focusCard = ld32(begin + static_cast<uint32_t>(focusIdx) * 4u);
                const uint32_t layout = mem2_ok(focusCard, 0xF0u) ? ld32(focusCard + 0xECu) : 0u;
                const uint32_t xform = mem2_ok(layout, 0x84u) ? ld32(layout + 0x80u) : 0u;
                if (mem2_ok(xform, 0x28u)) {
                    const float lx = ldf32(xform + 0x20u);
                    const float ly = ldf32(xform + 0x24u);
                    if (std::isfinite(lx) && std::isfinite(ly) &&
                        std::fabs(lx) <= 640.0f && std::fabs(ly) <= 360.0f) {
                        st.hasFocusCard = true;
                        st.focusCardX = 640.0f + lx;
                        st.focusCardY = 360.0f - ly;
                    }
                }
            }
        }
    }

    const uint64_t until = frame + pmcs::frames_from_30hz(3);
    std::lock_guard<std::mutex> lk(g_paperyze_mu);
    g_paperyze_state = st;
    g_paperyze_until = until;
    return toggleAnim;
}

extern "C" void pmcs_card_shop_tick(unsigned shop) {
    if (!shop) {
        clear_card_shop_state();
        return;
    }
    const uint64_t frame = render::frame_count();
    const uint32_t state = ld32(shop + 0x38u);
    if (state == 5u) {
        // Card Shop Buy interactive state
        const uint32_t buyLyt = ld32(shop + 0x50u);
        const uint32_t buyBtnLyt = ld32(shop + 0xA8u);
        const bool detailsOpen = (ld8(shop + 0x16Cu) != 0u);
        const uint32_t dis = buyLyt ? ld32(buyLyt + 0xE0u) : 0xFFFFFFFFu;
        const uint32_t buyBtnDis = buyBtnLyt ? ld32(buyBtnLyt + 0xE0u) : 0xFFFFFFFFu;
        const bool canCancel = !detailsOpen && !(dis & 0x01u);
        const bool canMyCards = !detailsOpen && !(dis & 0x02u);
        const bool canDetails = !(dis & 0x04u);
        const bool canBuy = !detailsOpen && !(buyBtnDis & 0x01u);

        const uint32_t keys = g_card_shop_presses.exchange(0u, std::memory_order_relaxed);
        if ((keys & input::kY) && canMyCards && buyLyt) {
            st32(buyLyt + 0xDCu, ld32(buyLyt + 0xDCu) | 0x02u);
        } else if ((keys & input::kX) && canDetails && buyLyt) {
            st32(buyLyt + 0xDCu, ld32(buyLyt + 0xDCu) | 0x04u);
        }

        pmcs::CardShopHudState st{};
        st.active = true;
        st.mode = pmcs::CardShopMode::Buy;
        st.detailsOpen = detailsOpen;
        st.canCancel = canCancel;
        st.canSecondary = canMyCards;
        st.canDetails = canDetails;
        st.canConfirm = canBuy;
        const float bx = ldf32(shop + 0xBCu);
        const float by = ldf32(shop + 0xD4u);
        if (std::isfinite(bx) && std::isfinite(by) &&
            std::fabs(bx) <= 640.0f && std::fabs(by) <= 360.0f &&
            (std::fabs(bx) > 1.0f || std::fabs(by) > 1.0f)) {
            st.confirmX = 640.0f + bx;
            st.confirmY = 360.0f - by;
            st.confirmPosValid = true;
        }
        const uint64_t until = frame + pmcs::frames_from_30hz(3);
        std::lock_guard<std::mutex> lk(g_card_shop_mu);
        g_card_shop_state = st;
        g_card_shop_until = until;
        return;
    }
    if (state == 14u) {
        // Card Shop Sell interactive state
        const uint32_t sellLyt = ld32(shop + 0x54u);
        const uint32_t hand = ld32(shop + 0x58u);
        const bool detailsOpen = (ld8(shop + 0x3Cu) != 0u);
        const uint32_t dis = sellLyt ? ld32(sellLyt + 0xE0u) : 0xFFFFFFFFu;
        const bool handLocked = !hand || (ld8(hand + 0x273u) != 0u);

        bool hasTrayCards = false;
        bool hasFocusCard = false;
        float focusCardX = 0.0f;
        float focusCardY = 0.0f;
        if (hand) {
            const uint32_t begin = ld32(hand + 0x04u);
            const uint32_t end = ld32(hand + 0x08u);
            const uint32_t count = (begin && end > begin) ? (end - begin) / 4u : 0u;
            for (uint32_t i = 0; i < count && i < 256u; ++i) {
                const uint32_t card = ld32(begin + i * 4u);
                if (card && ld32(card + 0x120u) == 1u) {
                    hasTrayCards = true;
                    break;
                }
            }
            const int32_t focusIdx = static_cast<int32_t>(ld32(hand + 0x5Cu));
            if (!detailsOpen && !handLocked && begin && end > begin &&
                focusIdx >= 0 && static_cast<uint32_t>(focusIdx) < count) {
                const uint32_t focusCard = ld32(begin + static_cast<uint32_t>(focusIdx) * 4u);
                if (focusCard && ld32(focusCard + 0x120u) == 0u && !(ld32(focusCard + 0x100u) & 1u)) {
                    const uint32_t layout = ld32(focusCard + 0xECu);
                    const uint32_t xform = layout ? ld32(layout + 0x80u) : 0u;
                    if (xform) {
                        const float lx = ldf32(xform + 0x20u);
                        const float ly = ldf32(xform + 0x24u);
                        if (std::isfinite(lx) && std::isfinite(ly) &&
                            std::fabs(lx) <= 640.0f && std::fabs(ly) <= 360.0f) {
                            hasFocusCard = true;
                            focusCardX = 640.0f + lx;
                            focusCardY = 360.0f - ly;
                        }
                    }
                }
            }
        }

        const bool canCancel = !detailsOpen && (!(dis & 0x08u) || !(dis & 0x10u));
        const bool canSort = !detailsOpen && !(dis & 0x80u);
        const bool canDetails = !(dis & 0x40u);
        const bool canSell = !detailsOpen && hasTrayCards && !(dis & 0x20u);

        const uint32_t keys = g_card_shop_presses.exchange(0u, std::memory_order_relaxed);
        if ((keys & (input::kR | input::kPlus)) && canSell && sellLyt) {
            st32(sellLyt + 0xDCu, ld32(sellLyt + 0xDCu) | 0x20u);
        } else if ((keys & input::kY) && canSort && sellLyt) {
            st32(sellLyt + 0xDCu, ld32(sellLyt + 0xDCu) | 0x80u);
        } else if ((keys & input::kX) && canDetails && sellLyt) {
            st32(sellLyt + 0xDCu, ld32(sellLyt + 0xDCu) | 0x40u);
        }

        pmcs::CardShopHudState st{};
        st.active = true;
        st.mode = pmcs::CardShopMode::Sell;
        st.detailsOpen = detailsOpen;
        st.canCancel = canCancel;
        st.canSecondary = canSort;
        st.canDetails = canDetails;
        st.canConfirm = canSell;
        st.hasFocusCard = hasFocusCard;
        st.focusCardX = focusCardX;
        st.focusCardY = focusCardY;
        const uint64_t until = frame + pmcs::frames_from_30hz(3);
        std::lock_guard<std::mutex> lk(g_card_shop_mu);
        g_card_shop_state = st;
        g_card_shop_until = until;
        return;
    }
    clear_card_shop_state();
}

bool pmcs::help_visible() {
    const auto until=helpUntil.load();
    return until && render::frame_count()<=until;
}

extern "C" void pmcs_pause_cards_enter(unsigned page) {
    const bool discardOpen = page && (ld32(page + 0x3D8u) != 0u);
    g_pause_tab.store(uint8_t(pmcs::PauseTab::Cards), std::memory_order_relaxed);
    g_pause_modal.store(discardOpen, std::memory_order_relaxed);
    if (discardOpen) {
        g_pause_presses.store(0u, std::memory_order_relaxed);
        pmcs::PauseHudState st{};
        st.tab = pmcs::PauseTab::Cards;
        st.modalOpen = true;
        st.active = true;
        publish_pause_state(st, render::frame_count());
    }
}

extern "C" int pmcs_pause_cards_tick(unsigned page) {
    if (!page) return -1;
    const uint64_t frame = render::frame_count();
    const uint32_t menu = ld32(0x100B5F6Cu);
    const uint32_t tabBar = menu ? ld32(menu + 0x18u) : 0u;
    const uint32_t tabDisabled = tabBar ? ld32(tabBar + 0xE0u) : 0x1Fu;
    const bool detailsOpen = ld8(page + 0x42Cu) != 0u;
    const uint32_t hand = page + 0x18u;
    const uint32_t begin = ld32(hand + 4u);
    const uint32_t end = ld32(hand + 8u);
    const uint32_t cardCount = (begin && end > begin) ? (end - begin) / 4u : 0u;
    const uint32_t btnDisabled = ld32(page + 0x3A8u);
    const bool handIdle = (ld32(hand + 0x130u) == 0u &&
                           ld32(hand + 0x138u) == 0xFFFFFFFFu &&
                           ld32(hand + 0x134u) == 0xFFFFFFFFu);
    const bool canSort = !detailsOpen && cardCount > 0u && !(btnDisabled & 0x01u);
    const bool canDetails = cardCount > 0u && !(btnDisabled & 0x02u);
    const bool canTrash = !detailsOpen && cardCount > 0u && handIdle && (ld8(page + 0x298u) == 0u);

    g_pause_tab.store(uint8_t(pmcs::PauseTab::Cards), std::memory_order_relaxed);
    g_pause_modal.store(false, std::memory_order_relaxed);
    const uint32_t keys = g_pause_presses.exchange(0u, std::memory_order_relaxed);
    int trashIdx = -1;
    if (!pause_try_switch_tab(1, keys, !detailsOpen)) {
        if ((keys & input::kY) && canSort) {
            st32(page + 0x3A4u, ld32(page + 0x3A4u) | 0x01u);
        } else if ((keys & input::kX) && canDetails) {
            st32(page + 0x3A4u, ld32(page + 0x3A4u) | 0x02u);
        } else if ((keys & input::kA) && canTrash) {
            const uint32_t idx = ld32(hand + 0x5Cu);
            if (idx < cardCount) trashIdx = int(idx);
        }
    }

    pmcs::PauseHudState st{};
    st.tab = pmcs::PauseTab::Cards;
    st.tabDisabled = tabDisabled;
    st.modalOpen = false;
    st.detailsOpen = detailsOpen;
    st.canSort = canSort;
    st.canDetails = canDetails;
    st.canTrash = canTrash;
    st.active = true;
    publish_pause_state(st, frame);
    return trashIdx;
}

extern "C" void pmcs_pause_status_tick(unsigned page, int maxRows, float rowHeight) {
    if (!page) return;
    const uint64_t frame = render::frame_count();
    const uint32_t menu = ld32(0x100B5F6Cu);
    const uint32_t tabBar = menu ? ld32(menu + 0x18u) : 0u;
    const uint32_t tabDisabled = tabBar ? ld32(tabBar + 0xE0u) : 0x1Fu;

    g_pause_tab.store(uint8_t(pmcs::PauseTab::Status), std::memory_order_relaxed);
    g_pause_modal.store(false, std::memory_order_relaxed);
    const uint32_t keys = g_pause_presses.exchange(0u, std::memory_order_relaxed);
    pause_try_switch_tab(0, keys, true);

    if (ld32(page + 0x114u) != 0u && maxRows > 0 && rowHeight > 1.0f) {
        const uint32_t dir = pause_consume_dir_step(frame, input::kUp | input::kDown);
        if (dir) {
            const float curTarget = ldf32(page + 0x12Cu);
            const float curPos = ldf32(page + 0x130u);
            const int curRow = int(std::lround(curTarget / rowHeight));
            const int nextRow = std::clamp(curRow + ((dir == input::kDown) ? 1 : -1), 0, maxRows);
            const float nextTarget = float(nextRow) * rowHeight;
            if (std::fabs(nextTarget - curTarget) > 0.5f) {
                stf32(page + 0x120u, 0.0f);
                stf32(page + 0x124u, 0.14f);
                stf32(page + 0x128u, curPos);
                stf32(page + 0x12Cu, nextTarget);
                st32(page + 0x134u, 4u);
            }
        }
    }

    pmcs::PauseHudState st{};
    st.tab = pmcs::PauseTab::Status;
    st.tabDisabled = tabDisabled;
    st.active = true;
    publish_pause_state(st, frame);
}

static uint32_t find_items_subtab_layout(uint32_t page, uint32_t targetSubTab) {
    const uint32_t head = ld32(page + 0xF0u);
    if (!head) return 0u;
    const uint32_t root = ld32(head + 0x04u);
    uint32_t stack[16];
    int sp = 0;
    if (root && root != head && ld8(root + 0x39u) == 0u) stack[sp++] = root;
    for (int iter = 0; sp > 0 && iter < 32; ++iter) {
        const uint32_t node = stack[--sp];
        if (!node || node == head || ld8(node + 0x39u) != 0u) continue;
        if (ld32(node + 0x10u) == targetSubTab) {
            const uint32_t pane = ld32(node + 0x0Cu);
            const uint32_t r12 = pane ? ld32(pane + 0x88u) : 0u;
            const uint32_t r5 = r12 ? ld32(r12 + 0x70u) : 0u;
            return r5 ? ld32(r5 + 0x14u) : 0u;
        }
        const uint32_t left = ld32(node + 0x00u);
        const uint32_t right = ld32(node + 0x08u);
        if (left && left != head && ld8(left + 0x39u) == 0u && sp < 16) stack[sp++] = left;
        if (right && right != head && ld8(right + 0x39u) == 0u && sp < 16) stack[sp++] = right;
    }
    return 0u;
}

extern "C" unsigned pmcs_pause_items_tick(unsigned page, float rowHeight, int* outSubTab, unsigned* outLayoutObj) {
    if (outSubTab) *outSubTab = -1;
    if (outLayoutObj) *outLayoutObj = 0u;
    if (!page) return 0u;
    const uint64_t frame = render::frame_count();
    const uint32_t state = ld32(page + 0x18u);
    const bool modal = (state != 0u) || (ld32(page + 0x128u) != 0u);
    const uint32_t menu = ld32(0x100B5F6Cu);
    const uint32_t tabBar = menu ? ld32(menu + 0x18u) : 0u;
    const uint32_t tabDisabled = tabBar ? ld32(tabBar + 0xE0u) : 0x1Fu;

    g_pause_tab.store(uint8_t(pmcs::PauseTab::Items), std::memory_order_relaxed);
    g_pause_modal.store(modal, std::memory_order_relaxed);

    const uint8_t subTab = ld8(page + 0x1A0u);
    if (g_items_last_subtab.exchange(subTab, std::memory_order_relaxed) != subTab) {
        g_items_slot.store(0, std::memory_order_relaxed);
    }
    const uint32_t count = ld32(page + 0x14Cu);
    const uint32_t array = ld32(page + 0x148u);
    int slotIdx = count ? std::clamp(g_items_slot.load(std::memory_order_relaxed), 0, int(count) - 1) : 0;
    g_items_slot.store(slotIdx, std::memory_order_relaxed);

    const uint32_t keys = g_pause_presses.exchange(0u, std::memory_order_relaxed);
    if (!modal && !pause_try_switch_tab(2, keys, true)) {
        const uint32_t subBit = (subTab == 0u) ? 0x02u : 0x01u;
        if ((keys & input::kY) && !(ld32(page + 0x100u) & subBit)) {
            const uint32_t targetSubTab = (subTab == 0u) ? 1u : 0u;
            const uint32_t subLayout = find_items_subtab_layout(page, targetSubTab);
            if (outSubTab) *outSubTab = int(targetSubTab);
            if (outLayoutObj) *outLayoutObj = subLayout;
            st32(page + 0xFCu, ld32(page + 0xFCu) | subBit);
            g_items_slot.store(0, std::memory_order_relaxed);
            slotIdx = 0;
        } else {
            const uint32_t dir = pause_consume_dir_step(frame, input::kUp | input::kDown | input::kLeft | input::kRight);
            if (dir && count > 0u) {
                int next = slotIdx;
                if (dir == input::kLeft && (next & 1)) next -= 1;
                else if (dir == input::kRight && !(next & 1) && next + 1 < int(count)) next += 1;
                else if (dir == input::kUp && next >= 2) next -= 2;
                else if (dir == input::kDown && next + 2 < int(count)) next += 2;
                slotIdx = next;
                g_items_slot.store(slotIdx, std::memory_order_relaxed);

                const int row = next >> 1;
                const int maxRows = std::max(0, ((int(count) + 1) >> 1) - 5);
                if (maxRows > 0 && rowHeight > 1.0f) {
                    const float curTarget = ldf32(page + 0x168u);
                    const float curPos = ldf32(page + 0x16Cu);
                    int topRow = std::clamp(int(std::lround(curTarget / rowHeight)), 0, maxRows);
                    if (row < topRow) topRow = row;
                    else if (row > topRow + 4) topRow = row - 4;
                    const float nextTarget = float(topRow) * rowHeight;
                    if (std::fabs(nextTarget - curTarget) > 0.5f) {
                        stf32(page + 0x15Cu, 0.0f);
                        stf32(page + 0x160u, 0.14f);
                        stf32(page + 0x164u, curPos);
                        stf32(page + 0x168u, nextTarget);
                        st32(page + 0x170u, 4u);
                    }
                }
            }
            if ((keys & input::kA) && array && uint32_t(slotIdx) < count) {
                const uint32_t slot = array + uint32_t(slotIdx) * 0x110u;
                if (ld8(slot + 0x10Cu) == 0u) {
                    const float dur = ldf32(page + 0x160u);
                    const float tgt = ldf32(page + 0x168u);
                    stf32(page + 0x15Cu, dur);
                    stf32(page + 0x16Cu, tgt);
                    st32(slot + 0xECu, ld32(slot + 0xECu) | 1u);
                }
            }
        }
    }

    const uint32_t focusSlot = (!modal && array && count > 0u && uint32_t(slotIdx) < count)
        ? (array + uint32_t(slotIdx) * 0x110u) : 0u;

    pmcs::PauseHudState st{};
    st.tab = pmcs::PauseTab::Items;
    st.tabDisabled = tabDisabled;
    st.modalOpen = modal;
    st.itemsSubTab = subTab;
    st.itemsHasFocus = false;
    st.itemsCanInspect = focusSlot && (ld8(focusSlot + 0x10Cu) == 0u);
    st.active = true;
    publish_pause_state(st, frame);
    return focusSlot;
}

extern "C" void pmcs_pause_items_set_pane(unsigned pane) {
    if (!pane) return;
    const float px = ldf32(pane + 0xA8u);
    const float py = ldf32(pane + 0xACu);
    if (!std::isfinite(px) || !std::isfinite(py) || std::fabs(px) > 640.0f || std::fabs(py) > 360.0f)
        return;
    const float itemX = 640.0f + px;
    const float itemY = 360.0f - py;
    if (itemY < 110.0f || itemY > 700.0f) return;
    const float pw = ldf32(pane + 0xB8u);
    const float ph = ldf32(pane + 0xBCu);
    const bool validSize = std::isfinite(pw) && pw >= 120.0f && pw <= 640.0f &&
                           std::isfinite(ph) && ph >= 48.0f && ph <= 180.0f;
    std::lock_guard<std::mutex> lk(g_pause_mu);
    if (g_pause_state.tab == pmcs::PauseTab::Items && !g_pause_state.modalOpen) {
        g_pause_state.itemX = itemX;
        g_pause_state.itemY = itemY;
        g_pause_state.itemW = validSize ? pw : 510.0f;
        g_pause_state.itemH = validSize ? ph : 96.0f;
        g_pause_state.itemsHasFocus = true;
    }
}

// Manual is updated only while the help tab is active, including when
// reached by a native touch or shoulder button.
extern "C" void pmcs_manual_tick(Cpu*, unsigned page) {
    const uint64_t frame = render::frame_count();
    const bool mainHelp = page && (ld32(page + 0x208u) == 0u);
    helpUntil.store(mainHelp ? frame + 1u : 0u);
    g_help_page.store(mainHelp ? page : 0u, std::memory_order_relaxed);
    const uint32_t menu = ld32(0x100B5F6Cu);
    const uint32_t tabBar = menu ? ld32(menu + 0x18u) : 0u;
    const uint32_t tabDisabled = tabBar ? ld32(tabBar + 0xE0u) : 0x1Fu;
    g_pause_tab.store(uint8_t(pmcs::PauseTab::Help), std::memory_order_relaxed);
    g_pause_modal.store(false, std::memory_order_relaxed);
    const uint32_t keys = g_pause_presses.exchange(0u, std::memory_order_relaxed);
    pause_try_switch_tab(3, keys, mainHelp);
    pmcs::PauseHudState st{};
    st.tab = pmcs::PauseTab::Help;
    st.tabDisabled = tabDisabled;
    st.active = true;
    publish_pause_state(st, frame);
}

static bool help_tab_hit(float x,float y) {
    return y<92.f || (x<120.f && y<120.f); // X extends below the tabs
}

// CNFP01 runs the field controller even behind Title and file selection.
// 024400C0 marks that preview before loading AD_Town. 022B5848 unloads
// the field before 02440C0C clears the preview flag.
enum class FieldMenu { Blocked, Ready, Open };
static FieldMenu field_menu() {
    const auto field=ld32(0x100b5eec);
    if (!mem2_ok(field, 0x69)) return FieldMenu::Blocked;
    switch (ld32(field+0x38)) {
        case 11: // Only an interactive field. An already open menu may own the pause flags.
            if (ld8(field+0x68) || !ld8(field+0x54) || ld8(field+0x55) ||
                ld8(field+0x58) || ld8(field+0x5b)) return FieldMenu::Blocked;
            return FieldMenu::Ready;
        case 29: case 30: return FieldMenu::Open; // opening and running the menu
        default: return FieldMenu::Blocked;
    }
}

bool pmcs::state::field_ready() {
    return field_menu()==FieldMenu::Ready && !worldMenu && traceUntil.load()<render::frame_count();
}

void pmcs::state::reset_controls() {
    traceUntil=0; menuUntil=0; scissors=0; menuSession=0;
    traceState=0; traceStickX.store(0.0f, std::memory_order_relaxed); traceStickY.store(0.0f, std::memory_order_relaxed);
    g_cutout_guide.reset();
    g_help_page.store(0u, std::memory_order_relaxed);
    pmcs::menupad::reset();
    worldPress=0; worldReady=0; worldMenu=false; helpUntil=0;
    g_items_slot=0; g_items_last_subtab=0xFFu;
    clear_pause_state();
    clear_card_shop_state();
    clear_paperyze_state();
    std::lock_guard<std::mutex> lk(g_battle_mu);
    g_battle_until=0;
    g_battle_state={};
    g_battle_talk={};
    g_battle_spin_until=0;
    g_battle_spin_state={};
    g_battle_epoch.fetch_add(1u, std::memory_order_relaxed);
}

extern "C" int pmcs_menu_request() {
    const auto until = menuUntil.exchange(0);
    if (!until || render::frame_count() > until || field_menu()!=FieldMenu::Ready || !can_open_menu(false)) return 0;
    menuSession.store(render::frame_count()+pmcs::frames_from_30hz(90));
    TRACE("[pmcs] field menu requested");
    return 1;
}

static void touch(uint32_t status,float x,float y) {
    for (uint32_t off : {0x52u,0x5au,0x62u}) {
        st16(status+off,uint16_t(92.f+std::ceil(3883.f*x/1280.f)));
        st16(status+off+2,uint16_t(3841.f-std::ceil(3694.f*y/720.f)));
        st16(status+off+4,1);
        st16(status+off+6,0);
    }
}

extern "C" void __real_imp_vpad_VPADRead(Cpu*);
extern "C" void __wrap_imp_vpad_VPADRead(Cpu* c) {
    const uint32_t status=arg(c,1);
    __real_imp_vpad_VPADRead(c);
    if (!status || c->r[3]!=1) return;
    const uint32_t rawHold=ld32(status+0);
    const uint32_t rawTrig=ld32(status+4);
    const uint32_t rawRel=ld32(status+8);
    (void)rawTrig; (void)rawRel;
    constexpr uint32_t buttons[]={input::kPlus,input::kStickL,input::kStickR,input::kMinus,0};
    const auto button=buttons[pmcs::menu_key()];
    const auto frame = render::frame_count();
    const auto field=field_menu();
    if (field!=FieldMenu::Ready) menuUntil.store(0);
    const bool world=frame && frame<=worldReady.load() && field==FieldMenu::Blocked;
    if (!world) worldPress.store(0);
    if (field!=FieldMenu::Blocked) worldMenu.store(false);
    if (field!=FieldMenu::Open && !worldMenu.load()) menuSession.store(0);
    if (button) {
        if (ld32(status+4) & button) {
            // Check both the press and its consumption. Never queue a press from a cutscene.
            menuUntil.store(0);
            worldPress.store(0);
            if (field==FieldMenu::Ready && can_open_menu(false)) menuUntil.store(frame + 1);
            else if (world && can_open_menu(true)) worldPress.store(frame + 1);
            else TRACE("[pmcs] field menu blocked at frame %llu",(unsigned long long)frame);
        }
        for (uint32_t off : {0u,4u,8u}) st32(status+off,ld32(status+off)&~button);
    }

    static thread_local uint64_t last=0;
    static thread_local float x=0, y=0;
    static thread_local bool menuOpen=false;
    static thread_local bool prevConfirm=false;
    static thread_local unsigned epoch=0;
    if (epoch!=pmcs::state::generation) {
        epoch=pmcs::state::generation;
        last=0; x=y=0; menuOpen=false; prevConfirm=false;
        g_cutout_guide.reset();
        pmcs::menupad::reset();
    }
    const auto session=menuSession.load();
    const auto menu=ld32(0x100b5f6c);
    if (pmcs::shop_input(status)) {
        prevConfirm=false;
        clear_pause_state();
        return;
    }
    if (worldMenu.load() && (!menu || !ld32(menu) || !ld8(menu+0x24))) {
        worldMenu.store(false);
        menuSession.store(0);
    }
    const bool menuInteractive = (menu && frame && ld32(menu)==2u);
    if(menuInteractive) {
        prevConfirm=false;
        menuSession.store(frame+1);
        if(!menuOpen) {
            menuOpen=true;
            LOG("[Plus] Menue geoeffnet");
        }
        const bool help=pmcs::help_visible();
        if(ld16(status+0x56)) {
            const float mx=std::clamp((ld16(status+0x52)-92.f)*1280/3883,0.f,1279.f);
            const float my=std::clamp((3841.f-ld16(status+0x54))*720/3694,0.f,719.f);
            if(help && !help_tab_hit(mx,my)) {
                for(uint32_t off:{0x52u,0x5au,0x62u}) st16(status+off+4,0);
            }
            g_pause_dir.store(0u, std::memory_order_relaxed);
            return;
        }
        if (g_pause_modal.load(std::memory_order_relaxed)) {
            g_pause_dir.store(0u, std::memory_order_relaxed);
            g_pause_presses.store(0u, std::memory_order_relaxed);
            return;
        }
        const uint32_t held=ld32(status+0u), pressed=ld32(status+4u);
        g_pause_presses.fetch_or(pressed & (input::kL|input::kZL|input::kR|input::kZR|input::kA|input::kX|input::kY),
                                 std::memory_order_relaxed);
        uint32_t dir = held & (input::kLeft|input::kRight|input::kUp|input::kDown);
        const float lx=ldf32(status+12), ly=ldf32(status+16);
        if (!dir && std::max(std::abs(lx), std::abs(ly)) > .52f)
            dir = std::abs(lx) > std::abs(ly) ? (lx > 0 ? input::kRight : input::kLeft)
                                              : (ly > 0 ? input::kUp : input::kDown);
        g_pause_dir.store(dir & (~dir + 1u), std::memory_order_relaxed);
        const auto tab = static_cast<pmcs::PauseTab>(g_pause_tab.load(std::memory_order_relaxed));
        if (tab == pmcs::PauseTab::Cards) {
            constexpr uint32_t stripCards = input::kA|input::kX|input::kY|input::kL|input::kR|
                                            input::kZL|input::kZR|input::kUp|input::kDown|0x18000000u;
            for (uint32_t off:{0u,4u,8u}) st32(status+off, ld32(status+off)&~stripCards);
            stf32(status+16, 0.f);
        } else if (tab == pmcs::PauseTab::Help) {
            constexpr uint32_t stripTabs = input::kL|input::kR|input::kZL|input::kZR;
            for (uint32_t off:{0u,4u,8u}) st32(status+off, ld32(status+off)&~stripTabs);
            const uint32_t hp = g_help_page.load(std::memory_order_relaxed);
            if (!hp || !pmcs::menupad::step_help(status, hp)) {
                constexpr uint32_t stripAll = input::kA|input::kX|input::kY|
                                              input::kUp|input::kDown|input::kLeft|input::kRight|0x3C000000u;
                for (uint32_t off:{0u,4u,8u}) st32(status+off, ld32(status+off)&~stripAll);
                stf32(status+12, 0.f);
                stf32(status+16, 0.f);
            }
        } else {
            constexpr uint32_t stripAll = input::kA|input::kX|input::kY|input::kL|input::kR|
                                          input::kZL|input::kZR|input::kUp|input::kDown|
                                          input::kLeft|input::kRight|0x3C000000u;
            for (uint32_t off:{0u,4u,8u}) st32(status+off, ld32(status+off)&~stripAll);
            stf32(status+12, 0.f);
            stf32(status+16, 0.f);
        }
        return;
    }
    if(session && frame>session) menuSession.store(0);
    helpUntil.store(0);
    if(menuOpen) {
        menuOpen=false;
        clear_pause_state();
        LOG("[Plus] Menue geschlossen");
        last=0;
    }

    // Paperyze Thing-card select: map X to open/close card details drawer.
    pmcs::PaperyzeHudState pz{};
    if (pmcs::paperyze_hud_state(pz)) {
        prevConfirm = false;
        if (ld16(status + 0x56)) {
            g_paperyze_presses.store(0u, std::memory_order_relaxed);
            return;
        }
        const uint32_t pressed = ld32(status + 4u);
        g_paperyze_presses.fetch_or(pressed & input::kX, std::memory_order_relaxed);
        for (uint32_t off : {0u, 4u, 8u}) st32(status + off, ld32(status + off) & ~input::kX);
        return;
    }

    // Card Shop Buy & Sell controller mapping (mouse takes priority when active).
    pmcs::CardShopHudState cs{};
    if (pmcs::card_shop_hud_state(cs)) {
        prevConfirm = false;
        if (ld16(status + 0x56)) {
            g_card_shop_presses.store(0u, std::memory_order_relaxed);
            return;
        }
        const uint32_t pressed = ld32(status + 4u);
        g_card_shop_presses.fetch_or(pressed & (input::kX | input::kY | input::kR | input::kPlus),
                                     std::memory_order_relaxed);
        if (cs.mode == pmcs::CardShopMode::Buy) {
            uint32_t clearMask = input::kX | input::kY;
            if (cs.detailsOpen) {
                clearMask |= input::kA | input::kLeft | input::kRight | input::kUp | input::kDown | 0x3C000000u;
                stf32(status + 12, 0.0f);
                stf32(status + 16, 0.0f);
            }
            for (uint32_t off : {0u, 4u, 8u}) st32(status + off, ld32(status + off) & ~clearMask);
        } else if (cs.mode == pmcs::CardShopMode::Sell) {
            uint32_t clearMask = input::kX | input::kY | input::kR | input::kPlus |
                                 input::kUp | input::kDown | 0x18000000u;
            stf32(status + 16, 0.0f);
            if (cs.detailsOpen) {
                clearMask |= input::kA | input::kLeft | input::kRight | 0x24000000u;
                stf32(status + 12, 0.0f);
            }
            for (uint32_t off : {0u, 4u, 8u}) st32(status + off, ld32(status + off) & ~clearMask);
        }
        return;
    }

    // Battle card phase controls:
    // - Disable Left Stick Up/Down so scrolling cards never confirms/cancels.
    // - R (and +) advances phase (Carta lista when selectedCount > 0, Color listo, Throw).
    // - A (and R/+) launches in Throw phase.
    // - Preserve L/R for Battle Spin when selectedCount == 0 in Select.
    pmcs::BattleHudState bs{};
    if (pmcs::battle_hud_state(bs) && bs.substate == 2u && !bs.opponentsOpen && !bs.detailsOpen) {
        const bool isSelect = (bs.phase == pmcs::BattlePhase::SelectBasic || bs.phase == pmcs::BattlePhase::SelectAdvanced);
        const bool isPaint = (bs.phase == pmcs::BattlePhase::Paint);
        const bool isThrow = (bs.phase == pmcs::BattlePhase::Throw);
        const bool canAdvanceWithR = (isSelect && bs.selectedCount > 0u) || isPaint || isThrow;
        const bool canAdvanceWithPlus = (isSelect && bs.selectedCount > 0u) || isPaint || isThrow;
        const bool canLaunchWithA = isThrow;

        const bool confirmHold = (canAdvanceWithPlus && (rawHold & input::kPlus)) ||
                                 (canAdvanceWithR && (rawHold & input::kR)) ||
                                 (canLaunchWithA && (rawHold & input::kA));
        const bool confirmTrig = confirmHold && !prevConfirm;
        const bool confirmRel = !confirmHold && prevConfirm;
        prevConfirm = confirmHold;

        uint32_t clearMask = 0x18000000u;  // L-Stick Up | L-Stick Down
        if (canAdvanceWithR) clearMask |= input::kR;
        if (canAdvanceWithPlus) clearMask |= input::kPlus;
        if (canLaunchWithA) clearMask |= input::kA;

        for (uint32_t off : {0u, 4u, 8u}) st32(status + off, ld32(status + off) & ~clearMask);
        stf32(status + 0x10u, 0.0f);  // leftStick.y = 0 (preserve leftStick.x for card scrolling)

        if (confirmHold) st32(status + 0u, ld32(status + 0u) | 0x10000000u);
        if (confirmTrig) st32(status + 4u, ld32(status + 4u) | 0x10000000u);
        if (confirmRel)  st32(status + 8u, ld32(status + 8u) | 0x10000000u);
        return;
    }
    prevConfirm = false;

    const float ax=ldf32(status+0x14), ay=ldf32(status+0x18);
    if (frame && frame <= traceUntil.load(std::memory_order_relaxed)) {
        traceStickX.store(ax, std::memory_order_relaxed);
        traceStickY.store(ay, std::memory_order_relaxed);
    }
    const float magnitude=std::hypot(ax,ay);
    const auto point=scissors.load();
    if(!frame || frame>traceUntil.load() || !point || ld16(status+0x56) || !(magnitude>.18f)) {
        last=0;
        g_cutout_guide.reset();
        if (!frame || frame > traceUntil.load() || !point) {
            pmcs::menupad::step_gallery(c, status);
        }
        return;
    }
    const float sx=float(point&4095), sy=float((point>>12)&4095);
    if(!last || frame-last>pmcs::frames_from_30hz(3)) {
        x=sx; y=sy;
        g_cutout_guide.reset();
        TRACE("[pmcs] scissors contact %.1f %.1f",x,y);
    } else {
        const float stepPx = float(frame-last)*9.f*pmcs::ui_frame_scale()*(std::min(magnitude,1.f)-.18f)/.82f;
        pmcs::cutout_assist::Point guided{};
        if (pmcs::cutout_assist_enabled() &&
            g_cutout_guide.step({sx, sy}, read_cutout_line(false, sx, sy), read_cutout_line(true, sx, sy),
                                ax, ay, stepPx, pmcs::monotonic_ms(), guided)) {
            x = guided.x;
            y = guided.y;
        } else {
            g_cutout_guide.reset();
            // Limit lead over the game's accepted point so an overshoot at
            // a corner cannot leave the touch far away from the scissors.
            const float speed=stepPx/magnitude;
            x=std::clamp(sx+std::clamp(x-sx,-24.f,24.f)+speed*ax,0.f,1279.f);
            y=std::clamp(sy+std::clamp(y-sy,-24.f,24.f)-speed*ay,0.f,719.f);
        }
    }
    last=frame;
    touch(status,x,y);
}
