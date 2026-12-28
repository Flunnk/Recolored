// Adapted from SomeComputerGuy/paintsplash v0.7.1-rc1, runtime/src/vk/vk_letters.cpp.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#ifdef PMCS_CNFP01
#include "pmcs_hd_ui.h"
#include "pmcs_letters.h"
#include "backend.h"
#include "deferred_dispatch.h"
#include "draw_thread_locks.h"
#include "runtime.h"
#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace gfxvk::hd_ui {
namespace {
using namespace pmcs::letters;
constexpr size_t maxResident = 128u << 20, maxPending = 64u << 20;
constexpr unsigned maxJobs = 24;

bool font(const Surface& s) {
    // FFNT sheet offsets are relocated to guest addresses during resource loading.
    constexpr unsigned offset = 0x2000 - 0x34;
    if ((s.format != 0x34 && s.format != 0x35) || s.width > 1024 || s.height > 1024 ||
        s.slices > 4 || s.addr < mem::kMem2Start + offset || s.addr >= mem::kMem2End) return false;
    const uint32_t head = s.addr - offset;
    return !memcmp(mem::ptr(head), "TGLP", 4) && ld32(head + 28) == s.addr &&
           ld8(head + 10) == s.slices && ld16(head + 24) == s.width && ld16(head + 26) == s.height;
}

struct Job {
    Sheet sheet;
    bool compress;
    uint32_t result = 0;
    std::atomic<bool> done{false};
};

// The worker owns only untiled copies. Vulkan, guest memory, and cache eviction
// stay on the render thread, including across a save-state load or slot change.
class Worker {
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::shared_ptr<Job>> work;
    bool closing = false;
    std::thread thread;

    void run() {
        for (;;) {
            std::shared_ptr<Job> job;
            {
                std::unique_lock guard(lock);
                wake.wait(guard, [&]{ return closing || !work.empty(); });
                if (closing) return;
                job = std::move(work.front());
                work.pop_front();
            }
            try { job->result = prepare(job->sheet, job->compress); }
            catch (const std::exception&) { job->result = 0; }
            job->done.store(true, std::memory_order_release);
        }
    }
public:
    void enqueue(const std::shared_ptr<Job>& job, bool priority) {
        std::lock_guard guard(lock);
        if (!thread.joinable()) thread = std::thread([this] { run(); });
        if (priority) work.push_front(job);
        else work.push_back(job);
        wake.notify_one();
    }
    void cancel() {
        std::lock_guard guard(lock);
        work.clear();
    }
    ~Worker() {
        {
            std::lock_guard guard(lock);
            closing = true;
            work.clear();
        }
        wake.notify_one();
        if (thread.joinable()) thread.join();
    }
};

struct Entry {
    Surface image;
    std::shared_ptr<Job> job;
    uint32_t width, height, layers, format;
    size_t reserved;
    uint64_t used;
};
struct Cache {
    std::unordered_map<uint64_t, Entry> items;
    size_t resident = 0, pending = 0;
    unsigned jobs = 0;
    Worker worker;
};
std::unique_ptr<Cache> cache;
bool active = false;
const bool trace = std::getenv("PMCS_HD_UI_LOG") != nullptr;

void upload(Surface& image, const Job& job) {
    const auto& sheet = job.sheet;
    image.width = sheet.width * 2;
    image.height = sheet.height * 2;
    image.slices = sheet.layers;
    image.dim = sheet.layers > 1 ? 5 : 1;
    image.mips = 2;
    image.format = job.result;
    image.fmt = format_info(image.format, false);
    end_encoder();
    create_surface_image(&image, false);
    transition_image(&image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    const size_t offset = (sheet.enlarged.size() + 15) & ~size_t(15);
    const auto stage = allocate_upload(offset + sheet.original.size(), 16);
    memcpy(stage.mapped, sheet.enlarged.data(), sheet.enlarged.size());
    memcpy(static_cast<uint8_t*>(stage.mapped) + offset, sheet.original.data(), sheet.original.size());
    VkBufferImageCopy copies[2]{};
    for (unsigned i = 0; i < 2; ++i) {
        copies[i].bufferOffset = stage.offset + (i ? offset : 0);
        copies[i].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, sheet.layers};
        copies[i].imageExtent = {image.width >> i, image.height >> i, 1};
    }
    record::vkCmdCopyBufferToImage(command_buffer(), stage.buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 2, copies);
    transition_image(&image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    ++g_surface_epoch;
}

void clear() {
    if (!cache) return;
    cache->worker.cancel();
    for (auto& [key, entry] : cache->items) destroy_surface_image(&entry.image);
    cache->items.clear();
    cache->resident = cache->pending = cache->jobs = 0;
}
} // namespace

Surface* replacement(Surface* s) {
    if (!active || s->gpuWritten || s->isDepth || s->dirty || s->mips != 1 || !s->contentHash ||
        (s->dim != 1 && s->dim != 5) || (s->format != 0x433 && s->format != 0x41a &&
        s->format != 0x34 && s->format != 0x35)) return nullptr;
    draw_locks::Guard guard(draw_locks::kSurfaces);
    auto& c = *cache;
    const uint64_t key = s->contentHash;
    if (auto it = c.items.find(key); it != c.items.end()) {
        auto& e = it->second;
        if (e.format != s->format || e.width != s->width || e.height != s->height || e.layers != s->slices) return nullptr;
        e.used = R.frame;
        if (!e.image.image) return nullptr;
        if (trace && !e.image.lastUsedFrame) LOG("[HD UI] bound %016llx %ux%u", (unsigned long long)key, e.width, e.height);
        e.image.lastUsedFrame = R.frame;
        return &e.image;
    }
    if (c.jobs >= maxJobs) return nullptr;
    const bool glyph = font(*s);
    bool preserveTones = false;
    if (!glyph && (s->slices != 1 || !picture(key, s->width, s->height, s->format, &preserveTones))) return nullptr;

    // Bound both work in flight and completed images awaiting publication.
    const size_t bytes = size_t(s->width) * s->height * s->slices *
                         (s->format == 0x34 ? 1 : s->format == 0x35 ? 2 : 4) * 5;
    if (bytes + c.pending > maxPending) return nullptr;
    auto job = std::make_shared<Job>();
    job->sheet = {s->width, s->height, s->slices, s->format, {}, {}, preserveTones};
    job->compress = !s->bcDecoded;
    if (!snapshot(s, job->sheet.original)) return nullptr;
    try { c.worker.enqueue(job, glyph || s->width * s->height <= 8192); }
    catch (const std::system_error& ex) {
        LOG("[HD UI] cannot start texture worker: %s", ex.what());
        enabled = false;
        return nullptr;
    }
    auto& entry = c.items[key];
    entry.job = std::move(job);
    entry.width = s->width;
    entry.height = s->height;
    entry.layers = s->slices;
    entry.format = s->format;
    entry.reserved = bytes;
    entry.used = R.frame;
    c.pending += bytes;
    ++c.jobs;
    return nullptr;
}

bool is_replacement(const Surface* s) {
    // HD companions have no guest address. Verify ownership before changing a sampler.
    if (!active || s->addr || s->mips != 2 || !s->contentHash) return false;
    draw_locks::Guard guard(draw_locks::kSurfaces);
    auto it = cache->items.find(s->contentHash);
    return it != cache->items.end() && &it->second.image == s;
}

void publish() {
    // Called at swap, after all draw threads have joined. Descriptors can only
    // switch between the original and its companion at a frame boundary.
    const bool requested = enabled.load(std::memory_order_relaxed);
    if (active != requested) {
        if (requested && !cache) cache = std::make_unique<Cache>();
        if (!requested) clear();
        active = requested;
        ++g_surface_epoch;
        LOG("[HD UI] %s", active ? "enabled" : "disabled");
    }
    if (!active || !cache->jobs) return;
    auto& c = *cache;
    size_t uploaded = 0;
    unsigned count = 0;
    for (auto& [key, e] : c.items) {
        if (!e.job || !e.job->done.load(std::memory_order_acquire)) continue;
        auto job = std::move(e.job);
        --c.jobs;
        c.pending -= e.reserved;
        if (!job->result) continue;
        try {
            upload(e.image, *job);
            e.image.contentHash = key;
            c.resident += e.image.allocationBytes;
            uploaded += e.image.allocationBytes;
            if (trace) LOG("[HD UI] ready %016llx %ux%u x%u fmt %x -> %ux%u (%zu KiB cached)",
                (unsigned long long)key, e.width, e.height, e.layers, e.format,
                e.image.width, e.image.height, c.resident / 1024);
        } catch (const std::exception& ex) {
            destroy_surface_image(&e.image);
            LOG("[HD UI] keeping original %ux%u: %s", e.width, e.height, ex.what());
        }
        if (++count == 6 || uploaded >= (4u << 20)) break;
    }
    while (c.resident > maxResident) {
        auto victim = c.items.end();
        for (auto it = c.items.begin(); it != c.items.end(); ++it)
            if (it->second.image.image && (victim == c.items.end() || it->second.used < victim->second.used))
                victim = it;
        if (victim == c.items.end()) break;
        c.resident -= victim->second.image.allocationBytes;
        destroy_surface_image(&victim->second.image);
        c.items.erase(victim);
    }
}

void shutdown() {
    active = false;
    clear();
    cache.reset();
}
}
#endif
