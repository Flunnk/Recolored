// Dynamic BFRES shape rewriting for Color Splash Expand mode (16:10 .. 21.5:9).
// Derived from SomeComputerGuy/paintsplash runtime/src/drc_shapes.h (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "pmcs_expand_math.h"

namespace pmcs::drc_shapes {

uint32_t file_of(uint32_t model);
const char* name(uint32_t model);
void fit(uint32_t model, expand_math::Scale part, expand_math::Scale backdrop);
void fit_shade(uint32_t model, expand_math::Scale window);

struct Drawing {
    const char* shape;
    std::vector<expand_math::Piece> (*make)(expand_math::Scale part);
};

struct Pose {
    const char* bone;
    expand_math::Point move{};
    expand_math::Scale grow{1.0f, 1.0f};
};

struct Quad {
    const char* shape;
    float left = 0.0f;
    float right = 0.0f;
    float left_share = 0.0f;
    float right_share = 0.0f;
};

void draw(uint32_t model, int slot, std::span<const Drawing> drawings, expand_math::Scale part);
void pose(uint32_t model, std::span<const Pose> poses, float amount);
void spread(uint32_t model, std::span<const Quad> quads, float side);
void lower(uint32_t model, const char* bone, float closed, float extra);
void widen_page(uint32_t model, int page, int pattern, float side);
void fit_page(uint32_t model, int page, expand_math::Gaps gaps, expand_math::Scale part, bool sheet);
uint32_t changed_value(uint32_t model, const char* material, const char* value);
void reset_cache();

}  // namespace pmcs::drc_shapes
