// Integration harness only. Link a separate test exe with --wrap=pmcs_savestate_tick.
// Use WWHD_HIDDEN_WINDOWS=1, WWHD_NO_HOST_INPUT=1 and a disposable user and save dir.
#include "runtime.h"
#include "pmcs_state.h"
#include "pmcs_stage.h"
#include "overlay/hostui.h"
#include "gfx/renderer.h"
#include <cstdlib>
extern "C" void __real_pmcs_savestate_tick(Cpu*);
extern "C" void __wrap_pmcs_savestate_tick(Cpu* c) {
    __real_pmcs_savestate_tick(c);
    static unsigned calls=0, stable=0, phase=0, failures=0, after=0;
    static uint32_t savedStep=0, beforeLoad=0;
    static int slot=1;
    ++calls;
    if (calls==1 && getenv("WWHD_NO_HOST_INPUT")) hostui::set("skipIntroMovie","1");
    if (calls==1 || calls%300==0) {
        auto field=ld32(0x100b5eec);
        LOG("[state-test] calls=%u frame=%llu lr=%08X main=%d current=%d generation=%u field=%08X mode=%u ready=%d movie=%d",
            calls,(unsigned long long)render::frame_count(),c->lr,int(c->main_thread),c==threads::current(),
            pmcs::fieldGeneration.load(),field,field?ld32(field+0x38):0,ss::in_gameplay(),pmcs::state::movie.load());
    }
    if (!ss::in_gameplay()) {stable=0;return;}
    ++stable;
    if (stable<12 || calls<after || failures>=4) return;
    if (!phase) {
        phase=1;
        savedStep=ld32(0x100b5f94)+1;
        ss::request_save(slot,[](bool ok,const std::string& why){
            LOG("[state-test] slot=%d save=%d %s",slot,ok,why.c_str());
            if (ok && !ss::slot_info(slot).compatible) {
                LOG("[state-test] FAIL: missing receipt");
                phase=5;
                return;
            }
            phase=ok?2:0; after=calls+30;
            if (!ok) ++failures;
        });
    } else if (phase==2) {
        phase=3;
        beforeLoad=ld32(0x100b5f94);
        ss::request_load(slot,[](bool ok,const std::string& why){
            const auto step=ld32(0x100b5f94);
            LOG("[state-test] slot=%d load=%d %s requested=%u before=%u restored=%u",slot,ok,why.c_str(),savedStep,beforeLoad,step);
            if (ok && (step<savedStep || step>=beforeLoad || step!=ss::last_load_counter())) {
                LOG("[state-test] FAIL: counter mismatch");
                phase=5;
                return;
            }
            phase=ok?4:2; after=calls+60;
            if (!ok) ++failures;
        });
    } else if (phase==4) {
        LOG("[state-test] slot=%d continued 60 updates after restore",slot);
        if (slot==ss::kSlots) {
            LOG("[state-test] PASS: all slots");
            phase=5;
        } else {
            ++slot;
            phase=0;
            failures=0;
        }
    }
}
