// CNFE01 persistent full states. This translation unit replaces
// the SDK's WWHD savestate.cpp, including its public API, in the USA build.
#include "pmcs_state.h"
#include "pmcs_boot.h"
#include "pmcs_state_file.h"
#include "pmcs_state_paint.h"
#include "pmcs_query.h"
#include "pmcs_stage.h"
#include "pmcs_qol.h"
#include "pmcs_expand.h"
#include "mods/mod_hash.h"
#include "runtime.h"
#include "guest_addr.h"
#include "gfx/renderer.h"
#include "hle/os_time.h"
#include "rumble.h"
#include "savestate_native_gate.h"
#include "state_memory.h"
#include "write_watch.h"
#include <ctime>
#include <filesystem>
#include <future>
#include <mutex>

bool threads_ss_save(ss::Writer&,std::string&);
bool threads_ss_check(ss::Reader,std::string&);
bool threads_ss_validate(ss::Reader,std::string&);
void threads_ss_load(ss::Reader&);
void mem_ss_save(ss::Writer&);
bool mem_ss_check(ss::Reader,std::string&);
bool mem_ss_validate(ss::Reader,std::string&);
void mem_ss_load(ss::Reader&);
void fs_ss_save(ss::Writer&);
bool fs_ss_check(ss::Reader,std::string&);
void ax_ss_save(ss::Writer&);
bool ax_ss_check(ss::Reader,std::string&);
void ax_ss_load(ss::Reader&);
bool gx2_ss_try_drain();
void gx2_ss_save(ss::Writer&);
bool gx2_ss_check(ss::Reader,std::string&);
bool gx2_ss_validate(ss::Reader,std::string&);
void gx2_ss_load(ss::Reader&);
namespace dispatch { std::vector<std::pair<uint32_t,std::string>> host_functions(); }
namespace pmcs::manual { uint32_t image_address(); }

namespace ss {
namespace {
namespace state=pmcs::state;
using state::require;
using Clock=std::chrono::steady_clock;
using Done=std::function<void(bool,const std::string&)>;
struct Slot {
    state::Receipt receipt;
    std::string error;
    bool legacy=false;
};
struct Request {
    int slot=0;
    bool load=false;
    Done done;
    bool title=false;
};
// Only the game thread advances a title request. The UI sees a one-tick
// observation, never a sticky "title loaded" flag or the preview map.
enum class Route { Idle, Reading, Armed, Confirmed, Opening, Field };
Route route=Route::Idle;
std::atomic<bool> titleActive{};
bool titleSeen=false;
struct Destination {
    std::string stage, link;
    uint8_t cleared=0;
};
// Main-thread only. Keep owned strings since the game's scene arguments
// can disappear before the next safe tick.
Destination current, target;
bool valid_stage(const std::string& stage) {
    return !stage.empty() && stage.size()<=128 && stage!="AD_Town" &&
        stage.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==std::string::npos;
}
bool field_exists(const std::string& stage) {
    std::error_code ec;
    return valid_stage(stage) && std::filesystem::is_regular_file(
        std::filesystem::u8path(config::game_dir)/"content"/"arc"/("Fld_"+stage+"_map.lzarc"),ec);
}
bool valid_link(const std::string& link) {
    return link.size()<128 && link.find_first_of("%\r\n") == std::string::npos &&
           link.find('\0')==std::string::npos;
}
// Two persistent fixed-slot strings, never pointers into host memory.
// They have stable addresses even if Opening retains an argument.
constexpr uint32_t mapBuffer=mem::kFixedStart+0xfe00, linkBuffer=mapBuffer+0x100;
static_assert(mem::kFixCount<=0xfe && linkBuffer+0x100<=mem::kFixedStart+mem::kFixedSize);
void select_target(const Destination& dest) {
    target=dest;
    mem::write_cstr(mapBuffer,"Fld_"+dest.stage,256);
    mem::write_cstr(linkBuffer,dest.link,256);
    LOG("[pmcs-ss] Opening target map=%s link=%s cleared=%u",dest.stage.c_str(),dest.link.c_str(),dest.cleared);
}
bool from_title(const state::Receipt& receipt) {
    return titleActive && valid_stage(receipt.stage);
}
std::mutex ui;
std::string identity;
std::string legacyIdentity;
bool closing=false;
std::shared_future<state::Receipt> pendingWrite;
Slot slots[kSlots+1];
Request request;
std::atomic<bool> busy{}, playable{};
std::atomic<uint64_t> loadedFrame{}, loadedStep{};
std::string status;
Clock::time_point until;
std::string path(int slot) { return states_dir()+"/slot"+std::to_string(slot)+".bin"; }
std::string scope(int slot,bool legacy=false) {
    return (legacy ? legacyIdentity : identity)+"|"+std::to_string(slot);
}

static_assert(mem::kMem2End==0x54000000);
std::vector<MemoryRegion> regions() {
    const uint32_t top=mem::runtime_top();
    require(top>=mem::kRuntimeStart && top<=mem::kHostStart,"Invalid runtime size");
    return {
        {mem::kMem2Start,mem::kMem2End-mem::kMem2Start},
        {mem::kRuntimeStart,((top+kMemoryChunk-1)&~(kMemoryChunk-1))-mem::kRuntimeStart},
        {mem::kFixedStart,mem::kFixedSize},
        {mem::kFgBucket,mem::kFgBucketSize},
        {mem::kMem1,mem::kMem1Size}
    };
}
bool touched(const uint8_t* p,size_t n) { return host::memory_touched(const_cast<uint8_t*>(p),n); }

// Sessions cannot reconstruct missing native objects or thread stacks. Require
// an exact match instead of raising runtime_top or reopening files after commit.
// SDK AllocRec::tag is a native return RVA. Translate known callers into
// the coordinate system of the original CNFE01 2.2 release. Match exact
// offsets within each function, never compare only allocation sizes.
extern "C" void siteAx() asm("imp_snd_core_AXInit");
extern "C" void siteExport() asm("imp_coreinit_OSDynLoad_FindExport");
extern "C" void siteInfo() asm("imp_coreinit_OSGetSystemInfo");
extern "C" void siteKeyboard() asm("imp_swkbd_SwkbdCreate__3RplFPUcQ3_2nn5swkbd10RegionTypeUiP8FSClient");
extern "C" void siteMain() asm("main");
extern "C" void siteThread() asm("_ZN7threads8run_mainERK12LoadedModuleij");
extern "C" void siteMutex() asm("imp_coreinit___ghs_mtx_init");
extern "C" void siteFile() asm("imp_coreinit___ghs_flock_ptr");
extern "C" void siteDefault() asm("imp_coreinit_OSGetDefaultThread");
extern "C" void siteEditor() asm("_ZN6editor20reserve_guest_memoryEv");
extern "C" void siteStory() asm("_ZN20story_actor_textures16allocate_sessionEv");
uint64_t allocation_site(uint64_t tag) {
    struct Offset { unsigned live, canonical; };
    struct Site { uintptr_t function; uint32_t original; std::initializer_list<Offset> offsets; };
    static const Site sites[]={
        {uintptr_t(siteAx),0x8cce0,{
            {0x45,0x45},
            {0x140,0x140},{0x167,0x167},{0x18e,0x18e},{0x1b5,0x1b5},{0x1dc,0x1dc},{0x203,0x203},
            {0x22d,0x22d},{0x242,0x242},{0x257,0x257},{0x26c,0x26c},{0x281,0x281},{0x296,0x296},
            {0x2ab,0x2ab},{0x2c0,0x2c0},
            {0x1bd,0x140},{0x1e4,0x167},{0x20b,0x18e},{0x232,0x1b5},{0x259,0x1dc},{0x280,0x203},
            {0x2aa,0x22d},{0x2bf,0x242},{0x2d4,0x257},{0x2e9,0x26c},{0x2fe,0x281},{0x313,0x296},
            {0x328,0x2ab},{0x33d,0x2c0},
        }},
        {uintptr_t(siteExport),0xa4090,{{0x2c7,0x2c7}}}, {uintptr_t(siteInfo),0xa46a0,{{0x75,0x75}}},
        {uintptr_t(siteKeyboard),0xb6f20,{{0x2f,0x2f}}},
        {uintptr_t(siteMain),0x131b90,{{0x4bc8,0x4bc8},{0x4bd9,0x4bd9},{0x53a8,0x4bc8},{0x53b9,0x4bd9},
                                      {0x5768,0x4bc8},{0x5779,0x4bd9}}},
        {uintptr_t(siteThread),0x22a8c0,{{0x2e,0x2e},{0x40,0x40},{0x89,0x89}}},
        {uintptr_t(siteMutex),0x22cbf0,{{0x26,0x26}}},
        {uintptr_t(siteFile),0x22d0e0,{{0x26,0x26}}},
        {uintptr_t(siteDefault),0x238ff0,{{0x51,0x51},{0x64,0x64}}},
        {uintptr_t(pmcs::manual::image_address),0x2733f40,{{0x3b,0x3b}}},
        {uintptr_t(siteEditor),0x2cbc880,{{0x21,0x21}}},
        {uintptr_t(siteStory),0x30c0fd0,{{0x37,0x37}}},
    };
    const uintptr_t addr=host::executable_base()+tag;
    for (const auto& site:sites)
        for (auto offset:site.offsets)
            if (addr==site.function+offset.live) return site.original+offset.canonical;
    LOG("[pmcs-ss] Unmapped runtime allocation tag=%llx",(unsigned long long)tag);
    return tag | (1ull<<63);
}
void layout(Writer& w, bool previous062=false) {
    w.str(g_guest_build_name); w.str(g_guest_build_rpx_sha256);
    w.u32(sizeof(Cpu)); w.u32(mem::kMem2End);
    // fieldGeneration is a per-process transition counter, not a map ID.
    w.str(pmcs::current_stage()); w.u32(ld32(0x100b5eec)); w.u32(ld32(0x100b5ec4));
    w.u32(mem::runtime_top());
    auto allocs=mem::runtime_alloc_log();
    w.u32(allocs.size());
    bool unmapped=false;
    unsigned argvSites=0;
    const bool trace=getenv("PMCS_SS_TRACE")!=nullptr;
    for (const auto& a : allocs) {
        const auto site=allocation_site(a.tag);
        if (trace)
            LOG("[pmcs-ss-alloc] addr=%08X bytes=%u rva=%llx site=%llx exactBuild=%d",
                a.addr,a.size,(unsigned long long)a.tag,(unsigned long long)site,int(site>>63));
        unmapped |= (site>>63)!=0;
        w.u32(a.addr); w.u32(a.size);
        // The previous CNFE01 v0.6.2 binary recorded the two 16-byte
        // main() argv allocations as raw RVAs. Match its entire layout,
        // including its exact build ID, only for that verified pair.
        if (previous062 && a.size==16 && site==0x131b90+0x4bc8 && argvSites==0) {
            w.u64((1ull<<63) | 0x144678);
            ++argvSites;
        } else if (previous062 && a.size==16 && site==0x131b90+0x4bd9 && argvSites==1) {
            w.u64((1ull<<63) | 0x144689);
            ++argvSites;
        } else w.u64(site);
    }
    if (previous062) {
        if (unmapped || argvSites!=2) { w.b.clear(); return; }
        w.str("7c240626bd2fb874e23a61668b3f6600b75d70fa31ab71820099f622ea230ac3");
    }
    if (unmapped) {
        // A raw RVA is meaningful only within this exact executable.
        static const auto hash=mods::hash::sha256_file(std::filesystem::u8path(host::executable_path()));
        w.str(hash);
    }
    auto functions=dispatch::host_functions();
    std::sort(functions.begin(),functions.end());
    for (const auto& [addr,name] : functions) { w.u32(addr); w.str(name); }
}

enum Section { Layout, Threads, Heaps, Files, Audio, Graphics, Units, Events, Queries, Time, Arrival, Paint, Count };
struct Image {
    Destination dest;
    bool legacy=false;
    pmcs::paint::Masks masks;
    std::vector<uint8_t> data;
    std::array<Reader,Count> section;
    std::vector<MemoryRegion> ranges;
    MemoryChunks chunks;
    state::Commit units,events;
    decltype(pmcs::samples) samples;

    void parse(bool old) {
        legacy=old;
        Reader r(data.data(),data.size());
        for (auto& s : section) {
            if (legacy && &s==&section[Paint]) break;
            const auto n=r.u32();
            auto start=r.p;
            require(r.ok && r.bytes(nullptr,n),"Truncated metadata");
            s=Reader(start,n);
        }
        // Reject static incompatibilities before the title starts Opening.
        // The field-dependent remainder is checked again with workers parked.
        auto abi=section[Layout];
        require(abi.str()==g_guest_build_name,"Wrong game region");
        require(abi.str()==g_guest_build_rpx_sha256,"Different game RPX");
        require(abi.u32()==sizeof(Cpu),"Incompatible CPU state");
        require(abi.u32()==mem::kMem2End && abi.ok,"Incompatible memory layout");
        std::string why;
        if (!threads_ss_validate(section[Threads],why) || !mem_ss_validate(section[Heaps],why) ||
            !gx2_ss_validate(section[Graphics],why)) throw std::runtime_error(why);
        require(read_regions(r,ranges,chunks),"Invalid sparse memory");
        units=state::prepare_units(section[Units]);
        events=state::prepare_events(section[Events]);
        require(units && events,"Invalid PMCS state");
        auto q=section[Queries];
        while (q.ok && !q.at_end()) {
            auto addr=q.u32();
            auto value=q.u64();
            require(q.ok && samples.emplace(addr,value).second,"Invalid visibility query");
        }
        require(section[Time].e-section[Time].p==8,"Invalid OS time");
        auto entry=section[Arrival];
        dest={entry.str(),entry.str(),entry.u8()};
        require(entry.ok && entry.at_end() && valid_stage(dest.stage) && valid_link(dest.link) &&
                dest.cleared<=1,"Invalid field destination");
        if (!legacy) {
            auto p=section[Paint];
            while (!p.at_end()) {
                const auto addr=p.u32();
                require(p.ok && pmcs::paint::address(addr) && masks.size()<pmcs::paint::maxMasks &&
                        !masks.contains(addr),"Invalid paint mask address");
                auto& pixels=masks[addr];
                require(p.bytes(pixels.data(),pixels.size()),"Truncated paint mask");
            }
        }
    }
};
thread_local const Image* checking=nullptr;

struct MemorySink {
    Writer& writer;
    bool bytes(const void* p,size_t n) { writer.bytes(p,n); return true; }
};

struct Freeze {
    ~Freeze() { threads::thaw(); }
};
bool safe_field() {
    return pmcs::fieldGeneration && !state::movie && state::field_ready() &&
           !state::event_active() && !state::shop_active() && !state::thing_active();
}
bool freeze(std::string& why,bool saving=false) {
    if (!threads::quiesce(75,why)) { why="Busy workers "+why; return false; }
    if (!safe_field()) { why="Use an idle field outside battles, movies and menus"; return false; }
    if (native_gate::controller()) { why="Native controller active"; return false; }
    if (!state::files_idle(why)) return false;
    pmcs::paint::captureRequested=saving;
    struct Done { ~Done(){ pmcs::paint::captureRequested=false; } } done;
    if (!gx2_ss_try_drain()) { why="GPU flips, masks or queries still pending"; return false; }
    return true;
}

bool capture(Writer& out,std::string& why,unsigned field,std::string& stage,uint32_t& step) {
    Freeze guard;
    if (!freeze(why,true)) return false;
    stage=pmcs::current_stage();
    require(!stage.empty() && field==pmcs::fieldGeneration,"Field changed during capture");
    step=ld32(0x100b5f94);
    std::array<Writer,Count> sections;
    if (!threads_ss_save(sections[Threads],why)) return false;
    layout(sections[Layout]);
    require(valid_stage(stage),"Unsupported field");
    // A transition without an explicit link uses the field's default entry.
    const auto link=current.stage==stage ? current.link : std::string{};
    require(valid_link(link),"Invalid field link");
    sections[Arrival].str(stage);
    sections[Arrival].str(link);
    sections[Arrival].u8(ld8(ld32(0x100b5eec)+0x60)!=0);
    for (auto& [addr,pixels] : pmcs::paint::transfer) {
        sections[Paint].u32(addr);
        sections[Paint].bytes(pixels.data(),pixels.size());
    }
    LOG("[pmcs-ss] Captured %zu character masks",pmcs::paint::transfer.size());
    pmcs::paint::transfer.clear();
    mem_ss_save(sections[Heaps]);
    fs_ss_save(sections[Files]);
    ax_ss_save(sections[Audio]);
    gx2_ss_save(sections[Graphics]);
    state::save_units(sections[Units]);
    state::save_events(sections[Events]);
    {
        std::lock_guard lock(pmcs::queryLock);
        for (auto [addr,value] : pmcs::samples) {
            sections[Queries].u32(addr);
            sections[Queries].u64(value);
        }
    }
    sections[Time].pod(os_time::bias());
    auto plan=plan_regions(regions(),mem::ptr,touched);
    size_t size=plan.size;
    for (auto& s : sections) size+=4+s.b.size();
    state::check_budget(size);
    out.b.reserve(size);
    for (auto& s : sections) {
        out.u32(s.b.size());
        if (!s.b.empty()) out.bytes(s.b.data(),s.b.size());
    }
    MemorySink sink{out};
    return stream_regions(sink,plan,mem::ptr);
}

bool restore(Image& image,std::string& why,bool& retry,unsigned field,const state::Receipt& receipt) {
    Freeze guard;
    retry=true;
    if (!freeze(why)) return false;
    retry=false;
    require(field==pmcs::fieldGeneration && receipt.stage==pmcs::current_stage(),"Enter the saved map first");
    auto& s=image.section;
    auto expected=regions();
    require(expected.size()==image.ranges.size(),"Memory layout changed");
    for (size_t i=0;i<expected.size();++i)
        require(expected[i].base==image.ranges[i].base && expected[i].size==image.ranges[i].size,
                "Memory layout changed");
    Writer live;
    layout(live);
    auto same=[](Reader r,const Writer& w,size_t skip=0) {
        return w.b.size()>=skip && size_t(r.e-r.p)==w.b.size() &&
               !memcmp(r.p+skip,w.b.data()+skip,w.b.size()-skip);
    };
    bool layoutMatches=same(s[Layout],live);
    if (!layoutMatches && size_t(s[Layout].e-s[Layout].p)==live.b.size()+4+64) {
        Writer previous;
        layout(previous,true);
        layoutMatches=!previous.b.empty() && same(s[Layout],previous);
    }
    if (!layoutMatches) {
        const auto r=s[Layout];
        size_t offset=0;
        while (offset<live.b.size() && offset<size_t(r.e-r.p) && r.p[offset]==live.b[offset]) ++offset;
        LOG("[pmcs-ss] Layout differs at %zu, saved=%zu live=%zu",offset,size_t(r.e-r.p),live.b.size());
        why="Field, runtime allocations or dispatch layout changed";
        return false;
    }
    live.b.clear();
    fs_ss_save(live);
    // Preserve the live readers when only the monotonic next handle differs.
    if (!fs_ss_check(s[Files],why) || !mem_ss_check(s[Heaps],why) ||
        !ax_ss_check(s[Audio],why) || !gx2_ss_check(s[Graphics],why)) return false;
    {
        checking=&image;
        struct Clear { ~Clear(){checking=nullptr;} } clear;
        require(snap_ld32(0x100b5f94)==receipt.step,"Saved counter mismatch");
        if (!threads_ss_check(s[Threads],why)) { retry=true; return false; }
    }
    auto files=state::prepare_files(s[Files],same(s[Files],live,4));
    require(bool(files),"Open files are incompatible with the saved map");
    const auto before=ld32(0x100b5f94);

    // No recoverable refusals below this point. Never thaw a partially
    // restored world if an existing SDK loader fails to allocate.
    try {
        {
            // Unprotect tracked textures before the bulk copy and stamp
            // restored pages (including pages zeroed by sparse restore).
            wwatch::HostWrite mem2(mem::kMem2Start,mem::kMem2End-mem::kMem2Start);
            wwatch::HostWrite mem1(mem::kMem1,mem::kMem1Size);
            restore_regions(image.ranges,image.chunks,mem::ptr,touched);
        }
        mem_ss_load(s[Heaps]);
        files();
        image.units();
        ax_ss_load(s[Audio]);
        pmcs::paint::transfer=std::move(image.masks);
        pmcs::paint::legacy=image.legacy;
        gx2_ss_load(s[Graphics]);
        {
            std::lock_guard lock(pmcs::queryLock);
            pmcs::samples.swap(image.samples);
        }
        image.events();
        state::reset_controls();
        state::reset_things();
        state::reset_shop();
        pmcs::expand::reset();
        pmcs::qol::reset_transient_state();
        current=std::move(image.dest);
        ++state::generation;
        rumble::reset();
        os_time::set_bias(s[Time].pod<int64_t>());
        threads_ss_load(s[Threads]);
        for (auto id : {Heaps,Audio,Graphics,Threads})
            if (!s[id].ok || !s[id].at_end()) fatal("Incomplete PMCS restore (section %d)",int(id));
    } catch (...) { fatal("PMCS restore failed after memory replacement"); }
    loadedFrame=render::frame_count();
    loadedStep=ld32(0x100b5f94);
    LOG("[pmcs-ss] Guest counter %u -> %u",before,uint32_t(loadedStep.load()));
    return true;
}

// Overlay, hotkeys and callbacks share one mailbox. The worker never touches
// guest memory. It only receives an owned byte buffer or an immutable receipt.
void enqueue(int slot,bool load,Done done) {
    // F6 and the slot picker can synthesize a title confirmation without a
    // VPAD press. Reject it now. The progress HUD already explains the wait.
    if (pmcs::warming()) {
        if (done) done(false,"Compiling shaders");
        return;
    }
    std::string why;
    {
        std::lock_guard lock(ui);
        if (slot<1 || slot>kSlots) why="Invalid slot";
        else if (closing || identity.empty()) why="Full states unavailable";
        else if (busy) why="State operation in progress";
        else if (!load && state::titleFailed) why="Restart or load a valid state before saving";
        else if (!slots[slot].error.empty()) why=slots[slot].error;
        else if (load && !slots[slot].receipt.bytes) why="Empty slot";
        else if (load && !from_title(slots[slot].receipt) && slots[slot].receipt.stage!=pmcs::current_stage()) why="Enter "+slots[slot].receipt.stage+" to load";
        else {
            request={slot,load,std::move(done),load && from_title(slots[slot].receipt)};
            busy=true;
        }
    }
    if (!why.empty()) {
        notice(why);
        if (done) done(false,why);
    }
}
struct Operation {
    Request job;
    unsigned field=0;
    int tries=0;
    unsigned stable=0;
    Clock::time_point deadline{};
    state::Receipt receipt;
    std::shared_future<state::Receipt> writing;
    std::future<std::unique_ptr<Image>> reading;
    std::unique_ptr<Image> image;
};
void finish(Operation& op,const std::string& why) {
    const bool ok=why.empty();
    const auto slot=op.job.slot;
    auto done=std::move(op.job.done);
    std::string text="Slot "+std::to_string(slot)+(ok?(op.job.load?" loaded":" saved"):" - "+why);
    if (ok && op.job.load) state::titleFailed=false;
    if (op.job.title) {
        if (!ok && route>=Route::Confirmed) {
            state::titleFailed=true;
            text+=". Saving disabled until retry or restart";
        }
        state::titleBootstrap=false;
        target={};
        route=Route::Idle;
    }
    op={};
    busy=false;
    notice(text);
    LOG("[pmcs-ss] %s",text.c_str());
    if (done) done(ok,why);
}
void pump(Operation& op) {
    if (!op.job.slot) {
        {
            std::lock_guard lock(ui);
            op.job=std::move(request);
            request={};
            op.field=pmcs::fieldGeneration;
            op.receipt=slots[op.job.slot].receipt;
        }
        if (op.job.title) {
            if (!from_title(op.receipt)) return finish(op,"Title no longer available");
            route=Route::Reading;
            LOG("[pmcs-ss] Title request slot=%d map=%s",op.job.slot,op.receipt.stage.c_str());
        } else if (!safe_field()) return finish(op,"Wait for an interactive field outside menus or battles");
        const auto file=path(op.job.slot);
        if (op.job.load) {
            notice("Reading full state...");
            const bool legacy=slots[op.job.slot].legacy;
            op.reading=std::async(std::launch::async,[file,receipt=op.receipt,legacy,context=scope(op.job.slot,legacy)] {
                auto image=std::make_unique<Image>();
                image->data=state::read_slot(file,receipt,context);
                image->parse(legacy);
                require(image->dest.stage==receipt.stage,"Field metadata mismatch");
                return image;
            });
        }
    }
    if (op.writing.valid()) {
        if (op.writing.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
        const auto receipt=op.writing.get();
        {
            std::lock_guard lock(ui);
            slots[op.job.slot]={receipt,{}};
        }
        LOG("[pmcs-ss] Committed slot=%d map=%s step=%u",op.job.slot,receipt.stage.c_str(),receipt.step);
        return finish(op,{});
    }
    if (op.reading.valid()) {
        if (op.reading.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
        op.image=op.reading.get();
        if (op.job.title) {
            if (!from_title(op.receipt)) return finish(op,"Title no longer available");
            require(field_exists(op.receipt.stage),"Missing field archive");
            select_target(op.image->dest);
            route=Route::Armed;
            op.deadline=Clock::now()+std::chrono::seconds(60);
            notice("Loading "+op.receipt.stage+"...");
        }
    }
    if (op.job.title && route!=Route::Field) {
        if (Clock::now()>op.deadline) return finish(op,"Title transition timed out");
        if (route==Route::Armed && !titleActive) return finish(op,"Title closed");
        if (route!=Route::Opening || op.field==pmcs::fieldGeneration ||
            !target.stage.empty() || current.stage!=op.receipt.stage ||
            pmcs::current_stage()!=op.receipt.stage || !safe_field()) {
            op.stable=0;
            return;
        }
        require(current.link==op.image->dest.link && current.cleared==op.image->dest.cleared,
                "GamePlay selected different entry parameters");
        if (++op.stable<12) return;
        op.field=pmcs::fieldGeneration;
        route=Route::Field;
        LOG("[pmcs-ss] Title reached interactive map=%s",op.receipt.stage.c_str());
    }
    if (op.field!=pmcs::fieldGeneration || !safe_field()) return finish(op,"Field no longer available");
    bool retry=true;
    std::string why;
    const auto start=Clock::now();
    if (op.job.load) {
        if (restore(*op.image,why,retry,op.field,op.receipt)) {
            LOG("[pmcs-ss] Restored slot=%d map=%s step=%u",op.job.slot,op.receipt.stage.c_str(),ld32(0x100b5f94));
            return finish(op,{});
        }
    } else {
        Writer out;
        std::string stage;
        uint32_t step{};
        if (capture(out,why,op.field,stage,step)) {
            LOG("[pmcs-ss] Captured %zu bytes in %.1f ms",out.b.size(),
                std::chrono::duration<double,std::milli>(Clock::now()-start).count());
            notice("Writing full state...");
            std::lock_guard lock(ui);
            require(!closing,"Game closing");
            pendingWrite=op.writing=std::async(std::launch::async,state::write_slot,path(op.job.slot),
                                             std::move(out.b),scope(op.job.slot),stage,step,op.receipt,
                                             scope(op.job.slot,slots[op.job.slot].legacy)).share();
            return;
        }
    }
    if (retry && ++op.tries<10) {
        if (op.tries==1) LOG("[pmcs-ss] Waiting: %s",why.c_str());
        return;
    }
    finish(op,why.empty()?"State unavailable":why);
}
void unsupported(Done done) {
    if (done) done(false,"Only numbered CNFE01 full states are supported");
}

// CNFE01 title update (0244025C). Seek within the active title layout.
// The guest still applies the final pose, sets its completion flag, starts
// the next clip and waits for the title field before accepting confirmation.
void seek_title_clip(Cpu* tmp,uint32_t layout,unsigned slot) {
    if (!layout) return;
    const auto player=ld32(layout+0x78);
    if (!player || !ld32(player)) return;
    const auto track=ld32(player)+slot*0x100;
    const auto clip=ld32(track+0xe8);
    if (!clip || ld8(track+0x55) || ld8(track+0xc0)) return;
    // Start the looping prompt on its visible beat. The other two tracks
    // (logo and fade) are one-shots and should run to completion.
    const auto end=ldf32(clip+8);
    const auto targetFrame=slot==1 ? end/3 : end;
    if (!(targetFrame>ldf32(track+0x4c))) return;
    // Use the native seek so the player also updates its animation clock.
    tmp->f[1].ps0=tmp->f[1].ps1=targetFrame;
    guest_call(tmp,0x02353c40,{track});
}

void advance_title(Cpu* c,unsigned phase) {
    static bool skipping=false;
    if (phase<6 || phase>10 || pmcs::warming() || !pmcs::scan_ready ||
        route!=Route::Idle || !pmcs::qol::titleSkip) {
        skipping=false;
        return;
    }
    const auto title=c->r[3];
    Cpu tmp=*c;
    if (!skipping) {
        if (phase==10) return;
        // Same mapped trigger (not held buttons) as the title at 0243FBA0.
        const auto pad=ld32(0x100b5edc);
        if (!pad || !ld32(pad) || !(guest_call(&tmp,ld32(ld32(pad)+0x1c),{pad}) & 0x100u)) return;
        skipping=true;
        LOG("[pmcs] Skip title animation at frame %llu",(unsigned long long)render::frame_count());
    }
    // Allow setup to complete if A was pressed during the first scan.
    if (phase==8 || phase==10) {
        const auto layout=guest_call(&tmp,0x02414a40,{title+0x60});
        if (phase==8) {
            seek_title_clip(&tmp,layout,0);
        } else {
            seek_title_clip(&tmp,layout,1);
            seek_title_clip(&tmp,layout,2);
            skipping=false;
        }
    } else if (phase==9) {
        seek_title_clip(&tmp,ld32(title+0x164),0); // sepia to full color
    }
}
} // namespace

extern "C" void pmcs_ss_title(Cpu* c) {
    if (!c->main_thread) return;
    const auto phase=ld32(c->r[3]+0x40);
    advance_title(c,phase);
    titleSeen=phase<=1 || (phase>=5 && phase<=11);
    static unsigned last=~0u;
    if (last!=phase) {
        LOG("[pmcs-ss] Title phase=%u frame=%llu",phase,(unsigned long long)render::frame_count());
        last=phase;
    }
}
extern "C" unsigned pmcs_ss_confirm(unsigned buttons) {
    if (pmcs::warming() || route==Route::Reading) return buttons & ~0x100u;
    if (route!=Route::Armed) return buttons;
    state::titleBootstrap=true;
    route=Route::Confirmed;
    LOG("[pmcs-ss] Title confirmed");
    return buttons | 0x100u;
}
extern "C" int pmcs_ss_opening() {
    if (route!=Route::Confirmed) {
#ifdef PMCS_STATE_PREVIEW
        // Disposable, scripted save process only. The restart process
        // obtains its destination exclusively from the verified slot.
        const char* test=getenv("PMCS_TEST_START_FIELD");
        const char* link=getenv("PMCS_TEST_START_LINK");
        if (test && getenv("WWHD_HIDDEN_WINDOWS") && getenv("WWHD_NO_HOST_INPUT") &&
            getenv("WWHD_TEST_POST_KEYS") && field_exists(test) && (!link || valid_link(link))) {
            select_target({test,link ? link : ""});
            LOG("[pmcs-ss] Test start field=%s",test);
            return 1;
        }
#endif
        return 0;
    }
    route=Route::Opening;
    LOG("[pmcs-ss] Title selected Opening");
    return 1;
}

extern "C" unsigned pmcs_ss_arg(unsigned kind,unsigned original) {
    if (target.stage.empty()) return original;
    return kind ? linkBuffer : mapBuffer;
}
extern "C" void pmcs_ss_field(Cpu* c) {
    if (!c->main_thread || c->r[3]!=ld32(0x100b5eec)) return;
    const auto map=mem::read_cstr(c->r[4]);
    const auto link=mem::read_cstr(c->r[5]);
    if (!map.starts_with("Fld_")) { current={}; return; }
    if (!target.stage.empty() && c->lr==0x024412A8u && map=="Fld_"+target.stage) {
        c->r[6]=target.cleared;
        target={};
    }
    current={map.substr(4),link,uint8_t(c->r[6]!=0)};
    LOG("[pmcs-ss] Field init map=%s link=%s cleared=%u lr=%08X",current.stage.c_str(),link.c_str(),current.cleared,c->lr);
}

void service(Cpu* c) {
    if (!c || !c->main_thread || c!=threads::current() || c->lr!=0x025DD644u ||
        !c->r[3] || c->r[3]!=ld32(0x100b5ec4)) return;
    titleActive=titleSeen;
    titleSeen=false;
    playable=pmcs::fieldGeneration && !state::movie && state::field_ready();
    if (loadedStep && playable && ld32(0x100b5f94)==loadedStep+60)
        LOG("[pmcs-ss] Running map=%s step=%u",pmcs::current_stage().c_str(),ld32(0x100b5f94));
    if (!busy.load(std::memory_order_acquire)) return;
    static Operation op;
    try { pump(op); }
    catch (const std::bad_alloc&) { finish(op,"Insufficient memory"); }
    catch (const std::exception& e) { finish(op,e.what()); }
}

uint32_t snap_ld32(uint32_t addr) {
    if (!checking) return 0;
    const auto offset=addr%(kMemoryChunk);
    const auto page=checking->chunks.find(addr-offset);
    if (page==checking->chunks.end() || offset>kMemoryChunk-4) return 0;
    uint32_t word;
    memcpy(&word,page->second+offset,4);
    return __builtin_bswap32(word);
}
std::string states_dir() { return host::config_dir()+"/states/CNFE01/v2.2"; }
SlotInfo slot_info(int n) {
    SlotInfo info;
    if (n<1 || n>kSlots) return info;
    std::lock_guard lock(ui);
    const auto& slot=slots[n];
    info.path=path(n);
    info.used=slot.receipt.bytes!=0 || !slot.error.empty();
    info.compatible=!pmcs::warming() && slot.receipt.bytes &&
                    (from_title(slot.receipt) || slot.receipt.stage==pmcs::current_stage());
    info.area=slot.receipt.stage;
    info.when=slot.error;
    if (slot.receipt.bytes) {
        const std::time_t t=slot.receipt.timestamp;
        std::tm local{};
        char text[40]{};
        if (!localtime_s(&local,&t)) std::strftime(text,sizeof(text),"%Y-%m-%d %H:%M:%S",&local);
        info.when=text;
    }
    return info;
}
void notice(const std::string& message) {
    std::lock_guard lock(ui);
    status=message;
    until=Clock::now()+std::chrono::seconds(5);
}
std::string last_message() {
    std::lock_guard lock(ui);
    if (Clock::now()<until) return status;
    return state::titleFailed ? "Load failed. Saving disabled until retry or restart" : std::string{};
}
void request_save(int n,Done done) { enqueue(n,false,std::move(done)); }
void request_save(int n) { request_save(n,{}); }
void request_save_full(int n) { request_save(n); }
void request_load(int n,Done done) { enqueue(n,true,std::move(done)); }
void request_load(int n) { request_load(n,{}); }
bool in_gameplay() { return playable; }
uint64_t last_load_frame() { return loadedFrame; }
uint64_t last_load_step() { return loadedStep; }
uint32_t last_load_counter() { return uint32_t(loadedStep.load()); }
bool full_states() { return true; }
bool full_states_forced() { return true; }
SavePath save_path() { return SavePath::Fast; }

// ABI for SDK objects shared with WWHD. No Zelda globals, guest calls,
// portable files, automatic saves or editor operations are used here.
void set_full_states(bool) {}
void set_save_path(SavePath) {}
void set_save_profile(const mods::save_profile::Selection&,const mods::save_profile::Paths&) {}
void request_save_portable(int) {}
void request_save_portable_file(const std::string&,Done done) { unsupported(done); }
void request_load_portable_file(const std::string&,Done done) { unsupported(done); }
void request_load_portable_file(const std::string&) {}
void request_save_full_file(const std::string&,Done done) { unsupported(done); }
void request_load_full_file(const std::string&,Done done) { unsupported(done); }
void request_warp(const Warp&,Done done) { unsupported(done); }
LinkPlace link_place() { return {}; }
std::string control_problem() { return "Unsupported in Color Splash"; }
std::string bug_report_text() { return {}; }
bool save_last_session(int) { return false; }
std::string at_start() { return "intro"; }
void set_at_start(const std::string&) {}
int auto_save_minutes() { return 0; }
void set_auto_save_minutes(int) {}
uint64_t seeded_arrival_frame() { return 0; }
uint64_t seeded_arrival_step() { return 0; }
uint32_t seeded_arrival_counter() { return 0; }
uint64_t last_arrival_frame() { return 0; }
bool test_load_quiet() { return false; }
uint64_t test_scenario_paused(uint64_t) { return 0; }
void test_origin_reseed() {}
} // namespace ss

void pmcs::state::discover_slots() {
    // Run once after profile selection and RPX verification, before starting guest threads.
    pmcs::manual::image_address();
    try {
        auto profile=std::filesystem::weakly_canonical(std::filesystem::u8path(config::save_dir)).generic_u8string();
        std::lock_guard lock(ss::ui);
        // Bump this contract for incompatible guest patches, CPU, thread
        // or section formats. Keep DPAPI, RPX, profile and slot binding.
        ss::identity="CNFE01-2.2-abi1|"+std::string(g_guest_build_rpx_sha256)+"|"+std::string(profile.begin(),profile.end());
        ss::legacyIdentity="62232b9a1e3d0bca9d365d38abdda216deee5b675d4b846b5c340a18ad10941d|"+
            std::string(g_guest_build_rpx_sha256)+"|"+std::string(profile.begin(),profile.end());
        for (int n=1;n<=ss::kSlots;++n) {
            try {
                auto file=open_slot(ss::path(n),false);
                if (!file && errno==ENOENT) continue;
                require(bool(file),"Cannot open state slot");
                Receipt r;
                bool legacy=false;
                try { r=read_header(file.get(),ss::scope(n)); }
                catch (const std::runtime_error&) {
                    require(std::fseek(file.get(),0,SEEK_SET)==0,"Cannot reread state header");
                    r=read_header(file.get(),ss::scope(n,true));
                    legacy=true;
                }
                require(ss::valid_stage(r.stage),"Unsupported saved field");
                LOG("[pmcs-ss] Discovered slot=%d map=%s step=%u",n,r.stage.c_str(),r.step);
                ss::slots[n]={r,{},legacy};
            } catch (const std::exception& e) {
                ss::slots[n]={{},e.what()};
                LOG("[pmcs-ss] Slot %d unavailable: %s",n,e.what());
            }
        }
    } catch (const std::exception& e) { LOG("[pmcs-ss] Startup failed: %s",e.what()); }
}

void pmcs::state::finish_writes() {
    // _Exit skips destructors. Only wait for an already dispatched file worker.
    // The guest may need the render lane, so never wait for a pending capture.
    std::shared_future<Receipt> writing;
    {
        std::lock_guard lock(ss::ui);
        ss::closing=true;
        writing=ss::pendingWrite;
    }
    if (writing.valid()) {
        try { writing.get(); }
        catch (const std::exception& e) { LOG("[pmcs-ss] Write at shutdown failed: %s",e.what()); }
    }
}

extern "C" void pmcs_savestate_tick(Cpu* c) { ss::service(c); }
