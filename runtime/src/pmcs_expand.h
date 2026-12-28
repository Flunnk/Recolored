// Real Ultrawide / Expand mode (16:10 .. 21.5:9) for Paper Mario: Color Splash.
// Derived from SomeComputerGuy/paintsplash title_view.cpp, drc_cards.cpp, and drc_lists.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <cstdint>
#include "pmcs_expand_math.h"

struct Cpu;

namespace pmcs::expand {

using expand_math::OverlayAnchor;

// Call once per GX2SwapScanBuffers on the game thread.
// Restores widened cameras from the frame just completed, latches next frame's
// Expand view, and returns the aspect ratio that surfaces.cpp should use for
// the frame being swapped now.
float on_swap(Cpu* c, float requestedAspect);

// Clear cached guest pointers on save-state load or reset.
void reset();

float wide();
float tall();
bool active();
bool drc_full_page();
float dark_sides();

// Map normalized display touch coordinates (u, v) on the game picture into
// guest DRC normalized coordinates (tx, ty). Returns false when a press lands
// in side margins of a centered 16:9 menu and clampOutside is false.
bool map_touch(float u, float v, float& tx, float& ty, bool clampOutside);

// Map authored 1280x720 DRC coordinates (gx, gy) into window pixels given the
// main game picture box (bx, by, bw, bh).
void map_overlay_point(float gx, float gy,
                       float bx, float by, float bw, float bh,
                       float& sx, float& sy, float& scale,
                       OverlayAnchor anchor = OverlayAnchor::Guest,
                       bool pinTop = false);

}  // namespace pmcs::expand
