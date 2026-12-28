#include "gfx/vulkan/pmcs_shadows.h"
#include <cassert>

using namespace gfxvk::pmcs_shadows;

static_assert(valid_scale(1.0f) == 1.0f);
static_assert(valid_scale(1.5f) == 1.5f);
static_assert(valid_scale(2.0f) == 2.0f);
static_assert(valid_scale(3.0f) == 3.0f);
static_assert(valid_scale(0.0f) == 1.0f && valid_scale(2.5f) == 1.0f);

// The two shadow maps and their shared depth attachment use the same GX2 format.
static_assert(is_map(1024, 1024, 1, 1, 0x80e));
static_assert(!is_map(1280, 720, 1, 1, 0x011));
static_assert(!is_map(1280, 720, 1, 1, 0x80e));
static_assert(!is_map(1024, 1024, 1, 1, 0x01a));
static_assert(!is_map(1024, 1024, 2, 1, 0x80e));
static_assert(!is_map(1024, 1024, 1, 2, 0x80e));

int main() {
    assert(requested.load() == 1.0f);
}
