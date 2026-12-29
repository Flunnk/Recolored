// Optional Quality of Life (QoL) mods and optional gameplay cheats for Paper Mario: Color Splash.
// Ported and adapted from SomeComputerGuy/paintsplash (MPL-2.0):
//   runtime/src/unused_cards.cpp
//   runtime/src/card_upgrades.cpp
//   runtime/src/instant_text.cpp
//   runtime/src/intro_skip.cpp
//   runtime/src/cheats.cpp
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#include "pmcs_qol.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "console_language.h"
#include "pmcs_addrs.h"
#include "pmcs_controls.h"
#include "pmcs_pacing.h"
#include "runtime.h"
#ifdef PMCS_CNFE01
#include "pmcs_state.h"
#endif

namespace ax {
void set_voice_ve_delta(uint32_t vpb, int16_t delta);
}  // namespace ax

namespace {

// Common guest-memory helpers. Data addresses in 0x10xxxxxx are identical on USA & EUR.
constexpr uint32_t kAddrField = 0x100B5EECu;
constexpr uint32_t kAddrBattles = 0x100B5F40u;
constexpr uint32_t kAddrBattleUi = 0x100B5F44u;
constexpr uint32_t kAddrPouch = 0x100B5F54u;
constexpr uint32_t kAddrTexts = 0x100B5F68u;
constexpr uint32_t kAddrTalk = 0x100B5F7Cu;
constexpr uint32_t kAddrWindows = 0x1008AB14u;
constexpr uint32_t kAddrAlignCoins = 0x10092A78u;
constexpr uint32_t kAddrSpinButton = 0x1001EBFCu;
constexpr uint32_t kAddrFacesButton = 0x10020988u;
constexpr uint32_t kAddrSlowButton = 0x1002095Cu;
constexpr uint32_t kAddrButtonCoins = 0x1001ED90u;
constexpr uint32_t kAddrButtonShadow = 0x1001EB04u;
constexpr uint32_t kAddrCoinsLabel = 0x1001EC14u;

bool ok(uint32_t p, uint32_t size) {
    return p >= mem::kMem2Start && p <= mem::kMem2End - size && !(p & 3);
}

std::string cstr_mem2(uint32_t p) {
    return p >= mem::kMem2Start && p < mem::kMem2End - 64 ? mem::read_cstr(p) : std::string{};
}

int16_t ld_s16(uint32_t at) {
    return static_cast<int16_t>(ld16(at));
}

bool in_battle() {
    const uint32_t b = ld32(kAddrBattles);
    return ok(b, 0x20) && ld8(b + 0x15) != 0;
}

unsigned state_epoch() {
#ifdef PMCS_CNFE01
    return pmcs::state::generation.load(std::memory_order_relaxed);
#else
    return 0u;
#endif
}

// ---- 1. Recover unused battle cards (unused_cards.cpp, MPL-2.0) ----
namespace unused {
constexpr uint32_t kMostThrown = 5, kDeckLimit = 99, kNotPlaced = ~0u;
constexpr uint32_t kUiThrown = 60, kUiCount = 360, kUiCurrent = 364, kUiHand = 1640, kUiSize = 8192;
constexpr uint32_t kThrownSize = 60, kThrownCover = 20, kThrownPaints = 24, kThrownPaint = 36, kThrownCosts = 40, kThrownItem = 52;
constexpr uint32_t kCardSize = 296, kCardNumber = 220, kCardPlace = 244;
constexpr uint32_t kItemSize = 88, kItemNumber = 80;
constexpr uint32_t kTakenAway = 48, kDeck = 280;

uint32_t painted(Cpu* c, uint32_t item) {
    const uint32_t saved_sp = c->r[1];
    const uint32_t buf = (saved_sp - 0x50u) & ~0xFu;
    c->r[1] = buf - 0x10u;
    st32(c->r[1], saved_sp);
    mem::write_cstr(buf, cstr_mem2(ld32(item)) + "_100", 64);
    const uint32_t res = guest_call(c, PMCS_ADDR_FIND_ITEM, {buf});
    c->r[1] = saved_sp;
    return res;
}

std::vector<uint32_t> card_numbers(uint32_t list) {
    std::vector<uint32_t> v;
    for (uint32_t p = ld32(list + 4); p && p != ld32(list + 8) && v.size() < 2 * kDeckLimit; p += 4)
        if (ok(p, 4) && ok(ld32(p), kCardSize)) v.push_back(ld32(ld32(p) + kCardNumber));
    return v;
}

std::vector<uint32_t> deck_numbers() {
    std::vector<uint32_t> v;
    const uint32_t pouch = ld32(kAddrPouch);
    if (!ok(pouch, kDeck + 2 * kDeckLimit)) return v;
    for (uint32_t i = 0, at = pouch + kDeck; i < kDeckLimit; i++)
        if (const uint32_t n = ld16(at + 2 * i)) v.push_back(n);
    return v;
}

bool take_one(std::vector<uint32_t>& from, uint32_t number) {
    const auto it = std::find(from.begin(), from.end(), number);
    if (it == from.end()) return false;
    from.erase(it);
    return true;
}

std::vector<uint32_t> gone_cards(uint32_t hand) {
    std::vector<uint32_t> v = deck_numbers();
    for (uint32_t n : card_numbers(hand)) take_one(v, n);
    for (uint32_t n : card_numbers(hand + kTakenAway)) take_one(v, n);
    return v;
}

void paint_in_deck(uint32_t plain, uint32_t colored) {
    const uint32_t pouch = ld32(kAddrPouch);
    if (!ok(pouch, kDeck + 2 * kDeckLimit)) return;
    for (uint32_t i = 0, at = pouch + kDeck; i < kDeckLimit; i++) {
        if (ld16(at + 2 * i) == plain) {
            st16(at + 2 * i, static_cast<uint16_t>(colored));
            return;
        }
    }
}

void give_paint_back(Cpu* c, uint32_t thrown) {
    const uint32_t saved_sp = c->r[1];
    const uint32_t buf = (saved_sp - 0x20u) & ~0xFu;
    c->r[1] = buf - 0x10u;
    st32(c->r[1], saved_sp);
    constexpr int kOrder[] = {0, 2, 1};
    for (int i = 0; i < 3; i++) {
        const double pct = ldf32(thrown + kThrownPaints + 4 * kOrder[i]);
        const double cost = ldf32(thrown + kThrownCosts + 4 * kOrder[i]);
        st32(buf + 4 * i, static_cast<uint32_t>((pct * cost + 99.0) / 100.0));
    }
    guest_call(c, PMCS_ADDR_ADD_PAINT, {ld32(kAddrPouch), buf});
    c->r[1] = saved_sp;
}

void give_back(Cpu* c, uint32_t ui) {
    if (!ok(ui, kUiSize)) return;
    const uint32_t count = ld32(ui + kUiCount), hand = ui + kUiHand;
    if (count > kMostThrown) return;
    for (uint32_t p = ld32(hand + 4); p != ld32(hand + 8); p += 4)
        if (!ok(p, 4) || !ok(ld32(p), kCardSize) || ld32(ld32(p) + kCardPlace) != kNotPlaced) return;

    std::vector<uint32_t> lost = gone_cards(hand), back, won;
    const uint32_t next = ld32(ui + kUiCurrent) + 1;
    for (uint32_t i = next; i < count; i++) {
        const uint32_t thrown = ui + kUiThrown + i * kThrownSize;
        const uint32_t item = ld32(thrown + kThrownItem);
        if (!ok(item, kItemSize)) continue;
        const bool full = ldf32(thrown + kThrownCover) >= 100.0f && ldf32(thrown + kThrownPaint) >= 100.0f;
        const uint32_t twin = full ? painted(c, item) : 0;
        const uint32_t plain = ld32(item + kItemNumber);
        const uint32_t now = (twin && ok(twin, kItemSize)) ? ld32(twin + kItemNumber) : plain;
        if (take_one(lost, now)) {
            back.push_back(now);
        } else if (take_one(lost, plain)) {
            back.push_back(now);
            if (now != plain) paint_in_deck(plain, now);
        } else {
            won.push_back(now);
        }
        if (!full) give_paint_back(c, thrown);
    }
    back.insert(back.end(), won.begin(), won.end());
    for (uint32_t n : back)
        if (ld32(hand + 8) - ld32(hand + 4) < 4 * kDeckLimit)
            guest_call(c, PMCS_ADDR_ADD_CARD, {hand, ~0u, n});
    st32(ui + kUiCount, 0);
}
}  // namespace unused

// ---- 2. Smart card swap when deck is full (card_upgrades.cpp, MPL-2.0) ----
namespace upgrades {
constexpr uint32_t kSlots = 99, kCoins = 252, kDeck = 280, kPouchSize = 2520;
constexpr uint32_t kItemSize = 88, kItemWeapon = 8, kItemSells = 22, kItemRed = 26, kItemGreen = 28, kItemBlue = 30, kItemName = 36, kItemNumber = 80, kItemFlags = 84;
constexpr uint32_t kBattleCard = 4;
constexpr uint32_t kWeaponSize = 272, kWeaponCount = 12, kWeaponPower = 60, kWeaponPainted = 64, kWeaponScript = 240, kWeaponAttack = 244;
constexpr uint32_t kShopCards = 144, kShopCursor = 160, kWindowMessage = 17, kWindowText = 168;
constexpr uint32_t kLongest = 160;

const char16_t* const kQuestions[][2] = {
    {u"てもちのカードを　うりますか？", u"コイン：+"},
    {u"No room! Trade in your old card?", u"Coins: +"},
    {u"Plein ! Céder ton ancienne carte ?", u"Pièces : +"},
    {u"Voll! Deine alte Karte eintauschen?", u"Münzen: +"},
    {u"Pieno! Cambiare la vecchia carta?", u"Monete: +"},
    {u"¡Lleno! ¿Cambiar tu carta vieja?", u"Monedas: +"},
    {nullptr, nullptr},
    {nullptr, nullptr},
    {u"Geen plek! Je oude kaart inruilen?", u"Munten: +"},
    {u"Cheio! Trocar a tua carta antiga?", u"Moedas: +"},
    {u"Нет места! Сдать старую карту?", u"Монеты: +"},
};

constexpr char16_t kYesNo[] = {14, 3, 0, 20, 0, 1, 0, 300, 10, u'y', u'e', u's', u'n', u'o'};

struct Card {
    std::string family;
    uint32_t power = 0;
    bool painted = false;
};

struct Trade {
    int slot = -1;
    uint32_t coins = 0;
};

bool g_asks = false;
unsigned g_loads = 0;
std::u16string g_question;

uint32_t pouch() {
    const uint32_t p = ld32(kAddrPouch);
    return ok(p, kPouchSize) ? p : 0;
}

uint32_t slot_at(int slot) {
    return pouch() + kDeck + 2 * static_cast<uint32_t>(slot);
}

bool full() {
    if (!pouch()) return false;
    for (uint32_t i = 0; i < kSlots; i++)
        if (!ld16(slot_at(static_cast<int>(i)))) return false;
    return true;
}

Card inspect_card(Cpu* c, uint32_t number) {
    const uint32_t item = guest_call(c, PMCS_ADDR_GET_ITEM, {number});
    if (!ok(item, kItemSize) || ld32(item + kItemFlags) != kBattleCard || !ok(ld32(item + kItemWeapon), 20))
        return {};
    const uint32_t weapon = guest_call(c, PMCS_ADDR_GET_WEAPON, {ld32(ld32(item + kItemWeapon) + 16)});
    if (!ok(weapon, kWeaponSize)) return {};
    const bool worn = cstr_mem2(ld32(weapon + kWeaponAttack)) == "attack_small";
    return {
        cstr_mem2(ld32(weapon + kWeaponScript)) + (worn ? " worn" : ""),
        (ld32(weapon + kWeaponPower) + ld32(weapon + kWeaponPainted)) * ld32(weapon + kWeaponCount),
        ld_s16(item + kItemRed) > 0 || ld_s16(item + kItemGreen) > 0 || ld_s16(item + kItemBlue) > 0,
    };
}

int weaker_slot(Cpu* c, uint32_t number) {
    if (!pmcs::qol::cardUpgrades.load(std::memory_order_relaxed) || !full() || in_battle()) return -1;
    const Card comes = inspect_card(c, number);
    if (comes.family.empty()) return -1;
    std::map<uint32_t, Card> cache;
    const Card* worst = nullptr;
    int slot = -1;
    for (uint32_t i = 0; i < kSlots; i++) {
        const uint32_t held = ld16(slot_at(static_cast<int>(i)));
        const auto [it, first] = cache.try_emplace(held);
        if (!first) continue;
        it->second = inspect_card(c, held);
        const Card& has = it->second;
        if (has.family != comes.family || has.power > comes.power || has.painted > comes.painted ||
            (has.power == comes.power && has.painted == comes.painted))
            continue;
        if (worst && (has.power > worst->power || (has.power == worst->power && has.painted >= worst->painted)))
            continue;
        worst = &has;
        slot = static_cast<int>(i);
    }
    return slot;
}

uint32_t offered(Cpu* c, uint32_t shop) {
    return ld32(guest_call(c, PMCS_ADDR_SHOP_CARD, {shop + kShopCards, ld32(shop + kShopCursor)}));
}

Trade find_trade(Cpu* c, uint32_t shop) {
    const uint32_t off = offered(c, shop);
    if (!ok(off, 20)) return {};
    const int slot = weaker_slot(c, ld32(off + 12));
    if (slot < 0) return {};
    const uint32_t item = guest_call(c, PMCS_ADDR_GET_ITEM, {ld16(slot_at(slot))});
    if (!ok(item, kItemSize)) return {};
    const int coins = ld_s16(item + kItemSells);
    return coins > 0 ? Trade{slot, static_cast<uint32_t>(coins)} : Trade{};
}

bool can_pay(Cpu* c, uint32_t shop) {
    const uint32_t off = offered(c, shop);
    if (!ok(off, 20)) return false;
    const uint32_t item = ld32(off + 16);
    if (!ok(item, 24)) return false;
    return static_cast<int32_t>(ld32(pouch() + kCoins)) >= ld_s16(item + 20);
}

void ask_trade(Cpu* c, const Trade& t) {
    uint32_t lang = console_language();
    if (lang >= std::size(kQuestions) || !kQuestions[lang][0]) lang = 1;
    const char16_t* const* q = kQuestions[lang];
    g_question = q[0];
    g_question += u'\n';
    const uint32_t item = guest_call(c, PMCS_ADDR_GET_ITEM, {ld16(slot_at(t.slot))});
    if (ok(item, kItemSize)) {
        const uint32_t name = guest_call(c, PMCS_ADDR_GET_TEXT, {ld32(kAddrTexts), ld32(item + kItemName)});
        if (name >= mem::kMem2Start && name < mem::kMem2End - 2) {
            for (uint32_t p = name; g_question.size() < kLongest / 2 && ld16(p); p += 2)
                g_question += static_cast<char16_t>(ld16(p));
        }
    }
    g_question += u'\n';
    g_question += q[1];
    for (char d : std::to_string(t.coins)) g_question += static_cast<char16_t>(d);
    g_question.append(kYesNo, std::size(kYesNo));
    g_asks = true;
    g_loads = state_epoch();
}
}  // namespace upgrades

// ---- 3. Instant dialogue text (instant_text.cpp, MPL-2.0) ----
namespace text {
constexpr uint32_t kWindow = 172, kVoice = 178, kPlace = 6404, kSpeed = 6436, kDelay = 6438, kWaits = 6448, kWaited = 6449, kAtOnce = 6452;
constexpr uint32_t kWindowSize = 48, kWindowWaits = 27, kSongs = 17, kDance = 40, kEnding = 41;
constexpr int kLongest = 0x7FFF;
enum Read : uint32_t {
    kEnd = 0,
    kLetter = 1,
    kNewLine = 2,
    kNothing = 6,
    kNextPage = 7,
    kScript = 8,
    kButton = 9,
    kPageButton = 10,
    kQuestion = 11,
    kCloses = 12,
    kAnyButton = 13,
};

bool g_writes = false;
bool g_spoke = false;
int g_time = 0;
int g_delay = 1;
uint32_t g_place = 0;
unsigned g_epoch = 0;

bool is_film_window(uint32_t window) {
    return window == kSongs || window == kDance || window == kEnding;
}

void reset() {
    g_writes = false;
    g_spoke = false;
    g_time = 0;
    g_delay = 1;
    g_place = 0;
}
}  // namespace text

// ---- 4. Intro movie skip (intro_skip.cpp, MPL-2.0) ----
namespace intro {
constexpr uint32_t kFilm = 64, kNextPlace = 68, kEnds = 3, kLoads = 1, kLoaded = 4;
constexpr uint32_t kPlayer = 76, kSound = 48;
constexpr uint32_t kVoices[] = {44, 48};
constexpr int16_t kFade = static_cast<int16_t>(-0x8000 / (3 * 96) - 1);  // -114

bool g_fading = false;
uint64_t g_fade_ms = 0;
}  // namespace intro

// ---- 5. Optional Cheats QoL: Free Battle Spin (cheats.cpp, MPL-2.0) ----
namespace spin {
constexpr uint32_t kSpinPrice = 0x20, kFacesPrice = 0x34, kSlowPrice = 0x38, kNumbersSize = 80;
constexpr uint32_t kBattleButtons = 0x288, kSpinButtons = 0x270, kButtonsReady = 2;
constexpr uint32_t kBattleMap = 0x90, kBattleEvent = 0x354, kHueysCoins = 10;
constexpr std::string_view kSpinLesson = "btl/event/as_btl_event_tn_ba_01";

bool g_shown_free = false;
unsigned g_epoch = 0;

void show_prices(Cpu* c, uint32_t buttons, uint32_t spin_buttons) {
    const uint32_t numbers = guest_call(c, PMCS_ADDR_BATTLE_NUMBERS, {});
    if (!ok(numbers, kNumbersSize)) return;
    const uint32_t shown[][3] = {
        {buttons, kAddrSpinButton, kSpinPrice},
        {spin_buttons, kAddrFacesButton, kFacesPrice},
        {spin_buttons, kAddrSlowButton, kSlowPrice},
    };
    for (const auto& entry : shown) {
        for (uint32_t lbl : {kAddrButtonCoins, kAddrButtonShadow}) {
            c->f[1].ps0 = c->f[1].ps1 = 0.0;
            guest_call(c, PMCS_ADDR_SET_TEXT, {entry[0], entry[1], lbl, kAddrCoinsLabel, ld32(kAddrAlignCoins), 1, 0, ld32(numbers + entry[2])});
        }
    }
}

bool is_spin_lesson() {
    const uint32_t btl = ld32(kAddrBattles);
    const uint32_t map = ok(btl, kBattleMap + 4) ? ld32(btl + kBattleMap) : 0;
    const uint32_t ev = ok(map, kBattleEvent + 4) ? ld32(map + kBattleEvent) : 0;
    return ev && cstr_mem2(ev) == kSpinLesson;
}
}  // namespace spin

// Thing cards and shop stock, adapted from Paint Splash v0.7.2
// (SomeComputerGuy, thing_cards.cpp and cheats.cpp, MPL-2.0).
namespace things {
constexpr uint32_t itemNumber = 80, handFirst = 1644, handEnd = 1648, cardNumber = 224;
std::set<std::string, std::less<>> squeezed;
thread_local bool skippedBattle = false;

std::string_view name(uint32_t p) {
    if (p < mem::kMem2Start || p > mem::kMem2End - 64) return {};
    const auto* s = reinterpret_cast<const char*>(mem::ptr(p));
    const auto* end = static_cast<const char*>(std::memchr(s, 0, 64));
    return end ? std::string_view(s, end - s) : std::string_view{};
}

// Use a scratch CPU for extra lookups. guest_call restores LR/SP, but
// live volatile registers also belong to the interrupted instruction.
uint32_t original(Cpu* c, uint32_t item, bool spinReward) {
    if (!ok(item, 88)) return item;
    auto id = name(ld32(item));
    if (!id.starts_with("PNL_SMPL_") || (spinReward && id.starts_with("PNL_SMPL_PAINKY"))) return item;
    id.remove_prefix(9);
    if (id.ends_with("_100")) id.remove_suffix(4);
    if (id.empty()) return item;
    Cpu tmp = *c;
    static thread_local const uint32_t key = mem::host_alloc(64);
    mem::write_cstr(key, "PNL_" + std::string(id), 64);
    const auto real = guest_call(&tmp, PMCS_ADDR_FIND_ITEM, {key});
    if (!ok(real, 88)) return item;
    if (!spinReward || pmcs::qol::unlimitedThings) return real;

    // During battle the saved deck is stale. Check the live hand instead.
    const auto ui = ld32(kAddrBattleUi);
    if (!ok(ui, handEnd + 4)) return item;
    const auto begin = ld32(ui + handFirst), end = ld32(ui + handEnd);
    if (end == begin) return real;
    if (end < begin || end - begin > 99 * 4 || (end & 3) || !ok(begin, end - begin)) return item;
    for (auto p = begin; p < end; p += 4) {
        const auto card = ld32(p);
        if (!ok(card, cardNumber + 4) || ld32(card + cardNumber) == ld32(real + itemNumber)) return item;
    }
    return real;
}

std::string_view script(Cpu* c) {
    Cpu tmp = *c;
    const auto mgr = ld32(0x100B5F3C);
    if (!ok(mgr, 4)) return {};
    const auto run = guest_call(&tmp, PMCS_ADDR_SCRIPT_RUN, {mgr});
    const auto context = ok(run, 4) ? ld32(run) : 0;
    const auto fn = ok(context, 28) ? ld32(context + 24) : 0;
    if (!ok(fn, 64)) return {};
    const auto len = ld32(fn + 44);
    if (!len || len > 63) return {};
    return name(len <= 11 ? fn + 48 : ld32(fn + 48));
}
} // namespace things


}  // namespace

namespace pmcs::qol {
void reset_transient_state() {
    things::squeezed.clear();
    things::skippedBattle = false;
    text::reset();
    upgrades::g_asks = false;
    upgrades::g_question.clear();
    intro::g_fading = false;
    intro::g_fade_ms = 0;
    spin::g_shown_free = false;
    spin::g_epoch = 0;
}
}  // namespace pmcs::qol

// ---- 1. Unused battle cards hooks ----
extern "C" void pmcs_qol_turn_ends(Cpu* c) {
    if (!pmcs::qol::unusedCards.load(std::memory_order_relaxed)) return;
    const uint32_t ui = c->r[3];
    unused::give_back(c, ui);
    c->r[3] = ui;
}

extern "C" void pmcs_qol_battle_ends(Cpu* c) {
    if (!pmcs::qol::unusedCards.load(std::memory_order_relaxed)) return;
    unused::give_back(c, c->r[31]);
}

// ---- 2. Smart card swap hooks ----
extern "C" int pmcs_qol_card_fits(Cpu* c) {
    if (!pmcs::qol::cardUpgrades.load(std::memory_order_relaxed)) return 0;
    const uint32_t item = c->r[4];
    c->r[3] = (!upgrades::full() || (ok(item, upgrades::kItemSize) && upgrades::weaker_slot(c, ld32(item + upgrades::kItemNumber)) >= 0)) ? 1u : 0u;
    return 1;
}

extern "C" void pmcs_qol_card_comes(Cpu* c) {
    if (!pmcs::qol::cardUpgrades.load(std::memory_order_relaxed)) return;
    const uint32_t number = c->r[3];
    if (const int slot = upgrades::weaker_slot(c, number); slot >= 0) st16(upgrades::slot_at(slot), 0);
    c->r[3] = number;
}

extern "C" int pmcs_qol_shop_has_room(Cpu* c) {
    upgrades::g_asks = false;
    if (!pmcs::qol::cardUpgrades.load(std::memory_order_relaxed)) return 0;
    const uint32_t shop = c->r[31];
    const bool is_full = upgrades::full();
    const upgrades::Trade t = is_full ? upgrades::find_trade(c, shop) : upgrades::Trade{};
    const bool pays = t.slot < 0 || upgrades::can_pay(c, shop);
    if (t.slot >= 0 && pays) upgrades::ask_trade(c, t);
    c->r[3] = (!is_full || !pays) ? 1u : 0u;
    return 1;
}

extern "C" void pmcs_qol_shop_question(Cpu* c) {
    if (!upgrades::g_asks) return;
    const uint32_t window = c->r[29];
    if (!ok(window, upgrades::kWindowText + 4)) return;
    if (std::strcmp(reinterpret_cast<const char*>(mem::ptr(window + upgrades::kWindowMessage)), "PanelShop_PanelFull") != 0) return;
    static uint32_t textBuf = 0;
    if (!textBuf) textBuf = mem::host_alloc(2 * upgrades::kLongest);
    const size_t n = std::min<size_t>(upgrades::g_question.size(), upgrades::kLongest - 1);
    for (size_t i = 0; i < n; i++) st16(textBuf + static_cast<uint32_t>(2 * i), static_cast<uint16_t>(upgrades::g_question[i]));
    st16(textBuf + static_cast<uint32_t>(2 * n), 0);
    c->r[4] = textBuf;
}

extern "C" int pmcs_qol_shop_trades(Cpu* c) {
    if (!upgrades::g_asks) return 0;
    const uint32_t shop = c->r[31];
    const bool yes = upgrades::g_loads == state_epoch() && !guest_call(c, PMCS_ADDR_TALK_ANSWER, {ld32(kAddrTalk)});
    upgrades::g_asks = false;
    const upgrades::Trade t = (yes && upgrades::can_pay(c, shop)) ? upgrades::find_trade(c, shop) : upgrades::Trade{};
    if (t.slot < 0) return 0;
    guest_call(c, PMCS_ADDR_ADD_COINS, {upgrades::pouch(), t.coins});
    st16(upgrades::slot_at(t.slot), 0);
    return 1;
}

// ---- 3. Instant dialogue text hooks ----
extern "C" void pmcs_qol_text_starts(Cpu* c) {
    const unsigned ep = state_epoch();
    if (text::g_epoch != ep) {
        text::g_epoch = ep;
        text::reset();
    }
    const uint32_t win = c->r[29];
    if (!ok(win, text::kAtOnce + 4)) {
        text::g_writes = false;
        return;
    }
    text::g_writes = pmcs::qol::instantText.load(std::memory_order_relaxed) &&
                     !text::is_film_window(ld32(win + text::kWindow)) &&
                     ld_s16(win + text::kDelay) <= 1;
    text::g_spoke = false;
    text::g_time = 0;
    text::g_delay = 1;
    text::g_place = ld16(win + text::kPlace);
    if (text::g_writes) st8(win + text::kAtOnce, 1);
}

extern "C" void pmcs_qol_text_read(Cpu* c) {
    if (!text::g_writes) return;
    const uint32_t win = c->r[29];
    const uint32_t read = c->r[3];
    const int speed = ld_s16(win + text::kSpeed);
    const bool waits = ld8(kAddrWindows + ld32(win + text::kWindow) * text::kWindowSize + text::kWindowWaits) != 0;
    text::g_time += text::g_delay - 1;
    if (text::g_time && (read == text::kNextPage || read == text::kCloses ||
                         (!waits && (read == text::kEnd || read == text::kScript)))) {
        st16(win + text::kPlace, static_cast<uint16_t>(text::g_place));
        st16(win + text::kDelay, static_cast<uint16_t>(std::min(text::g_time + 1, text::kLongest)));
        st16(win + text::kSpeed, 1);
        st8(win + text::kAtOnce, 0);
        text::g_writes = false;
        c->r[3] = text::kNothing;
        c->r[7] = 1;
        return;
    }
    if (read == text::kButton || read == text::kPageButton || read == text::kQuestion ||
        read == text::kAnyButton || (waits && read == text::kEnd)) {
        st8(win + text::kWaits, ld8(win + text::kWaited));
    }
    if (read != text::kNewLine && (speed || (read != text::kLetter && read != text::kNothing))) text::g_time++;
    text::g_delay = std::max<int>(ld_s16(win + text::kDelay), 1);
    text::g_place = ld16(win + text::kPlace);
}

extern "C" void pmcs_qol_text_spoken(Cpu* c) {
    if (!text::g_writes) return;
    if (text::g_spoke) c->r[7] = 0;
    text::g_spoke = true;
}

// ---- 4. Intro movie skip hooks ----
extern "C" int pmcs_qol_intro_film(Cpu* c) {
    intro::g_fading = false;
    intro::g_fade_ms = 0;
    if (!pmcs::qol::introSkip.load(std::memory_order_relaxed)) return 0;
#ifdef PMCS_CNFE01
    if (pmcs::state::titleBootstrap.load(std::memory_order_relaxed)) return 0;
#endif
    const uint32_t scene = c->r[3];
    if (!ok(scene, intro::kPlayer + 4)) return 0;
    LOG("[qol] intro film skipped");
    st32(scene + intro::kFilm, intro::kEnds);
    st32(scene + intro::kNextPlace, intro::kLoads);
    return 1;
}

extern "C" int pmcs_qol_intro_film_key(Cpu* c) {
    if (!pmcs::qol::introSkip.load(std::memory_order_relaxed)) {
        intro::g_fading = false;
        return 0;
    }
    const uint32_t scene = c->r[3];
    if (ok(scene, intro::kPlayer + 4) && ld32(scene + intro::kNextPlace) == intro::kLoaded) {
        if (!intro::g_fading) {
            const uint32_t player = ld32(scene + intro::kPlayer);
            const uint32_t sound = ok(player, intro::kSound + 4) ? ld32(player + intro::kSound) : 0;
            if (ok(sound, intro::kVoices[1] + 4)) {
                for (uint32_t off : intro::kVoices) ax::set_voice_ve_delta(ld32(sound + off), intro::kFade);
            }
            intro::g_fading = true;
            intro::g_fade_ms = pmcs::monotonic_ms();
        } else if (pmcs::monotonic_ms() - intro::g_fade_ms >= 18) {
            LOG("[qol] intro film ended with audio fade");
            st32(scene + intro::kFilm, intro::kEnds);
            intro::g_fading = false;
        }
    }
    c->r[3] = 0;
    return 1;
}

// ---- 5. Optional Cheats QoL hooks ----
extern "C" void pmcs_qol_kamek_comes(Cpu* c) {
    if (pmcs::qol::cheatNoKamek.load(std::memory_order_relaxed)) c->r[3] = 0;
}

extern "C" void pmcs_qol_scraps_counted(Cpu* c) {
    const int m = pmcs::qol::cheatHammerScraps.load(std::memory_order_relaxed);
    if (m > 1) c->r[4] *= static_cast<uint32_t>(m);
}

extern "C" void pmcs_qol_spin_prices(Cpu* c) {
    if (!pmcs::qol::cheatFreeSpin.load(std::memory_order_relaxed)) return;
    if (!ok(c->r[3], spin::kNumbersSize)) return;
    static uint32_t freeBuf = 0;
    if (!freeBuf) freeBuf = mem::host_alloc(spin::kNumbersSize);
    for (uint32_t at = 0; at < spin::kNumbersSize; at += 4) {
        const bool zero = (at == spin::kSpinPrice || at == spin::kFacesPrice || at == spin::kSlowPrice);
        st32(freeBuf + at, zero ? 0u : ld32(c->r[3] + at));
    }
    c->r[3] = freeBuf;
}

extern "C" void pmcs_qol_spin_runs(Cpu* c) {
    const uint32_t s = c->r[29];
    pmcs::battle_spin_tick(s);
    if (!ok(s, spin::kSpinButtons + 4) || !ld8(s + spin::kButtonsReady)) return;
    const bool free = pmcs::qol::cheatFreeSpin.load(std::memory_order_relaxed);
    const unsigned ep = state_epoch();
    if (free == spin::g_shown_free && (!free || ep == spin::g_epoch)) return;
    spin::g_shown_free = free;
    spin::g_epoch = ep;
    const uint32_t btl_ui = ld32(kAddrBattleUi);
    if (!ok(btl_ui, spin::kBattleButtons + 4)) return;
    spin::show_prices(c, btl_ui + spin::kBattleButtons, s + spin::kSpinButtons);
}

extern "C" void pmcs_qol_huey_pays(Cpu* c) {
    if (pmcs::qol::cheatFreeSpin.load(std::memory_order_relaxed) && spin::is_spin_lesson())
        c->r[31] = spin::kHueysCoins;
}

// The original calls run unchanged when the switches are off.
extern "C" int pmcs_qol_first_strike(Cpu* c) {
    things::skippedBattle = false;
    if (!pmcs::qol::firstStrike) return 0;
    const auto people = ld32(0x100B5F00), battle = ld32(kAddrBattles);
    if (!ok(people, 172) || !ok(battle, 44) || !ok(ld32(people + 168), 4)) return 0;
    const auto start = ld32(people + 160);
    if (start != 1 && start != 2) return 0;
    Cpu tmp = *c;
    const auto enemy = guest_call(&tmp, PMCS_ADDR_BATTLE_ENEMY, {people});
    if (!ok(enemy, 4)) return 0;
    const auto set = guest_call(&tmp, PMCS_ADDR_BATTLE_SET, {enemy});
    if (!ok(set, 20)) return 0;
    const auto music = ld32(set + 16);
    if (music && (things::name(music).empty() || things::name(music).starts_with("BOSS_"))) return 0;
    st32(battle + 40, 1);
    // A skipped encounter never refills the reward list. Invalidate the
    // previous draw before the field collects the current victory's loot.
    st32(0x100B33D8, ~0u);
    things::skippedBattle = true;
    return 1;
}

extern "C" void pmcs_qol_skip_battle(Cpu* c) {
    if (!things::skippedBattle) return;
    things::skippedBattle = false;
    Cpu tmp = *c;
    for (unsigned on : {1u, 0u}) guest_call(&tmp, PMCS_ADDR_HOLD_PLACE, {on, 64});
}

extern "C" int pmcs_qol_stock() { return pmcs::qol::fullShop.load(); }
extern "C" int pmcs_qol_copies() { return pmcs::qol::unlimitedThings.load(); }
extern "C" uint32_t pmcs_qol_weapon(uint32_t p) {
    if (!pmcs::qol::replicas) return p;
    const auto id = things::name(p);
    if (!id.starts_with("ROBJ_SAMPLE_")) return p;
    static thread_local const uint32_t key = mem::host_alloc(64);
    mem::write_cstr(key, "ROBJ_" + std::string(id.substr(12)), 64);
    return key;
}
extern "C" uint32_t pmcs_qol_cutout_marks(uint32_t marks) {
    return pmcs::qol::replicas ? marks & ~0x80u : marks;
}
extern "C" void pmcs_qol_cutout_card(Cpu* c) {
    if (pmcs::qol::replicas) c->r[3] = things::original(c, c->r[3], false);
}
extern "C" void pmcs_qol_squeezed(uint32_t key) {
    const auto flag = things::name(key);
    if (flag.starts_with("GF_REAL_")) things::squeezed.emplace(flag.substr(8));
}
extern "C" void pmcs_qol_room_changed() { things::squeezed.clear(); }
extern "C" void pmcs_qol_thing_query(Cpu* c, uint32_t key, int flag) {
    if (!c->r[3] || !pmcs::qol::unlimitedThings) return;
    auto id = things::name(key);
    const std::string_view prefix = flag ? "GF_REAL_" : id.starts_with("REAL_") ? "REAL_" : "PNL_";
    if (!id.starts_with(prefix)) return;
    id.remove_prefix(prefix.size());
    const auto fn = things::script(c);
    if (fn == "TalkO4_Peddler") c->r[3] = 0;
    else if (!things::squeezed.contains(id) &&
             (fn == "item_real_obj_init" || fn == "is_droppable_tarai" || fn == "can_appear_mirror_ball" ||
              fn == "InitRobj" || fn == "Init_WasherGetEvent" || fn == "GimmickInit"))
        c->r[3] = 0;
}
extern "C" void pmcs_qol_replica_taken(Cpu* c, uint32_t item) {
    if (!pmcs::qol::unlimitedThings) return;
    Cpu tmp = *c;
    c->r[3] = !guest_call(&tmp, PMCS_ADDR_REPLICA_OK, {item});
}
extern "C" uint32_t pmcs_qol_spin_card(Cpu* c, uint32_t item) {
    if (!pmcs::qol::spinThings || spin::is_spin_lesson()) return item;
    return things::original(c, item, true);
}
extern "C" int pmcs_qol_skip_replica(Cpu* c, uint32_t item) {
    return !pmcs::qol::unlimitedThings && pmcs_qol_spin_card(c, item) == item;
}
