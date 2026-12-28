#pragma once
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace pmcs {
// CNFP01 issues one indexed quad between QueryBegin and QueryEnd.
// Carry its address in an unused context word in the ordered GX2 stream.
inline constexpr uint32_t queryReg = 0xa009;

// The game uses the visible sample count to set the strength of the sun glare.
// Keep the measured viewport's scale with each query until its submission retires.
struct VisibilityQuery {
    uint32_t address;
    float sx, sy;

    constexpr uint64_t guest_samples(uint64_t count) const {
        const double area = double(sx) * sy;
        if (!count || area == 1.0 || !(area > 0.0)) return count;
        const auto scaled = uint64_t(double(count) / area + 0.5);
        // Preserve visibility for tiny slivers and non-precise Vulkan queries.
        return scaled ? scaled : 1;
    }
};

inline std::mutex queryLock;
inline std::unordered_map<uint32_t,uint64_t> samples;
}
