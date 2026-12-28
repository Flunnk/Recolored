// Link with pmcs_qol.cpp. Synthetic guest data only.
#include "runtime.h"
#include "pmcs_addrs.h"
#include "pmcs_qol.h"
#include <cassert>
#include <cstring>
#include <windows.h>

extern "C" unsigned pmcs_qol_weapon(unsigned);
extern "C" unsigned pmcs_qol_cutout_marks(unsigned);
extern "C" void pmcs_qol_cutout_card(Cpu*);
extern "C" unsigned pmcs_qol_spin_card(Cpu*, unsigned);
extern "C" int pmcs_qol_stock();
extern "C" int pmcs_qol_first_strike(Cpu*);
extern "C" void pmcs_qol_skip_battle(Cpu*);
unsigned holdCalls = 0;
extern "C" int pmcs_qol_skip_replica(Cpu*, unsigned);
extern "C" void pmcs_qol_squeezed(unsigned);
extern "C" void pmcs_qol_room_changed();
extern "C" void pmcs_qol_thing_query(Cpu*, unsigned, int);

constexpr unsigned base = 0x10000000, item = base + 256, real = item + 128, key = real + 128;
constexpr unsigned run = base + 0x3000, ctx = run + 128, fn = ctx + 128, script = fn + 128;
void log_msg(const char*, ...) {}
uint32_t console_language() { return 1; }
namespace ax { void set_voice_ve_delta(uint32_t, int16_t) {} }
uint32_t mem::host_alloc(uint32_t size, uint32_t) {
    static unsigned at = base + 0x4000;
    at += size;
    return at - size;
}
std::string mem::read_cstr(uint32_t p) { return reinterpret_cast<char*>(ptr(p)); }
void mem::write_cstr(uint32_t p, const std::string& s, uint32_t size) {
    assert(s.size() < size);
    std::memcpy(ptr(p), s.c_str(), s.size() + 1);
}
uint32_t guest_call(Cpu* c, uint32_t addr, std::initializer_list<uint32_t> args) {
    c->r[8] = 12345; // extra lookups must leave the caller's registers alone
    if (addr == PMCS_ADDR_SCRIPT_RUN) return run;
    if (addr == PMCS_ADDR_BATTLE_ENEMY) return ctx;
    if (addr == PMCS_ADDR_BATTLE_SET) return fn;
    if (addr == PMCS_ADDR_HOLD_PLACE) {
        assert(*args.begin() == 1 - holdCalls && args.begin()[1] == 64);
        ++holdCalls;
        return 0;
    }
    assert(addr == PMCS_ADDR_FIND_ITEM);
    return mem::read_cstr(*args.begin()) == "PNL_FAN" ? real : 0;
}
int main() {
    using namespace pmcs::qol;
    assert(VirtualAlloc(mem::ptr(base), 0x100000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == mem::ptr(base));
    Cpu c{};
    for (const auto& o : cardOptions) assert(!o.value->load());
    assert(!pmcs_qol_stock());
    fullShop = true;
    assert(pmcs_qol_stock());
    mem::write_cstr(key, "ROBJ_SAMPLE_FAN", 64);
    assert(pmcs_qol_weapon(key) == key && pmcs_qol_cutout_marks(0x81) == 0x81);
    replicas = true;
    assert(mem::read_cstr(pmcs_qol_weapon(key)) == "ROBJ_FAN");
    assert(pmcs_qol_cutout_marks(0x81) == 1);
    mem::write_cstr(key, "PNL_SMPL_FAN_100", 64);
    st32(item, key);
    st32(real + 80, 42);
    c.r[3] = item;
    pmcs_qol_cutout_card(&c);
    assert(c.r[3] == real && c.r[8] == 0);
    assert(pmcs_qol_spin_card(&c, item) == item);
    spinThings = true;
    const unsigned ui = base + 0x1000, hand = ui + 2048, card = hand + 16;
    st32(0x100B5F44, ui);
    st32(ui + 1644, hand);
    st32(ui + 1648, hand);
    assert(pmcs_qol_spin_card(&c, item) == real && !pmcs_qol_skip_replica(&c, item));
    st32(ui + 1648, hand + 4);
    st32(hand, card);
    st32(card + 224, 42);
    assert(pmcs_qol_skip_replica(&c, item) && pmcs_qol_spin_card(&c, item) == item);
    unlimitedThings = true;
    assert(pmcs_qol_spin_card(&c, item) == real);
    st32(0x100B5F40, ui);
    st32(ui + 0x90, ui + 256);
    st32(ui + 256 + 0x354, script);
    mem::write_cstr(script, "btl/event/as_btl_event_tn_ba_01", 64);
    assert(pmcs_qol_spin_card(&c, item) == item);
    st32(0x100B5F3C, ui);
    st32(run, ctx);
    st32(ctx + 24, fn);
    st32(fn + 48, script);
    mem::write_cstr(key, "GF_REAL_FAN", 64);
    mem::write_cstr(script, "item_real_obj_init", 64);
    st32(fn + 44, 18);
    auto taken = [&] { c.r[3] = 1; pmcs_qol_thing_query(&c, key, 1); return c.r[3]; };
    assert(!taken());
    pmcs_qol_squeezed(key);
    assert(taken());
    pmcs_qol_room_changed();
    assert(!taken());
    unlimitedThings = false;
    assert(taken() && c.r[8] == 0);
    st32(0x100B5F00, ui);
    st32(ui + 168, ctx);
    st32(ui + 160, 1);
    st32(fn + 16, script);
    st32(0x100B33D8, 42);
    assert(!pmcs_qol_first_strike(&c));
    firstStrike = true;
    mem::write_cstr(script, "BOSS_TEST", 64);
    assert(!pmcs_qol_first_strike(&c) && ld32(0x100B33D8) == 42);
    pmcs_qol_skip_battle(&c);
    assert(!holdCalls);
    mem::write_cstr(script, "NORMAL", 64);
    st32(ui + 160, 0);
    assert(!pmcs_qol_first_strike(&c));
    st32(ui + 160, 2);
    assert(pmcs_qol_first_strike(&c));
    assert(ld32(0x100B33D8) == ~0u && ld32(ui + 40) == 1);
    pmcs_qol_skip_battle(&c);
    pmcs_qol_skip_battle(&c);
    assert(holdCalls == 2 && c.r[8] == 0);
}
