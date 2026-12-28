#pragma once
#include <atomic>
#include <cstdint>
#include <vector>

namespace gfxvk {
struct Surface;
namespace hd_ui {
inline std::atomic<bool> enabled{true};
Surface* replacement(Surface* source);
bool is_replacement(const Surface* surface);
void publish();
void shutdown();
// Read an already uploaded single-level guest texture, only if it is still current.
bool snapshot(Surface* source, std::vector<uint8_t>& out);
}
}
