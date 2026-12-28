#pragma once
#include <atomic>
#include <cstdint>

namespace gfxvk::pmcs_shadows {
inline constexpr float scales[] = {1.0f, 1.5f, 2.0f, 3.0f};
inline std::atomic<float> requested{1.0f};

constexpr float valid_scale(float value) {
    for (float scale : scales)
        if (value == scale) return scale;
    return 1.0f;
}

// PMCS samples two R32_FLOAT maps (PS10/11) rendered with a shared Z buffer.
// Match the attachment descriptors, including during clears and image recreation.
// The screen depth, filtered mask and ordinary color textures are separate.
constexpr bool is_map(uint32_t width, uint32_t height, uint32_t slices, uint32_t mips,
                      uint32_t format) {
    return width == 1024 && height == 1024 && slices == 1 && mips == 1 && format == 0x80e;
}
} // namespace gfxvk::pmcs_shadows
