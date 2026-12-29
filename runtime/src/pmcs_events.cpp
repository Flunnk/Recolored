#include "runtime.h"
#include "pmcs_addrs.h"
#include "pmcs_pacing.h"
#include "pmcs_ticks.h"
#include "pmcs_stage.h"
#include "pmcs_state.h"
#include "pmcs_controls.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <atomic>
#include <cstring>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>
#include <string_view>
#include "gfx/renderer.h"

extern "C" void PMCS_FN_PROJ_XZ(Cpu*); // native X/Z projection used by item movement


namespace {
struct Battle {
    unsigned owner{};
    int start{}, before{}, bonus{};
    bool perfect{}, paid{};
};
Battle battle;
struct CardFlight {
    float x,y,z;
    unsigned data;
    uint64_t ms;
    bool rose{}, bonus{};
    float landingX{};
};
thread_local std::unordered_map<unsigned,CardFlight> flights;
thread_local uint64_t lastRewardMs{};
thread_local unsigned rewardLane{};
struct Settlement {
    unsigned player{};
    int start{}, end{}, bonus{};
    uint64_t ms{};
    bool returned{}, transaction{};
} pending;

int coins() {
    const auto player=ld32(0x100b5f54);
    return player ? int(ld32(player+0xfc)) : 0;
}
}

extern "C" void pmcs_battle_start(Cpu*, unsigned owner) {
    pending={};
    battle={owner,coins()};
    pmcs::on_battle_start();
    LOG("[Kampf] Start | Muenzen %d",battle.start);
}
extern "C" void pmcs_battle_end(Cpu*, unsigned owner) {
    if (!battle.owner || owner!=battle.owner) return;
    const int end=coins();
    LOG("[Kampf] Ende | Muenzen %d -> %d (%+d) | Perfekt %s | Bonus %+d",
        battle.start,end,end-battle.start,battle.perfect?"ja":"nein",battle.bonus);
    pending={ld32(0x100b5f54),battle.start,end,battle.perfect?battle.bonus:0,pmcs::monotonic_ms()};
    battle={};
}

// Ordinary credits and debits always take precedence over a stale battle snapshot.
extern "C" void pmcs_wallet_change(Cpu* c, unsigned value) {
    if (!pending.player || c->r[3]!=pending.player || value==ld32(pending.player+0xfc)) return;
    pending.transaction=true;
    LOG("[Muenzen] Buchung beim Uebergang %u -> %u",ld32(pending.player+0xfc),value);
}
extern "C" void pmcs_wallet_snapshot(Cpu* c, unsigned player) {
    if (!pending.player || player!=pending.player) return;
    LOG("[Muenzen] Statuskopie %u -> %u | Frame %llu",ld32(player+0xfc),c->r[7],
        (unsigned long long)render::frame_count());
}

static bool verify_wallet(const char* stage) {
    if (!pending.player) return false;
    const auto nowMs=pmcs::monotonic_ms();
    const auto frame=render::frame_count();
    if (pending.player!=ld32(0x100b5f54) || nowMs-pending.ms>20000) {
        LOG("[Oberwelt] %s | Spielerwechsel oder Zeitlimit | Speicher %d",stage,coins());
        pending={};
        return false;
    }
    const int actual=coins();
    // Restore the balance only, without rerunning the reward/statistics callback.
    if (!pending.transaction && pending.bonus>0 && actual==pending.end-pending.bonus)
        st32(pending.player+0xfc,pending.end);
    else if (actual!=pending.end)
        pending.transaction=true;
    LOG("[Oberwelt] %s | Kampfende %d | Speicher %d | Korrektur %+d | verifiziert %d (%+d) | Frame %llu",
        stage,pending.end,actual,coins()-actual,coins(),coins()-pending.start,(unsigned long long)frame);
    return true;
}
extern "C" void pmcs_field_return(Cpu*, unsigned) {
    if (verify_wallet("FadeBtl -> Fld")) pending.returned=true;
}
extern "C" void pmcs_field_hud(Cpu*, unsigned hud) {
    if (!pending.player || !hud) return;
    // The field HUD can still tick underneath the closing battle fade (~3 s).
    if (!pending.returned && pmcs::monotonic_ms()-pending.ms<3000) return;
    if (!verify_wallet("Fld HUD")) return;
    const int shown=int(ld32(hud+0xc));
    if (pending.bonus>0 && !pending.transaction && coins()==pending.end && shown<coins())
        st32(hud+0xc,coins());
    LOG("[Oberwelt] Muenzen %d | Anzeige %d -> %u",coins(),shown,ld32(hud+0xc));
    pending={};
}
extern "C" void pmcs_perfect(Cpu*, unsigned perfect) {
    battle.perfect=perfect!=0;
}
extern "C" void pmcs_bonus_begin(Cpu*, unsigned) {
    battle.before=coins();
}
extern "C" void pmcs_bonus_end(Cpu*, unsigned amount) {
    const int delta=coins()-battle.before;
    battle.paid=true;
    battle.bonus+=delta;
    LOG("[Kampf] %s | vorgesehen %u | Muenzen %d -> %d (%+d)",
        battle.perfect?"PERFEKT":"Zusatzbonus",amount,battle.before,coins(),delta);
}
extern "C" int pmcs_bonus_paid(unsigned owner) {
    return battle.owner==owner && battle.paid;
}

extern "C" void pmcs_item(Cpu* c, unsigned item) {
    flights.erase(item); // item pool slots are recycled
    const unsigned params=c->r[31];
    // FromType_Block=1 (10076508). Use the resolved ID after random item
    // selection, leaving the spawn request and shared physics tables intact.
    if (ld32(params+0x2c)!=1) return;
    const auto data=ld32(item+0x9a4);
    if (!data || !ld32(data)) return;
    const auto id=mem::read_cstr(ld32(data));
    const float speed=ldf32(item+0x350);
    float adjusted=speed;
    const auto nowMs=pmcs::monotonic_ms();
    if (id.starts_with("PNL_") && pmcs::bonusRoom.load()) {
        // The slot game can award up to five cards in one burst. The
        // random spawn X values can coincide, so reserve separate lanes.
        constexpr float lanes[]{0.f,-4.5f,4.5f,-9.f,9.f};
        // Rewards spawn a few ticks apart, sometimes after the first apex (~1 s window).
        if (nowMs-lastRewardMs>1000) rewardLane=0;
        lastRewardMs=nowMs;
        adjusted=0;
        stf32(item+0x350,0.f);
        flights[item]={float(ldf32(params+12)),float(ldf32(params+16)),float(ldf32(params+20)),
                       data,nowMs,false,true,lanes[rewardLane++%std::size(lanes)]};
    } else if (id.starts_with("PNL_") && std::isfinite(speed)) {
        const auto launch = pmcs::block_card_launch(speed);
        adjusted = launch.speed;
        stf32(item + 0x350, launch.speed);
        float angle = ldf32(item + 0x354);
        if (launch.flipAngle && std::isfinite(angle)) {
            angle = std::fmod(angle + 180.0f, 360.0f);
            if (angle < 0.0f) angle += 360.0f;
            stf32(item + 0x354, angle);
        }
        Cpu move = *c;
        move.r[1] -= 0x60;
        move.r[3] = item + 0x288;
        move.r[4] = item + 0x290;
        move.f[1].ps0 = launch.nudge;
        move.f[2].ps0 = ldf32(item + 0x354);
        PMCS_FN_PROJ_XZ(&move);
        flights[item] = {float(ldf32(params + 12)), float(ldf32(params + 16)), float(ldf32(params + 20)), data, nowMs};
    }
    LOG("[Block] %s | Position %.2f %.2f %.2f | Tempo %.3f -> %.3f",id.c_str(),
        ldf32(item+0x288),ldf32(item+0x28c),ldf32(item+0x290),speed,adjusted);
}
// Immediately after the native vertical integrator, before collision and X/Z motion.
extern "C" void pmcs_card_step(Cpu* c, unsigned item) {
    const auto it=flights.find(item);
    if (it==flights.end()) return;
    auto& flight=it->second;
    if (pmcs::monotonic_ms()-flight.ms>8000 || ld32(item+0x9a4)!=flight.data) {
        flights.erase(it);
        return;
    }
    const float y=ldf32(item+0x28c);
    if (c->f[1].ps0>y) {
        flight.rose=true;
        return;
    }
    if (!flight.rose || y<=flight.y) return;
    // A diagonal exit must clear at least one full side, including the card collider.
    // The block row is centred at Z=0. Measure from its front clearance, not the
    // randomized spawn (already up to Z=10), which can overshoot the floor.
    const auto push = pmcs::block_card_push(ldf32(item + 0x288), ldf32(item + 0x290),
                                            flight.x, flight.z, flight.bonus, flight.landingX);
    if (push.shouldPush) {
        // Keep the swept collision history (prev/prev2 -> curr) outside the block's XZ bounds
        // without altering Y history used by vertical floor/apex checks.
        stf32(item + 0x288, push.targetX);
        stf32(item + 0x294, push.targetX);
        stf32(item + 0x2a0, push.targetX);
        stf32(item + 0x290, push.targetZ);
        stf32(item + 0x29c, push.targetZ);
        stf32(item + 0x2a8, push.targetZ);
        const auto gravity = ld32(item + 0x950);
        if (gravity && ldf32(gravity + 4) > -.08f) stf32(gravity + 4, -.08f);
        c->f[1].ps0 = std::min(c->f[1].ps0, double(y - .08f));
        LOG("[Block] Scheitelpunkt | Abstand %.2f -> %.2f | Fall ab %.2f %.2f %.2f",
            push.distance, push.targetDistance, push.targetX, y, push.targetZ);
    }
    flights.erase(it);
}

extern "C" void pmcs_expired_item(Cpu*, unsigned handle) {
    LOG("[Item] GetPos | Handle %08X:%08X:%08X abgelaufen | Aufruf 02516868 | Frame %llu",
        ld32(handle),ld32(handle+4),ld32(handle+8),(unsigned long long)render::frame_count());
}
// All three BonusDoor panels are driven by the script's Mobj SetAnimeFrame.
// Keep the script and the hit test on the same clock. A Wii U swap interval
// is measured in 60 Hz ticks, independent of the desktop refresh rate.
extern "C" void imp_gx2_GX2SetSwapInterval(Cpu*);
namespace {
std::atomic<unsigned> doorObject{}, doorLease{};
std::atomic<uint64_t> doorUntilMs{};
unsigned requestedInterval=1;
bool pacingDoor=false;
thread_local pmcs::WheelSequenceClock wheelSequence;

// AngelScript stores short names inline and longer ones out of line.
std::string_view script_string(unsigned addr) {
    if (addr < mem::kMem2Start || addr > mem::kMem2End - 16) return {};
    const unsigned len = ld32(addr);
    if (!len || len > 96) return {};
    const unsigned name = len <= 11 ? addr + 4 : ld32(addr + 4);
    if (name < mem::kMem2Start || name > mem::kMem2End - len) return {};
    return {reinterpret_cast<const char*>(mem::ptr(name)), len};
}

unsigned field_script_function(unsigned context) {
    if (context < mem::kMem2Start || context > mem::kMem2End - 12) return 0;
    const unsigned fn = ld32(context + 8);
    return fn >= mem::kMem2Start && fn <= mem::kMem2End - 0x40 ? fn : 0;
}
}

// Kept exported for existing generated code. R2_KinopioBoots water wheel
// sequences now run at native FPS via pmcs_wheel_wait synchronization.
extern "C" void pmcs_wheel_dispatch(Cpu*) {}
extern "C" void pmcs_door_material(Cpu* c, unsigned object) {
    // SetTextureByMaterial: match the six face prefixes in as_mobj_bonusdoor.
    const auto mat=c->r[3];
    if (!object || !mat) return;
    const auto material=mem::read_cstr(mat);
    if (material.starts_with("Mt_Top_Front_") || material.starts_with("Mt_Top_Back_") ||
        material.starts_with("Mt_Center_Front_") || material.starts_with("Mt_Center_Back_") ||
        material.starts_with("Mt_Bottom_Front_") || material.starts_with("Mt_Bottom_Back_")) {
        doorObject.store(object);
        doorUntilMs.store(pmcs::monotonic_ms()+20000);
    }
}
extern "C" void pmcs_door_animation(Cpu* c, unsigned object) {
    if (!object) return;
    // The object's inline name is the one returned by Mobj::GetName (024BB00C).
    const char* raw=(const char*)mem::ptr(object+0x1ec);
    const std::string_view name(raw,strnlen(raw,64));
    if (object!=doorObject.load() || pmcs::monotonic_ms()>doorUntilMs.load()) {
        if (name.find("Door_Bonus")==name.npos && name.find("BonusDoor")==name.npos &&
            name.find("bonus_door")==name.npos && name.find("bonusdoor")==name.npos) return;
    }
    // Ignore repeated writes of a stationary pose. Track the three indices separately.
    struct Track { unsigned object{},index{}; double value{}; };
    static thread_local Track tracks[16];
    static thread_local unsigned epoch=0;
    if (epoch!=pmcs::state::generation) {
        epoch=pmcs::state::generation;
        for (auto& track : tracks) track={};
    }
    const unsigned idx=c->r[30];
    auto& t=tracks[idx%16];
    const double value=c->f[31].ps0;
    if (t.object==object && t.index==idx && value!=t.value)
        doorLease.store(unsigned(std::max<uint64_t>(4,pmcs::frames_from_30hz(4))));
    t={object,idx,value};
}
// Express update delta in 60 Hz units (2.0 at 30 Hz, 1.0 at 60 Hz, 0.5 at 120 Hz...).
// Tracks true wall-clock elapsed time with residual error compensation so running
// slightly below a high target (e.g. 72 fps at 90 target) stays at 100.0% real-time
// speed instead of drifting into slow motion, while still snapping cleanly during
// steady pacing and discarding load pauses (>150 ms).
static void party_dbg_heartbeat(double delta60, int target);

// Paint Splash v0.7.2 real60.cpp (MPL-2.0) identified these field
// updates. Use measured 60 Hz units here, including non-integer steps.
namespace {
struct FieldSpeed {
    pmcs::FieldSpeedCarry carry;
    unsigned timer{}, generation{}, field{};
    float restore{};
    bool lent{};
};
thread_local FieldSpeed speedChange;

void apply_field_speed(unsigned timer, float delta) {
    auto& s = speedChange;
    if (timer != s.timer || s.generation != pmcs::state::generation ||
        s.field != pmcs::fieldGeneration || pmcs::effective_guest_fps() == 30) {
        s = {};
        return;
    }
    if (s.carry.remaining <= 0) return;
    s.restore = ldf32(timer + 0x84);
    stf32(timer + 0x84, s.carry.advance(s.restore, delta));
    s.lent = true;
}
}

extern "C" void pmcs_field_speed(unsigned timer) {
    if (pmcs::effective_guest_fps() == 30) return;
    auto& s = speedChange;
    if (timer != s.timer || s.generation != pmcs::state::generation || s.field != pmcs::fieldGeneration)
        s = {{}, timer, pmcs::state::generation.load(), pmcs::fieldGeneration.load()};
    s.carry.record(ldf32(timer + 0x84), pmcs::currentDelta.load());
}

extern "C" void pmcs_field_speed_done(unsigned timer) {
    auto& s = speedChange;
    if (s.lent && timer == s.timer) stf32(timer + 0x84, s.restore);
    s.lent = false;
}

extern "C" int pmcs_ignore_floor(unsigned item) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30) return 0;
    bool tracked = false;
    bool rose = false;
    float spawnY = 0.0f;
    if (const auto it = flights.find(item); it != flights.end()) {
        const auto& flight = it->second;
        if (pmcs::monotonic_ms() - flight.ms <= 8000 && ld32(item + 0x9a4) == flight.data) {
            tracked = true;
            rose = flight.rose;
            spawnY = flight.y;
        }
    }
    // A bouncing ? block can overtake its pickup on the first partial frame or across a hitch.
    return pmcs::ignore_block_floor(true, pmcs::currentDelta.load(),
                                    ldf32(item + 0x28c), ldf32(item + 0x2a4),
                                    tracked, rose, spawnY) ? 1 : 0;
}

extern "C" float pmcs_ride_turn(unsigned ride, float original) {
    if (!pmcs::native_mode()) return original;
    return pmcs::ride_turn(ldf32(ride + 12), ldf32(ride + 16), original, pmcs::currentDelta.load() * 0.5f);
}

extern "C" void pmcs_frame_delta(Cpu* c,unsigned timer) {
    using Clock=std::chrono::steady_clock;
    static thread_local Clock::time_point last{};
    static thread_local int lastTarget=-1;
    static thread_local double residual=0.0;
    static thread_local Clock::time_point statStart{};
    static thread_local double statLogicalSec=0.0;
    static thread_local double statWallSec=0.0;
    static thread_local unsigned epoch=0;
    if (epoch!=pmcs::state::generation) {
        epoch=pmcs::state::generation;
        last={}; lastTarget=-1; statStart={};
        residual=statLogicalSec=statWallSec=0;
    }
    const auto now=Clock::now();
    pmcs::wheelSequence30.store(false, std::memory_order_relaxed);
    const int target=pmcs::effective_guest_fps();
    if (target!=lastTarget) {
        residual=0.0;
        lastTarget=target;
    }
    double measuredSecs=0.0;
    bool validSpan=false;
    if (last.time_since_epoch().count()!=0) {
        measuredSecs=std::chrono::duration<double>(now-last).count();
        if (measuredSecs>0.0002 && measuredSecs<0.15) validSpan=true;
        else residual=0.0; // load pause or hitch: drop accumulated error cleanly
    }
    double delta=2.0;
    if (!pmcs::native_mode() || target==30) {
        delta=2.0;
        residual=0.0;
    } else {
        const double ideal=target>0 ? (60.0/double(target)) : 1.0;
        const double measured=validSpan ? (measuredSecs*60.0) : ideal;
        if (target>0 && std::abs(measured-ideal)<=ideal*0.025 && std::abs(residual)<=ideal*0.08) {
            // Steady pacing right on target: emit exact nominal step and fold tiny jitter into residual.
            delta=ideal;
            residual=std::clamp(residual+(measured-ideal),-ideal*0.5,ideal*0.5);
        } else {
            // Below target, unlocked, or uneven pacing: apply measured time + gentle residual correction.
            const double corr=std::clamp(residual,-0.15,0.15);
            delta=std::clamp(measured+corr,0.02,4.0);
            residual=std::clamp(residual+(measured-delta),-0.5,0.5);
        }
    }
    last=now;
    pmcs::currentDelta.store(float(delta),std::memory_order_relaxed);
    pmcs::totalDelta60.store(pmcs::totalDelta60.load(std::memory_order_relaxed)+delta,std::memory_order_relaxed);
    pmcs::logicTicks.fetch_add(1,std::memory_order_relaxed);
    party_dbg_heartbeat(delta,target);
    if (statStart.time_since_epoch().count()==0) statStart=now;
    if (validSpan) {
        statLogicalSec+=delta/60.0;
        statWallSec+=measuredSecs;
    }
    if (std::chrono::duration<double>(now-statStart).count()>=0.5) {
        if (statWallSec>0.05) {
            const float pct=float(std::clamp(100.0*statLogicalSec/statWallSec,0.0,400.0));
            pmcs::simSpeedPct.store(pct,std::memory_order_relaxed);
        }
        statStart=now;
        statLogicalSec=0.0;
        statWallSec=0.0;
    }
    apply_field_speed(timer, float(delta));
    c->f[12].ps0=delta;
}

// Current 30 Hz logical step (1.0 @ 30fps, 0.5 @ 60fps, 0.333 @ 90fps, 0.25 @ 120fps, 0.125 @ 240fps).
extern "C" float pmcs_delta30() {
    if (!pmcs::native_mode()) return 1.0f;
    return std::clamp(pmcs::currentDelta.load(std::memory_order_relaxed)*0.5f, 0.01f, 2.0f);
}

// Smooth native-FPS linear interpolation for WindRotTbl lookup (f_022ADD0C USA / 0x022ADD98 EUR).
// Returns 0 at 30 FPS / non-native mode so original Wii U lookup runs bit-identically.
extern "C" int pmcs_wind_sample(uint32_t out_addr, uint32_t phase_addr, uint32_t tbl_addr) {
    if (!pmcs::native_mode()) return 0;
    if (pmcs_delta30() >= 0.999f) return 0;
    const uint32_t len = ld32(tbl_addr + 8u);
    const uint32_t entries = ld32(tbl_addr + 4u);
    if (len == 0u || entries == 0u) return 0;
    const float origPhase = ldf32(phase_addr);
    const pmcs::WindSample ws = pmcs::wind_sample_step(origPhase, len);
    if (ws.phase != origPhase) stf32(phase_addr, ws.phase);
    const uint32_t p0 = entries + ws.idx0 * 12u;
    const uint32_t p1 = entries + ws.idx1 * 12u;
    for (uint32_t i = 0; i < 3u; ++i) {
        const float a = ldf32(p0 + i * 4u);
        const float b = ldf32(p1 + i * 4u);
        stf32(out_addr + i * 4u, a + (b - a) * ws.frac);
    }
    return 1;
}

// Battle card menu 30 Hz step, scaled by QoL fastBattleMenu (~2.5x when ON, 1.0x when OFF).
extern "C" float pmcs_battle_menu_delta30() {
    return pmcs_delta30() * pmcs::battle_menu_scale();
}

// Fractional 60 Hz vertical physics integrator replacing f_0224FCB4 (USA) / f_0224FD40 (EUR).
// Preserves bit-identical 30/60 FPS behavior while eliminating ceil() gravity multiplication
// at 40, 90, 120, 180, 240, and Unlocked FPS with smooth native-rate displacement every frame.
namespace {
struct GravAcc {
    double tickRem=0.0;
    uint32_t lastCnt=0;
    uint32_t lastParams=0;
    uint8_t lastMode=0;
    uint64_t lastMs=0;
};
thread_local std::unordered_map<uint32_t,GravAcc> accMap;
}
extern "C" void pmcs_grav_step(Cpu* c) {
    const uint32_t g=c->r[3];
    const uint32_t suppressRise=c->r[4];
    float y=float(c->f[1].ps0);
    const uint32_t timeMgr=ld32(0x100B5F30u);
    float delta60=timeMgr ? ldf32(timeMgr+0x88u) : 0.0f;

    auto grav_tick=[](uint32_t p) {
        const uint32_t cnt=ld32(p+0x14u)+1u;
        st32(p+0x14u,cnt);
        if ((cnt&1u)==0u) {
            const float sy=ldf32(p+0x10u);
            const float jy=ldf32(p+0x0Cu)+sy;
            const float ay=ldf32(p+0x08u)+jy;
            const float vy=ldf32(p+0x04u)+ay;
            stf32(p+0x0Cu,jy);
            stf32(p+0x08u,ay);
            stf32(p+0x04u,vy);
        }
    };
    auto grav_fall=[](uint32_t p) {
        const uint32_t tbl=ld32(p+0x18u);
        st32(p+0x04u,ld32(tbl+0x14u));
        st32(p+0x08u,ld32(tbl+0x18u));
        st32(p+0x0Cu,ld32(tbl+0x1Cu));
        st32(p+0x10u,ld32(tbl+0x20u));
        st8(p+0x00u,1u);
        st32(p+0x14u,ld32(tbl+0x24u));
    };

    const uint64_t nowMs=pmcs::monotonic_ms();
    if (accMap.size()>512) {
        for (auto it=accMap.begin(); it!=accMap.end(); )
            it=(nowMs-it->second.lastMs>2000) ? accMap.erase(it) : std::next(it);
    }
    auto& acc=accMap[g];
    const uint32_t curCnt=ld32(g+0x14u);
    const uint32_t curParams=ld32(g+0x18u);
    const uint8_t curMode=ld8(g+0x00u);
    if (acc.lastCnt!=curCnt || acc.lastParams!=curParams || acc.lastMode!=curMode ||
        (nowMs-acc.lastMs)>250) {
        acc.tickRem=0.0;
    }

    float disp=0.0f;
    if (delta60>0.0f) {
        const double rounded=std::round(double(delta60));
        if (acc.tickRem<=1e-6 && rounded>=1.0 && std::abs(double(delta60)-rounded)<=1e-5) {
            float rem=delta60;
            while (rem>0.0f) {
                grav_tick(g);
                rem-=1.0f;
                disp+=ldf32(g+0x04u);
            }
            acc.tickRem=0.0;
        } else {
            double rem=double(delta60);
            double dispD=0.0;
            int guard=0;
            while (rem>1e-6 && guard++<16) {
                if (acc.tickRem<=1e-6) {
                    grav_tick(g);
                    acc.tickRem=1.0;
                }
                const double take=std::min(rem,acc.tickRem);
                dispD+=double(ldf32(g+0x04u))*take;
                rem-=take;
                acc.tickRem-=take;
                if (acc.tickRem<=1e-6) acc.tickRem=0.0;
            }
            disp=float(dispD);
        }
        delta60=timeMgr ? ldf32(timeMgr+0x88u) : 0.0f;
    }

    const float delta30=delta60*0.5f;
    const uint8_t mode=ld8(g+0x00u);
    const uint32_t params=ld32(g+0x18u);
    if (mode!=0) {
        const float minDisp=ldf32(params+0x30u)*delta30;
        y+=(disp<minDisp) ? minDisp : disp;
    } else {
        const float maxDisp=ldf32(params+0x2Cu)*delta30;
        if (disp>maxDisp) disp=maxDisp;
        if (suppressRise!=0) {
            // Preserve original rising-suppressed branch: y += 0.0f
        } else {
            if (disp<0.0f) {
                disp=0.0f;
                grav_fall(g);
                acc.tickRem=0.0;
            }
            y+=disp;
        }
    }

    acc.lastCnt=ld32(g+0x14u);
    acc.lastParams=ld32(g+0x18u);
    acc.lastMode=ld8(g+0x00u);
    acc.lastMs=nowMs;
    c->f[1].ps0=double(y);
    c->f[1].ps1=double(y);
}

// 30 Hz fractional pacing for battle card hand D-pad auto-repeat (f_0242C0BC).
namespace {
struct TickAcc { double acc=0.0; uint64_t lastMs=0; };
thread_local std::unordered_map<uint32_t,TickAcc> cardRepeatAcc;
thread_local std::unordered_map<uint64_t,TickAcc> talkTickAcc;
thread_local std::unordered_map<uint64_t,TickAcc> partyTickAcc;
}

// Only stable field updates are admitted. The fractional steps belong to
// the guest timeline. Their steady-clock timestamps do not.
bool pmcs::state::event_active() {
    if (battle.owner || pending.player || pacingDoor || doorLease) return true;
    const auto now=pmcs::monotonic_ms();
    // Require an idle bonus room. Never split a burst of rewards or lose
    // an active door's material/animation tracking when replacing the field.
    if ((lastRewardMs && now-lastRewardMs<=1000) || (doorObject && now<=doorUntilMs)) return true;
    for (const auto& [id,f] : flights) if (now-f.ms<=8000) return true;
    return false;
}

void pmcs::state::save_events(ss::Writer& w) {
    const auto now=pmcs::monotonic_ms();
    w.u32(requestedInterval);
    w.pod(pmcs::currentDelta.load());
    w.u32(accMap.size());
    for (const auto& [key,a] : accMap) {
        w.u32(key); w.pod(a.tickRem); w.u32(a.lastCnt); w.u32(a.lastParams);
        w.u8(a.lastMode); w.u64(now-a.lastMs);
    }
    auto ticks=[&](const auto& map) {
        w.u32(map.size());
        for (const auto& [key,a] : map) {
            w.u64(key); w.pod(a.acc); w.u64(now-a.lastMs);
        }
    };
    ticks(cardRepeatAcc); ticks(talkTickAcc); ticks(partyTickAcc);
}

pmcs::state::Commit pmcs::state::prepare_events(ss::Reader r) {
    auto interval=r.u32();
    auto delta=r.pod<float>();
    decltype(accMap) grav;
    decltype(cardRepeatAcc) cards;
    decltype(talkTickAcc) talk,party;
    auto n=r.u32();
    if (!std::isfinite(delta) || !r.ok || n>(r.e-r.p)/29) return {};
    for (uint32_t i=0; i<n; ++i) {
        auto key=r.u32();
        GravAcc a{r.pod<double>(),r.u32(),r.u32(),r.u8(),r.u64()};
        if (!(a.tickRem>=0 && a.tickRem<=1) || !grav.emplace(key,a).second) return {};
    }
    auto ticks=[&](auto& map) {
        auto count=r.u32();
        if (!r.ok || count>(r.e-r.p)/24) return false;
        for (uint32_t i=0;i<count;++i) {
            auto key=r.u64();
            TickAcc a{r.pod<double>(),r.u64()};
            if (!std::isfinite(a.acc) || !map.emplace(key,a).second) return false;
        }
        return true;
    };
    if (!ticks(cards) || !ticks(talk) || !ticks(party) || !r.at_end() || !r.ok) return {};
    return [=,g=std::move(grav),c=std::move(cards),t=std::move(talk),p=std::move(party)]() mutable {
        const auto now=pmcs::monotonic_ms();
        auto rebase=[&](auto& map) {
            for (auto& [key,a] : map) a.lastMs=now-std::min(now,a.lastMs);
        };
        rebase(g); rebase(c); rebase(t); rebase(p);
        accMap.swap(g); cardRepeatAcc.swap(c); talkTickAcc.swap(t); partyTickAcc.swap(p);
        flights.clear(); battle={}; pending={};
        lastRewardMs=0; rewardLane=0;
        doorObject=0; doorUntilMs=0; doorLease=0; pacingDoor=false;
        wheelSequence={}; pmcs::wheelSequence30=false;
        requestedInterval=interval; pmcs::doorPacing30=false; pmcs::currentDelta=delta;
    };
}
extern "C" int pmcs_card_repeat_tick(unsigned hand) {
    const float d30 = pmcs_delta30();
    if (d30 >= 0.99f) { cardRepeatAcc.erase(hand); return 1; }
    const uint64_t nowMs = pmcs::monotonic_ms();
    auto& e = cardRepeatAcc[hand];
    if (nowMs - e.lastMs > 300) e.acc = 0.0;
    e.lastMs = nowMs;
    e.acc += double(d30);
    if (e.acc >= 1.0) { e.acc = std::min(e.acc - 1.0, 0.99); return 1; }
    return 0;
}
extern "C" void pmcs_card_repeat_reset(unsigned hand) {
    cardRepeatAcc.erase(hand);
}

// 30 Hz fractional pacing for dialogue typewriter (kind=0) and wait/close timers (kind=1) in f_025E93EC.
extern "C" int pmcs_talk_tick(unsigned win, int kind) {
    const float d30=pmcs_delta30();
    const uint64_t key=(uint64_t(win)<<2)|uint64_t(kind&3);
    if (d30>=0.99f) { talkTickAcc.erase(key); return 1; }
    const uint64_t nowMs=pmcs::monotonic_ms();
    if (talkTickAcc.size()>128) {
        for (auto it=talkTickAcc.begin(); it!=talkTickAcc.end(); )
            it=(nowMs-it->second.lastMs>5000) ? talkTickAcc.erase(it) : std::next(it);
    }
    auto& e=talkTickAcc[key];
    // Fire immediately on first frame of a new dialogue/timer so text starts with zero lag.
    if (e.lastMs==0 || nowMs-e.lastMs>300) e.acc=1.0;
    else e.acc+=double(d30);
    e.lastMs=nowMs;
    if (e.acc>=1.0) { e.acc=std::min(e.acc-1.0,0.99); return 1; }
    return 0;
}

namespace {
static inline bool valid_guest(uint32_t p) {
    return p >= 0x10000000u && p <= 0x53FF8000u;
}

struct PartyLogState {
    uint64_t lastLogMs = 0;
    int lastState = -2;
    uint32_t lastPending = 0;
    uint32_t lastFollowFlags = 0;
    uint32_t lastStopBit = 0;
    uint32_t lastPath = 0xFFFFFFFFu;
    int lastAir = -1;
    uint32_t frames = 0;
    uint32_t wallOn = 0;
    uint32_t wallOff = 0;
    uint32_t k1 = 0;
    uint32_t k2 = 0;
    uint32_t k3 = 0;
};

std::mutex g_party_dbg_mtx;
FILE* g_party_dbg_file = nullptr;
bool g_party_dbg_opened = false;
uint32_t g_party_dbg_lines = 0;
uint32_t g_party_dbg_invalid = 0;
std::unordered_map<uint32_t, PartyLogState> g_party_dbg_states;
std::atomic<uint64_t> g_dbg_tick_cnt[5]{};
std::atomic<uint64_t> g_dbg_exp_cnt{0};

bool party_dbg_enabled() {
    static const bool enabled = getenv("PMCS_PARTY_DEBUG") != nullptr;
    return enabled;
}

FILE* party_dbg_file_locked() {
    if (!party_dbg_enabled()) return nullptr;
    if (!g_party_dbg_opened) {
        g_party_dbg_opened = true;
        std::error_code ec;
        std::filesystem::create_directories("captures", ec);
        g_party_dbg_file = std::fopen("captures/party_debug.log", "w");
        if (g_party_dbg_file) {
            std::fprintf(g_party_dbg_file,
                "# Recolored Party stairs diagnostic log (temporary)\n"
                "# t_ms frame d30 party state(idx:name) mode path air gnd spd dist mv "
                "pos(x,y,z) tgt(x,y,z) ldr(fp,x,y,z) col_wh wOn/wOff/fr wCnt stuck bc lj/ljd k1/k2/k3 "
                "pending(+560) follow(+101B/C/D) globalFlags kind\n");
            std::fflush(g_party_dbg_file);
        }
    }
    return g_party_dbg_file;
}

void party_debug_log(uint32_t party, int kind) {
    if (!party_dbg_enabled()) return;
    std::lock_guard<std::mutex> lock(g_party_dbg_mtx);
    FILE* f = party_dbg_file_locked();
    if (!f || g_party_dbg_lines >= 4000u) return;

    if (!valid_guest(party)) {
        if (g_party_dbg_invalid < 10u) {
            g_party_dbg_invalid++;
            std::fprintf(f, "[invalid] kind=%d raw=%08X\n", kind, party);
            std::fflush(f);
            g_party_dbg_lines++;
        }
        return;
    }

    const uint32_t col = ld32(party + 0x3B0u);
    const int wallHit = valid_guest(col) ? int(ld8(col + 0x5534u)) : -1;
    auto& st = g_party_dbg_states[party];
    if (kind == 0) {
        st.frames++;
        if (wallHit > 0) st.wallOn++;
        else st.wallOff++;
    } else if (kind == 1) {
        st.k1++;
    } else if (kind == 2) {
        st.k2++;
    } else if (kind == 3) {
        st.k3++;
    }

    const uint32_t path = ld32(party + 0x1028u);
    const int air = int(ld8(party + 0x1025u));
    const uint32_t statePtr = ld32(party + 0x55Cu);
    const uint32_t pendingPtr = ld32(party + 0x560u);
    const uint32_t followFlags = (uint32_t(ld8(party + 0x101Bu)) << 16) |
                                 (uint32_t(ld8(party + 0x101Cu)) << 8) |
                                  uint32_t(ld8(party + 0x101Du));
    const uint32_t globalFlags = ld32(0x100B5F98u) & ~ld32(0x100B5F9Cu);
    int stateIdx = -1;
    int pendingIdx = -1;
    const uint32_t tbl = ld32(0x100B5110u);
    if (valid_guest(tbl)) {
        for (int i = 0; i < 8; ++i) {
            const uint32_t entry = ld32(tbl + uint32_t(i) * 4u);
            if (entry && entry == statePtr) stateIdx = i;
            if (entry && entry == pendingPtr) pendingIdx = i;
        }
    }

    const uint64_t nowMs = pmcs::monotonic_ms();
    const bool changed = stateIdx != st.lastState || path != st.lastPath || air != st.lastAir ||
                         pendingPtr != st.lastPending || followFlags != st.lastFollowFlags ||
                         (globalFlags & 8u) != st.lastStopBit;
    if (st.lastLogMs != 0 && !changed && (nowMs - st.lastLogMs) < 200) return;

    static const char* const kStateNames[8] = {
        "Stay", "Walk", "Dash", "Hurry", "Jump", "Fall", "GoHome", "Stop"
    };
    const char* sname = (stateIdx >= 0 && stateIdx < 8) ? kStateNames[stateIdx] : "?";

    const float px = ldf32(party + 0x288u);
    const float py = ldf32(party + 0x28Cu);
    const float pz = ldf32(party + 0x290u);
    const float tx = ldf32(party + 0x9D4u);
    const float ty = ldf32(party + 0x9D8u);
    const float tz = ldf32(party + 0x9DCu);
    const float spd = ldf32(party + 0x350u);
    const float dist = ldf32(party + 0x9D0u);
    const float mv = ldf32(party + 0x9FCu);
    const uint32_t mode = ld32(party + 0x1014u);
    const uint32_t gnd = (ld32(party + 0x52Cu) >> 16) & 1u;
    const uint32_t wallCnt = ld32(party + 0xD24u);
    const uint32_t stuck = ld32(party + 0x1034u);
    const uint32_t bcCnt = ld32(party + 0xA0Cu);
    const uint8_t ldJmp = ld8(party + 0xD30u);
    const uint32_t ldJmpDly = ld32(party + 0xD34u);
    const uint8_t followPlayer = ld8(party + 0x9B8u);
    const uint32_t ldr = followPlayer ? ld32(party + 0x9C0u) : ld32(party + 0x9BCu);
    float lx = 0.0f, ly = 0.0f, lz = 0.0f;
    if (valid_guest(ldr)) {
        lx = ldf32(ldr + 0x288u);
        ly = ldf32(ldr + 0x28Cu);
        lz = ldf32(ldr + 0x290u);
    }

    char stPtrBuf[24]{};
    if (stateIdx < 0) std::snprintf(stPtrBuf, sizeof(stPtrBuf), " stPtr=%08X", statePtr);

    std::fprintf(f,
        "%llu f=%llu d30=%.3f p=%08X st=%d:%s%s mode=%u path=%u air=%d gnd=%u "
        "spd=%.3f dist=%.2f mv=%.4f pos=(%.2f,%.2f,%.2f) tgt=(%.2f,%.2f,%.2f) "
        "ldr(%u:%.2f,%.2f,%.2f) wh=%d w=%u/%u/%u wCnt=%u stuck=%u bc=%u lj=%u/%u k=%u/%u/%u "
        "pending=%d@%08X follow=%06X globalFlags=%08X kind=%d\n",
        (unsigned long long)nowMs,
        (unsigned long long)render::frame_count(),
        pmcs_delta30(),
        party, stateIdx, sname, stPtrBuf, mode, path, air, gnd,
        spd, dist, mv,
        px, py, pz, tx, ty, tz,
        followPlayer, lx, ly, lz,
        wallHit, st.wallOn, st.wallOff, st.frames,
        wallCnt, stuck, bcCnt, ldJmp, ldJmpDly,
        st.k1, st.k2, st.k3, pendingIdx, pendingPtr, followFlags, globalFlags, kind);
    std::fflush(f);
    g_party_dbg_lines++;

    st.lastLogMs = nowMs;
    st.lastState = stateIdx;
    st.lastPending = pendingPtr;
    st.lastFollowFlags = followFlags;
    st.lastStopBit = globalFlags & 8u;
    st.lastPath = path;
    st.lastAir = air;
    st.frames = 0;
    st.wallOn = 0;
    st.wallOff = 0;
    st.k1 = 0;
    st.k2 = 0;
    st.k3 = 0;
}
}

static bool actor_update_is(uint32_t actor, uint32_t update) {
    if (!valid_guest(actor)) return false;
    const uint32_t vt = ld32(actor + 0x974u);
    return valid_guest(vt) && !(vt & 3u) && ld32(vt + 0x1Cu) == update;
}

// The low "step" pass can cancel an entire high-FPS stride against stairs or
// low floor bumps (e.g. rolled bridges). Mirror Mario's moving flag whenever a
// grounded follower moves horizontally; full "frnt" wall collision still runs.
extern "C" int pmcs_party_step_assist(unsigned party, unsigned col) {
    if (!valid_guest(col) || !actor_update_is(party, PMCS_ADDR_PARTY_UPDATE) ||
        ld32(party + 0x3B0u) != col) return 0;

    if (ld32(party + 0x1014u) != 0 || ld32(party + 0x1028u) == 2 ||
        ld32(party + 0x510u) - 1u >= 3u || !(ld32(party + 0x52Cu) & 0x10000u) ||
        ld8(col + 0x44DFu) || pmcs_delta30() >= 1.0f) return 0;

    return ldf32(col) != ldf32(col + 0x0Cu) || ldf32(col + 8u) != ldf32(col + 0x14u);
}

// Mario's stride scales with delta30, but each of the four contact substeps
// can still apply a full correction against a stopped companion on the dock.
extern "C" void pmcs_party_contact(unsigned mario, unsigned other, unsigned correction) {
    const float dt = pmcs_delta30();
    if (dt >= 1.0f || !actor_update_is(mario, PMCS_ADDR_MARIO_UPDATE) ||
        !actor_update_is(other, PMCS_ADDR_PARTY_UPDATE) ||
        ld32(other + 0x510u) != 7u || ld8(other + 0x101Du) ||
        !(ld32(mario + 0x52Cu) & 0x10000u)) return;
    const uint32_t col = ld32(mario + 0x3B0u);
    if (!valid_guest(col) || !ld8(col + 0x44DFu)) return;

    // Only the temporary XZ response. Leave wall projection and map collision intact.
    stf32(correction, ldf32(correction) * dt);
    stf32(correction + 4u, ldf32(correction + 4u) * dt);
}

static void party_dbg_heartbeat(double delta60, int target) {
    if (!party_dbg_enabled()) return;
    static std::atomic<bool> s_started{false};
    static std::atomic<uint64_t> s_lastBeatMs{0};
    const uint64_t nowMs = pmcs::monotonic_ms();
    const bool first = !s_started.exchange(true, std::memory_order_relaxed);
    if (!first) {
        const uint64_t last = s_lastBeatMs.load(std::memory_order_relaxed);
        if (nowMs - last < 5000) return;
        const uint64_t anyParty =
            g_dbg_tick_cnt[0].load(std::memory_order_relaxed) +
            g_dbg_tick_cnt[1].load(std::memory_order_relaxed) +
            g_dbg_tick_cnt[2].load(std::memory_order_relaxed) +
            g_dbg_tick_cnt[3].load(std::memory_order_relaxed);
        if (anyParty != 0) return;
    }
    s_lastBeatMs.store(nowMs, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(g_party_dbg_mtx);
    FILE* f = party_dbg_file_locked();
    if (!f || g_party_dbg_lines >= 4000u) return;
    const float d30 = pmcs::native_mode() ? float(std::clamp(delta60 * 0.5, 0.01, 2.0)) : 1.0f;
    if (first) {
        std::fprintf(f, "# session start f=%llu mode=%d target=%d d30=%.3f\n",
            (unsigned long long)render::frame_count(),
            pmcs::native_mode() ? 0 : 1, target, d30);
    } else {
        std::fprintf(f, "# heartbeat f=%llu d30=%.3f ticks=%llu/%llu/%llu/%llu/%llu exp=%llu\n",
            (unsigned long long)render::frame_count(), d30,
            (unsigned long long)g_dbg_tick_cnt[0].load(std::memory_order_relaxed),
            (unsigned long long)g_dbg_tick_cnt[1].load(std::memory_order_relaxed),
            (unsigned long long)g_dbg_tick_cnt[2].load(std::memory_order_relaxed),
            (unsigned long long)g_dbg_tick_cnt[3].load(std::memory_order_relaxed),
            (unsigned long long)g_dbg_tick_cnt[4].load(std::memory_order_relaxed),
            (unsigned long long)g_dbg_exp_cnt.load(std::memory_order_relaxed));
    }
    std::fflush(f);
    g_party_dbg_lines++;
}

// 30 Hz fractional pacing for Party follower timers & breadcrumb interval (kind 0..4).
extern "C" int pmcs_party_tick(unsigned obj, int kind) {
    if (kind >= 0 && kind <= 4)
        g_dbg_tick_cnt[kind].fetch_add(1, std::memory_order_relaxed);
    if (kind >= 0 && kind <= 3)
        party_debug_log(kind == 0 ? (obj - 0xA00u) : obj, kind);
    const float d30=pmcs_delta30();
    const uint64_t key=(uint64_t(obj)<<4)|uint64_t(kind&15);
    if (d30>=0.99f) { partyTickAcc.erase(key); return 1; }
    const uint64_t nowMs=pmcs::monotonic_ms();
    if (partyTickAcc.size()>256) {
        for (auto it=partyTickAcc.begin(); it!=partyTickAcc.end(); )
            it=(nowMs-it->second.lastMs>5000) ? partyTickAcc.erase(it) : std::next(it);
    }
    auto& e=partyTickAcc[key];
    if (e.lastMs==0 || nowMs-e.lastMs>300) e.acc=0.0;
    e.lastMs=nowMs;
    e.acc+=double(d30);
    if (e.acc>=1.0) { e.acc=std::min(e.acc-1.0,0.99); return 1; }
    return 0;
}

// Frame-rate-invariant exponential smoothing factor from a 30 Hz alpha: 1 - (1 - a)^delta30.
extern "C" float pmcs_exp_lerp(float alpha30) {
    g_dbg_exp_cnt.fetch_add(1, std::memory_order_relaxed);
    const float d30=pmcs_delta30();
    if (d30>=0.99f && d30<=1.01f) return alpha30;
    if (alpha30<=0.0f) return 0.0f;
    if (alpha30>=1.0f) return 1.0f;
    return 1.0f-std::pow(1.0f-alpha30, d30);
}
extern "C" void pmcs_swap_interval(Cpu* c,unsigned interval) {
    requestedInterval=interval;
    if (pacingDoor) c->r[3]=std::max(2u,interval);
}
extern "C" void pmcs_door_swap(Cpu* c,unsigned) {
    auto lease=doorLease.load();
    if (lease) doorLease.compare_exchange_strong(lease,lease-1);
    // The common 30 Hz wait also paces door rotations.
    if (pacingDoor==bool(lease)) return;
    pacingDoor=bool(lease);
    pmcs::doorPacing30.store(pacingDoor,std::memory_order_relaxed);
    Cpu swap=*c;
    swap.r[3]=pacingDoor ? std::max(2u,requestedInterval) : requestedInterval;
    LOG("[Bonustuer] Rotation %s | GX2-Intervall %u -> %u | Frame %llu",
        pacingDoor?"aktiv (30 Hz)":"beendet",pacingDoor?requestedInterval:std::max(2u,requestedInterval),swap.r[3],(unsigned long long)render::frame_count());
    imp_gx2_GX2SetSwapInterval(&swap);
}

extern "C" void pmcs_hint(Cpu*, unsigned value) {
    LOG("[Plus] Hinweise = %u",value);
}
extern "C" void pmcs_controls(Cpu*, unsigned value) {
    LOG("[Plus] Kampfsteuerung = %u",value);
}


// These clocks are transient. A state load starts a new timeline, and a guest
// address may be reused after its previous script has stopped running.
namespace {
template<class T>
struct TimedClock {
    T clock{};
    uint64_t lastMs{};
    uint64_t lastTick{};
    double lastTotal60{};
};
template<class T>
using ClockMap = std::unordered_map<uint32_t, TimedClock<T>>;

struct GuestClocks {
    unsigned epoch{};
    unsigned fieldGen{};
    pmcs::WaterWheelChannel wheelL{}, wheelR{};
    uint64_t wheelLMs{}, wheelRMs{};
    std::unordered_map<uint32_t, uint64_t> wheelPulses;
    ClockMap<pmcs::FixedStepWait> wheels, koopaCharges;
    ClockMap<pmcs::ActionSamples> actions;
    ClockMap<pmcs::RepeatSamples> repeats;
    ClockMap<pmcs::IntegerTimer> countdowns, counters;
    ClockMap<pmcs::TickBudget> steps, loops, blinks;
    ClockMap<pmcs::FractionalMoveTimer> updateMoves;
    ClockMap<pmcs::ScriptWaitFrameDelta> waitFrames;
};
thread_local GuestClocks clocks;
thread_local uint32_t scriptFrameCountCtx = 0;

void sync_clocks_epoch() {
    const unsigned epoch = pmcs::state::generation.load();
    const unsigned fieldGen = pmcs::fieldGeneration.load(std::memory_order_relaxed);
    if (clocks.epoch != epoch || clocks.fieldGen != fieldGen) {
        clocks = {};
        clocks.epoch = epoch;
        clocks.fieldGen = fieldGen;
        scriptFrameCountCtx = 0;
    }
}

template<class T>
TimedClock<T>& clock_entry_at(ClockMap<T>& map, unsigned key) {
    sync_clocks_epoch();
    const auto now = pmcs::monotonic_ms();
    if (map.size() > 512) {
        std::erase_if(map, [now](const auto& item) { return now - item.second.lastMs > 5000; });
    }
    auto& entry = map[key];
    if (now - entry.lastMs > 300) entry = {};
    entry.lastMs = now;
    return entry;
}

TimedClock<pmcs::FractionalMoveTimer>& update_move_entry_at(unsigned key) {
    sync_clocks_epoch();
    const auto now = pmcs::monotonic_ms();
    if (clocks.updateMoves.size() > 128) {
        std::erase_if(clocks.updateMoves, [now](const auto& item) { return now - item.second.lastMs > 60000; });
    }
    auto& entry = clocks.updateMoves[key];
    entry.lastMs = now;
    return entry;
}

TimedClock<pmcs::ScriptWaitFrameDelta>& wait_frame_entry_at(unsigned key) {
    sync_clocks_epoch();
    const auto now = pmcs::monotonic_ms();
    if (clocks.waitFrames.size() > 512) {
        std::erase_if(clocks.waitFrames, [now](const auto& item) { return now - item.second.lastMs > 60000; });
    }
    auto& entry = clocks.waitFrames[key];
    entry.lastMs = now;
    return entry;
}

template<class T>
T& clock_at(ClockMap<T>& map, unsigned key) {
    return clock_entry_at(map, key).clock;
}
}

// Keep R2_KinopioBoots water wheels at their original 30 steps/s angular speed
// while the whole scene runs at true native FPS, synchronize Rotate_Speed pulse
// scripts so kicks are consumed exactly once, and keep waitframe(1)+getFrameCount
// loops aligned to real elapsed time at native frame rate.
extern "C" double pmcs_wheel_wait(unsigned context, double left, double delta60) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30)
        return left - delta60;
    const bool first = (ld32(context + 0x68) & 0x80000000u) != 0;
    double next = left - delta60;
    const uint64_t tick = pmcs::logicTicks.load(std::memory_order_relaxed);
    // NOK::ChaseStraight advances by GetMoveSpeed() per MovePosition call.
    // Pace the loop, keeping its collision checks paired with each stride.
    if (pmcs::koopa_chase_active(context, mem::kMem2Start, mem::kMem2End, ld32, script_string)) {
        auto& charge = clock_entry_at(clocks.koopaCharges, context);
        if (first && (!charge.lastTick || tick > charge.lastTick + 1)) {
            charge.clock = {};
            LOG("[Koopa] ChaseStraight 30 Hz | native target=%d | tick=%llu",
                pmcs::effective_guest_fps(), (unsigned long long)tick);
        }
        charge.lastTick = tick;
        next = charge.clock.advance(float(left), float(delta60), first);
    } else if (pmcs::kinopioBoots.load(std::memory_order_relaxed)) {
        const auto id = script_string(field_script_function(context) + 0x2c);
        if (id == "WaterWheelControl_L") {
            sync_clocks_epoch();
            clocks.wheelLMs = pmcs::monotonic_ms();
            next = clocks.wheelL.advance_wheel(float(left), float(delta60), first);
        } else if (id == "WaterWheelControl_R") {
            sync_clocks_epoch();
            clocks.wheelRMs = pmcs::monotonic_ms();
            next = clocks.wheelR.advance_wheel(float(left), float(delta60), first);
        } else if (id == "Run_Stuck_HEI" || id == "WW_R_HummerHit") {
            sync_clocks_epoch();
            const auto now = pmcs::monotonic_ms();
            if (clocks.wheelR.seen && now - clocks.wheelRMs > 300) clocks.wheelR = {};
            if (clocks.wheelPulses.size() > 64) clocks.wheelPulses.clear();
            next = clocks.wheelR.advance_pulse(float(left), float(delta60), first, clocks.wheelPulses[context]);
        } else if (id == "WW_L_HummerHit") {
            sync_clocks_epoch();
            const auto now = pmcs::monotonic_ms();
            if (clocks.wheelL.seen && now - clocks.wheelLMs > 300) clocks.wheelL = {};
            if (clocks.wheelPulses.size() > 64) clocks.wheelPulses.clear();
            next = clocks.wheelL.advance_pulse(float(left), float(delta60), first, clocks.wheelPulses[context]);
        } else if (pmcs::single_tick_delta_script(id)) {
            next = (first && left == 1.0) ? 0.0 : (left - delta60);
        } else if (pmcs::fixed_30hz_wait_script(id)) {
            next = clock_at(clocks.wheels, context).advance(float(left), float(delta60), first);
        }
    }
    wait_frame_entry_at(context).clock.record_wait(left, delta60, next, first, tick);
    return next;
}

extern "C" double pmcs_wait_msec(unsigned context, double leftMs, double stepMs, double msPerFrame) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30)
        return leftMs - stepMs;
    const bool first = (ld32(context + 0x68) & 0x80000000u) != 0;
    const double next = pmcs::ScriptWaitFrameDelta::step_wait_msec(leftMs, stepMs);
    const double delta60 = (msPerFrame > 0.0) ? (stepMs / msPerFrame) : 0.0;
    const uint64_t tick = pmcs::logicTicks.load(std::memory_order_relaxed);
    wait_frame_entry_at(context).clock.record_wait_msec(leftMs, delta60, next, msPerFrame, first, tick);
    return next;
}

extern "C" void pmcs_script_fc_ctx(unsigned context) {
    scriptFrameCountCtx = context;
}

extern "C" float pmcs_script_frame_count(float orig) {
    const unsigned context = scriptFrameCountCtx;
    scriptFrameCountCtx = 0u;
    if (!context || !pmcs::native_mode() || pmcs::effective_guest_fps() == 30)
        return orig;
    sync_clocks_epoch();
    auto it = clocks.waitFrames.find(context);
    if (it == clocks.waitFrames.end()) return orig;
    it->second.lastMs = pmcs::monotonic_ms();
    const uint64_t tick = pmcs::logicTicks.load(std::memory_order_relaxed);
    return it->second.clock.consume_frame_count(orig, tick);
}

// BtlActionCommandMgr::Update writes a 60 Hz input history. Preserve a brief
// press even when the following frame takes more than one sample period.
extern "C" int pmcs_btl_ac_step(unsigned obj, float delta60, unsigned* held, unsigned* trig) {
    if (!pmcs::native_mode()) {
        clocks.actions.erase(obj);
        return delta60 > 0 ? int(delta60) : 0;
    }
    return clock_at(clocks.actions, obj).advance(delta60, *held, *trig);
}

extern "C" float pmcs_repeat_step(unsigned table, float delta60, unsigned* pressed, unsigned* released) {
    if (!pmcs::native_mode()) {
        clocks.repeats.erase(table);
        return delta60;
    }
    return float(clock_at(clocks.repeats, table).advance(delta60, *pressed, *released));
}

extern "C" float pmcs_frac_sub_i(unsigned key, float cur, float delta60) {
    if (!pmcs::native_mode() || delta60 < 0) {
        clocks.countdowns.erase(key);
        return cur - delta60;
    }
    return clock_at(clocks.countdowns, key).advance(cur, delta60, -1);
}

extern "C" float pmcs_frac_add_i(unsigned key, float cur, float delta) {
    if (!pmcs::native_mode() || delta < 0) {
        clocks.counters.erase(key);
        return cur + delta;
    }
    return clock_at(clocks.counters, key).advance(cur, delta, 1);
}

extern "C" int pmcs_frac_steps(unsigned key, float delta60) {
    if (!pmcs::native_mode()) {
        clocks.steps.erase(key);
        return delta60 > 0 ? int(delta60) : 0;
    }
    return clock_at(clocks.steps, key).advance(delta60);
}

extern "C" float pmcs_frac_loop60(unsigned key, float delta60) {
    if (!pmcs::native_mode()) {
        clocks.loops.erase(key);
        return delta60;
    }
    auto& entry = clock_entry_at(clocks.loops, key);
    const uint64_t tick = pmcs::logicTicks.load(std::memory_order_relaxed);
    const double total60 = pmcs::totalDelta60.load(std::memory_order_relaxed);
    float step = delta60;
    if (delta60 > 0.0f && entry.lastTick != 0 && tick > entry.lastTick) {
        const uint64_t df = tick - entry.lastTick;
        const double elapsed60 = total60 - entry.lastTotal60;
        if (df >= 2 && elapsed60 > double(delta60) && elapsed60 <= 2.5) {
            const float curGlobal = pmcs::currentDelta.load(std::memory_order_relaxed);
            const double scale = (curGlobal > 0.001f) ? (double(delta60) / double(curGlobal)) : 1.0;
            step = float(elapsed60 * scale);
        }
    }
    entry.lastTick = tick;
    entry.lastTotal60 = total60;
    return float(entry.clock.advance(step));
}

// Chr::Update has a single -2 countdown instruction per game update.
extern "C" int pmcs_chr_blink_tick(unsigned obj) {
    if (!pmcs::native_mode()) {
        clocks.blinks.erase(obj);
        return 1;
    }
    return clock_at(clocks.blinks, obj).advance(pmcs_delta30()) > 0;
}

// 30 Hz fractional pacing for unscaled -1/frame unsigned countdowns (e.g. item spawn delay +0x988
// and post-spawn timer +0xA48). Uses IntegerTimer so recycled item pool slots auto-reset on reload.
extern "C" uint32_t pmcs_countdown_30hz(unsigned key, uint32_t cur) {
    if (cur == 0) {
        clocks.countdowns.erase(key);
        return 0;
    }
    if (!pmcs::native_mode()) {
        clocks.countdowns.erase(key);
        return cur - 1u;
    }
    const float next = clock_at(clocks.countdowns, key).advance(float(cur), pmcs_delta30(), -1);
    if (next <= 0.0f) {
        clocks.countdowns.erase(key);
        return 0;
    }
    return uint32_t(next);
}

// 30 Hz fractional pacing for unscaled +1/frame unsigned counters (e.g. PMeterLayout holds +0x4E8
// and flying hammer-scrap orb frame counter +0x18). Auto-resets remainder on state resets.
extern "C" uint32_t pmcs_countup_30hz(unsigned key, uint32_t cur) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30) {
        clocks.counters.erase(key);
        return cur + 1u;
    }
    const float next = clock_at(clocks.counters, key).advance(float(cur), pmcs_delta30(), +1);
    return uint32_t(next < 0.0f ? 0.0f : next);
}

// Capped 30 Hz integer count-up for one-shot `counter == cap` triggers (e.g. pull camera timers).
// Prevents a frame hitch (delta30 > 1.0) from jumping past `cap` while preserving 30 FPS bit-identically.
extern "C" uint32_t pmcs_countup_30hz_cap(unsigned key, uint32_t cur, uint32_t cap) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30) {
        clocks.counters.erase(key);
        return cur + 1u;
    }
    auto& timer = clock_at(clocks.counters, key);
    return pmcs::advance_countup_30hz(timer, cur, pmcs_delta30(), cap, true).value;
}

// Edge-triggered equality check paired with pmcs_countup_30hz for `counter == target` side effects
// (e.g. f_0231DE20 prompt clear at frame 10). Fires once on crossing (prev < target && next >= target),
// preventing both multi-frame re-triggers at high FPS and missed triggers on frame hitches.
extern "C" int pmcs_countup_30hz_eq(unsigned key, uint32_t cur, uint32_t target) {
    if (!pmcs::native_mode() || pmcs::effective_guest_fps() == 30) {
        return cur == target ? 1 : 0;
    }
    sync_clocks_epoch();
    auto it = clocks.counters.find(key);
    if (it == clocks.counters.end()) return cur == target ? 1 : 0;
    return it->second.clock.crossed_up(target) ? 1 : 0;
}

// Battle card menu state-transition wait counter (+1/frame in f_0242FFF8).
// Active in both Native FPS and Legacy 30 Hz modes when QoL fastBattleMenu is enabled.
extern "C" uint32_t pmcs_battle_menu_wait_inc(unsigned key, uint32_t cur) {
    if (!pmcs::native_mode() && !pmcs::fastBattleMenu.load(std::memory_order_relaxed)) {
        clocks.counters.erase(key);
        return cur + 1u;
    }
    const float next = clock_at(clocks.counters, key).advance(float(cur), pmcs_battle_menu_delta30(), +1);
    return uint32_t(next < 0.0f ? 0.0f : next);
}

// Battle card menu & Battle Spin .bflyt layout animation playback speed multiplier.
// callerMode: 0 = other (unchanged), 1 = battle card menu, 2 = Battle Spin (normalize clockless by delta30).
extern "C" float pmcs_battle_menu_anim_speed(int callerMode, unsigned animArr, unsigned slot, float baseSpeed) {
    if (callerMode == 0) return baseSpeed;
    const uint32_t list = animArr ? ld32(animArr) : 0u;
    const uint32_t anim = list ? (list + ((slot << 8) & 0xFFFFFF00u)) : 0u;
    const bool hasClock = anim && ld32(anim + 0x70u) != 0u;
    if (callerMode == 2) {
        if (!pmcs::native_mode() || hasClock) return baseSpeed;
        return baseSpeed * pmcs_delta30();
    }
    const float mult = hasClock ? pmcs::battle_menu_scale() : pmcs_battle_menu_delta30();
    return baseSpeed * mult;
}

// fld::player::UpdateMove(int frame) pacing at 30 Hz (f_0257EA7C USA / f_0257EB58 EUR).
// Keeps exact distance and wall-clock duration across all native framerates.
extern "C" void pmcs_update_move_init(unsigned ctx, int frames) {
    sync_clocks_epoch();
    if (!pmcs::native_mode()) {
        clocks.updateMoves.erase(ctx);
        return;
    }
    auto& entry = update_move_entry_at(ctx);
    entry.clock.reset(frames);
}

extern "C" float pmcs_update_move_scale(unsigned ctx) {
    sync_clocks_epoch();
    if (!pmcs::native_mode()) return 1.0f;
    auto it = clocks.updateMoves.find(ctx);
    if (it != clocks.updateMoves.end()) {
        it->second.lastMs = pmcs::monotonic_ms();
        return it->second.clock.begin_step(pmcs_delta30());
    }
    return pmcs_delta30();
}

extern "C" uint32_t pmcs_update_move_finish(unsigned ctx, int cur) {
    sync_clocks_epoch();
    if (!pmcs::native_mode()) {
        clocks.updateMoves.erase(ctx);
        return uint32_t(cur - 1);
    }
    auto& entry = update_move_entry_at(ctx);
    const uint32_t next = entry.clock.finish_step(cur, pmcs_delta30());
    if (next == 0u) clocks.updateMoves.erase(ctx);
    return next;
}

// 30 Hz fractional gate that fires immediately on the first frame (or after >300 ms idle)
// so damage blink starts with zero lag and keeps exact 30 FPS duration at any framerate.
extern "C" int pmcs_tick_30hz_immediate(unsigned key) {
    if (!pmcs::native_mode()) {
        clocks.blinks.erase(key);
        return 1;
    }
    const float d30 = pmcs_delta30();
    if (d30 >= 0.99f) {
        clocks.blinks.erase(key);
        return 1;
    }
    auto& entry = clock_entry_at(clocks.blinks, key);
    if (entry.lastTick == 0) {
        entry.lastTick = 1;
        return 1;
    }
    return entry.clock.advance(d30) > 0;
}

// Keep a ~66.7 ms (2 * 30 Hz intervals) touch-history window for battle card flick detection
// across all framerates (3 samples @ 30fps, 5 @ 60fps, 7 @ 90fps, 9 @ 120fps, 17 @ 240fps).
// Derived from SomeComputerGuy/paintsplash (MPL-2.0).
extern "C" uint32_t pmcs_card_flick_count(uint32_t kept) {
    const float d30 = pmcs_delta30();
    if (d30 >= 0.99f) return kept;
    const uint32_t target = uint32_t(std::clamp<long>(1L + std::lround(2.0 / double(d30)), 3L, 25L));
    return kept > target ? 4u : std::min(kept, 3u);
}
