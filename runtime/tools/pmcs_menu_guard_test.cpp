// Link with pmcs_controls.cpp. Real VPAD wrapper and menu hooks, synthetic guest memory.
#include "runtime.h"
#include "input.h"
#include "gfx/renderer.h"
#include "overlay/hostui.h"
#include "pmcs_controls.h"
#include "pmcs_menu_pad.h"
#include <cassert>
#include <windows.h>
#ifdef NDEBUG
#error "Build this regression with assertions enabled"
#endif
extern "C" void __wrap_imp_vpad_VPADRead(Cpu*);
extern "C" int pmcs_menu_request();
extern "C" void pmcs_world_request(Cpu*, unsigned);
extern "C" void __real_imp_vpad_VPADRead(Cpu* c) { c->r[3] = 1; }
bool hostui::get(const char*, std::string&) { return false; }
void hostui::set(const char*, const std::string&) {}
bool pmcs::shop_input(unsigned) { return false; }
void pmcs::menupad::reset() {}
bool pmcs::menupad::step_gallery(Cpu*, unsigned) { return false; }
bool pmcs::menupad::step_help(unsigned, unsigned) { return false; }

static uint64_t tick = 1;
bool g_trace_hle = false;
uint64_t render::frame_count() { return tick; }
void log_msg(const char*, ...) {}

int main() {
    constexpr unsigned base = 0x10000000, menu = base + 256, talk = base + 512,
        handle = base + 768, win = base + 1024, mgr = base + 0x3000,
        list = mgr + 32, entry = list + 32, actor = entry + 32, field = base + 0x6000;
    assert(VirtualAlloc(mem::ptr(base), 0x100000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == mem::ptr(base));
    st32(0x100b5f6c, menu);
    st32(0x100b5f7c, talk);
    st32(talk + 16, talk + 16);
    st32(talk + 24, handle);
    st32(handle + 4, win);
    st32(0x100b5ef0, mgr);
    st32(mgr + 12, list);
    st32(list, entry);
    st32(entry + 4, actor);
    st32(actor + 0x520, 1);
    st32(0x100b5eec, field);
    st8(field + 0x54, 1);
    st32(field + 0x38, 11);
    Cpu cpu{};
    auto press = [&] {
        constexpr unsigned status = base + 0x8000;
        cpu.r[4] = status;
        st32(status, input::kPlus);
        st32(status + 4, input::kPlus);
        __wrap_imp_vpad_VPADRead(&cpu);
    };
    auto fieldPress = [&] { press(); return pmcs_menu_request(); };
    auto worldPoll = [&] {
        cpu.r[3] = 0;
        pmcs_world_request(&cpu, 0);
        return cpu.r[3];
    };
    assert(fieldPress());
    for (int round = 0; round < 1000; ++round) {
        tick += 120;
        press();
        st32(win + 0x1910, 1);
        st8(win + 0x1930, round & 1); // may remain set after a dialogue ends
        assert(!pmcs_menu_request()); // scene began between VPAD and the field update
        for (unsigned s = 1; s < 14; ++s) {
            st32(win + 0x1910, s);
            assert(!fieldPress());
        }
        press();
        st32(win + 0x1910, (round & 2) ? 14 : 0);
        assert(!pmcs_menu_request()); // no queued press from dialogue
        assert(fieldPress() && !pmcs_menu_request());

        // World map has its own input poll and must recover too.
        st32(field + 56, 0);
        assert(!worldPoll());
        st32(win + 0x1910, 5);
        press();
        assert(!worldPoll());
        st32(win + 0x1910, (round & 2) ? 0 : 14);
        assert(!worldPoll());
        press();
        assert(worldPoll() && !worldPoll());
        st32(field + 56, 11);
    }
    tick += 120;
    st32(talk + 16, entry);
    assert(!fieldPress());
    st32(talk + 16, talk + 16);
    st32(actor + 0x97c, 0x20);
    assert(!fieldPress());
    st32(actor + 0x97c, 0);
    st32(actor + 0xc58, 4);
    assert(!fieldPress());
    st32(actor + 0xc58, 0);
    st8(field + 0x55, 1);
    press();
    st8(field + 0x55, 0);
    assert(!pmcs_menu_request());
    assert(fieldPress());
    std::puts("Menu gate: 1000 field/map cycles and cutscene locks passed.");
}
