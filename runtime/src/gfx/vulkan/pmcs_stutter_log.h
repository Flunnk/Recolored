#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <mutex>

namespace rprof { uint64_t thread_cpu_ns(); }

namespace gfxvk::pmcs_stutter {

struct FrameCounters {
    uint64_t idleNs = 0;
    uint64_t execNs = 0;
    uint64_t execCpuNs = 0;
    uint64_t swapNs = 0;
    uint64_t trimNs = 0;
    uint64_t overlayNs = 0;
    uint64_t composeNs = 0;
    uint64_t submitNs = 0;
    uint64_t acquireNs = 0;
    uint64_t presentNs = 0;
    uint64_t flushNs = 0;
    uint64_t fenceWaitNs = 0;
    uint64_t pipeSyncNs = 0;
    uint64_t pipeWaitNs = 0;
    uint64_t shaderDecNs = 0;
    uint64_t imgCreateNs = 0;
    uint64_t wwatchNs = 0;
    uint64_t texUploadNs = 0;
    uint64_t writeBackNs = 0;
    uint64_t copySurfNs = 0;
    uint64_t cacheSaveNs = 0;
    uint64_t pmcsUploadNs = 0;
    uint32_t pipeSyncCnt = 0;
    uint32_t pipeWaitCnt = 0;
    uint32_t shaderDecCnt = 0;
    uint32_t imgCreateCnt = 0;
    uint32_t texUploads = 0;
    uint32_t texStagingAllocs = 0;
    uint32_t writeBacks = 0;
    uint32_t copySurfs = 0;
};

struct State {
    std::mutex ioLock;
    FILE* file = nullptr;
    bool opened = false;
    bool initialized = false;
    std::chrono::steady_clock::time_point lastSwapEnd{};
    std::chrono::steady_clock::time_point windowStart{};
    uint64_t windowFrames = 0;
    uint64_t windowSlowFrames = 0;
    double windowMaxFrameMs = 0.0;
    uint64_t totalFrames = 0;
    uint64_t totalSlowFrames = 0;
    double totalMaxFrameMs = 0.0;
    uint64_t winPipeSync = 0, winTexUp = 0, winTexAlloc = 0, winWB = 0, winCopy = 0;
    uint64_t totPipeSync = 0, totTexUp = 0, totTexAlloc = 0, totWB = 0, totCopy = 0;
    FrameCounters cur{};
    uint64_t execStartNs = 0;
    uint64_t execCpuStartNs = 0;
    uint64_t lastFrameCpuNs = 0;
};

inline State& state() {
    static State s;
    return s;
}

inline uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

inline void ensure_open_locked(State& s) {
    if (s.opened) return;
    s.opened = true;
    std::error_code ec;
    std::filesystem::create_directories("captures", ec);
    std::filesystem::remove("captures/stutter-previous.log", ec);
    std::filesystem::rename("captures/stutter.log", "captures/stutter-previous.log", ec);
    s.file = std::fopen("captures/stutter.log", "w");
    if (s.file) {
        std::fprintf(s.file,
            "# Recolored automatic slow-frame (>35 ms) diagnostic log\n"
            "# Columns: frame, frame_ms, mode/target, sim%%, pending_flips, warm(done/tot) | "
            "rcpu, ecpu, idle, exec, swap(tr/ov/cp/sb/aq/pr/fl/fn) | "
            "pSync, pWait, shDec, imgMk, ww, tex(ms/cnt/alloc), wb, copy, cache, wup\n");
        std::fflush(s.file);
    }
}

inline void add_idle(uint64_t ns) { state().cur.idleNs += ns; }
inline void exec_begin() {
    auto& s = state();
    s.execStartNs = now_ns();
    s.execCpuStartNs = rprof::thread_cpu_ns();
}
inline void exec_end() {
    auto& s = state();
    if (s.execStartNs) {
        s.cur.execNs += now_ns() - s.execStartNs;
        s.execStartNs = 0;
    }
    if (s.execCpuStartNs) {
        const uint64_t cpuNow = rprof::thread_cpu_ns();
        if (cpuNow >= s.execCpuStartNs) s.cur.execCpuNs += cpuNow - s.execCpuStartNs;
        s.execCpuStartNs = 0;
    }
}
inline void add_swap(uint64_t ns) { state().cur.swapNs += ns; }
inline void add_trim(uint64_t ns) { state().cur.trimNs += ns; }
inline void add_overlay(uint64_t ns) { state().cur.overlayNs += ns; }
inline void add_compose(uint64_t ns) { state().cur.composeNs += ns; }
inline void add_submit(uint64_t ns) { state().cur.submitNs += ns; }
inline void add_acquire(uint64_t ns) { state().cur.acquireNs += ns; }
inline void add_present(uint64_t ns) { state().cur.presentNs += ns; }
inline void add_flush(uint64_t ns) { state().cur.flushNs += ns; }
inline void add_fence_wait(uint64_t ns) { state().cur.fenceWaitNs += ns; }
inline void add_pipe_sync(uint64_t ns) {
    auto& c = state().cur;
    c.pipeSyncNs += ns;
    ++c.pipeSyncCnt;
}
inline void add_pipe_wait(uint64_t ns) {
    auto& c = state().cur;
    c.pipeWaitNs += ns;
    ++c.pipeWaitCnt;
}
inline void add_shader_dec(uint64_t ns) {
    auto& c = state().cur;
    c.shaderDecNs += ns;
    ++c.shaderDecCnt;
}
inline void add_img_create(uint64_t ns) {
    auto& c = state().cur;
    c.imgCreateNs += ns;
    ++c.imgCreateCnt;
}
inline void add_wwatch(uint64_t ns) { state().cur.wwatchNs += ns; }
inline void add_tex_upload(uint64_t ns) {
    auto& c = state().cur;
    c.texUploadNs += ns;
    ++c.texUploads;
}
inline void add_tex_staging_alloc() { ++state().cur.texStagingAllocs; }
inline void add_write_back(uint64_t ns) {
    auto& c = state().cur;
    c.writeBackNs += ns;
    ++c.writeBacks;
}
inline void add_copy_surf(uint64_t ns) {
    auto& c = state().cur;
    c.copySurfNs += ns;
    ++c.copySurfs;
}
inline void add_cache_save(uint64_t ns) { state().cur.cacheSaveNs += ns; }
inline void add_pmcs_upload(uint64_t ns) { state().cur.pmcsUploadNs += ns; }

inline void end_frame(uint64_t frame, bool nativeMode, int targetFps, float simPct, uint32_t pendingFlips,
                      uint32_t warmDone = 0, uint32_t warmTotal = 0) {
    auto& s = state();
    const auto now = std::chrono::steady_clock::now();
    const uint64_t nowCpu = rprof::thread_cpu_ns();
    const FrameCounters c = s.cur;
    s.cur = {};

    if (!s.initialized) {
        s.initialized = true;
        s.lastSwapEnd = now;
        s.windowStart = now;
        s.lastFrameCpuNs = nowCpu;
        std::lock_guard lock(s.ioLock);
        ensure_open_locked(s);
        return;
    }

    const double frameMs = std::chrono::duration<double, std::milli>(now - s.lastSwapEnd).count();
    s.lastSwapEnd = now;
    const uint64_t frameCpuNs = (nowCpu >= s.lastFrameCpuNs) ? (nowCpu - s.lastFrameCpuNs) : 0;
    s.lastFrameCpuNs = nowCpu;

    ++s.windowFrames;
    ++s.totalFrames;
    if (frameMs > s.windowMaxFrameMs) s.windowMaxFrameMs = frameMs;
    if (frameMs > s.totalMaxFrameMs) s.totalMaxFrameMs = frameMs;
    s.winPipeSync += c.pipeSyncCnt; s.totPipeSync += c.pipeSyncCnt;
    s.winTexUp += c.texUploads;     s.totTexUp += c.texUploads;
    s.winTexAlloc += c.texStagingAllocs; s.totTexAlloc += c.texStagingAllocs;
    s.winWB += c.writeBacks;        s.totWB += c.writeBacks;
    s.winCopy += c.copySurfs;       s.totCopy += c.copySurfs;

    // Slow threshold: >35 ms (catches drops even at 30 FPS and every noticeable hitch at 60-240 FPS).
    // Skip first 10 frames while swapchain/title initializes.
    const bool slow = (frame >= 10 && frameMs > 35.0);
    if (slow) {
        ++s.windowSlowFrames;
        ++s.totalSlowFrames;
        std::lock_guard lock(s.ioLock);
        ensure_open_locked(s);
        if (s.file) {
            constexpr double toMs = 1e-6;
            std::fprintf(s.file,
                "SLOW f=%llu dt=%.1fms %s/%d sim=%.1f%% pend=%u w=%u/%u | "
                "rcpu=%.1f ecpu=%.1f idle=%.1f exec=%.1f swap=%.1f(tr=%.1f ov=%.1f cp=%.1f sb=%.1f aq=%.1f pr=%.1f fl=%.1f fn=%.1f) | "
                "pSync=%.1f/%u pWait=%.1f/%u shDec=%.1f/%u imgMk=%.1f/%u ww=%.1f tex=%.1f/%u/%u wb=%.1f/%u copy=%.1f/%u cache=%.1f wup=%.1f\n",
                (unsigned long long)frame, frameMs, nativeMode ? "nat" : "leg", targetFps,
                double(simPct), pendingFlips, warmDone, warmTotal,
                frameCpuNs * toMs, c.execCpuNs * toMs,
                c.idleNs * toMs, c.execNs * toMs, c.swapNs * toMs,
                c.trimNs * toMs, c.overlayNs * toMs, c.composeNs * toMs, c.submitNs * toMs,
                c.acquireNs * toMs, c.presentNs * toMs, c.flushNs * toMs, c.fenceWaitNs * toMs,
                c.pipeSyncNs * toMs, c.pipeSyncCnt,
                c.pipeWaitNs * toMs, c.pipeWaitCnt,
                c.shaderDecNs * toMs, c.shaderDecCnt,
                c.imgCreateNs * toMs, c.imgCreateCnt,
                c.wwatchNs * toMs,
                c.texUploadNs * toMs, c.texUploads, c.texStagingAllocs,
                c.writeBackNs * toMs, c.writeBacks,
                c.copySurfNs * toMs, c.copySurfs,
                c.cacheSaveNs * toMs, c.pmcsUploadNs * toMs);
            std::fflush(s.file);
        }
    }

    const double winSec = std::chrono::duration<double>(now - s.windowStart).count();
    if (winSec >= 10.0) {
        std::lock_guard lock(s.ioLock);
        ensure_open_locked(s);
        if (s.file) {
            std::fprintf(s.file,
                "SUMMARY 10s f=%llu fps=%.1f %s/%d sim=%.1f%% slow=%llu/%llu max=%.1fms | "
                "pipe=%llu tex=%llu(alloc=%llu) wb=%llu copy=%llu\n",
                (unsigned long long)frame, s.windowFrames / winSec,
                nativeMode ? "nat" : "leg", targetFps, double(simPct),
                (unsigned long long)s.windowSlowFrames, (unsigned long long)s.windowFrames,
                s.windowMaxFrameMs,
                (unsigned long long)s.winPipeSync, (unsigned long long)s.winTexUp,
                (unsigned long long)s.winTexAlloc, (unsigned long long)s.winWB,
                (unsigned long long)s.winCopy);
            std::fflush(s.file);
        }
        s.windowStart = now;
        s.windowFrames = 0;
        s.windowSlowFrames = 0;
        s.windowMaxFrameMs = 0.0;
        s.winPipeSync = s.winTexUp = s.winTexAlloc = s.winWB = s.winCopy = 0;
    }
}

inline void shutdown() {
    auto& s = state();
    std::lock_guard lock(s.ioLock);
    ensure_open_locked(s);
    if (s.file) {
        std::fprintf(s.file,
            "SESSION END frames=%llu slow=%llu max=%.1fms | pipe=%llu tex=%llu(alloc=%llu) wb=%llu copy=%llu\n",
            (unsigned long long)s.totalFrames, (unsigned long long)s.totalSlowFrames, s.totalMaxFrameMs,
            (unsigned long long)s.totPipeSync, (unsigned long long)s.totTexUp,
            (unsigned long long)s.totTexAlloc, (unsigned long long)s.totWB,
            (unsigned long long)s.totCopy);
        std::fflush(s.file);
        std::fclose(s.file);
        s.file = nullptr;
    }
}

} // namespace gfxvk::pmcs_stutter
