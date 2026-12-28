// Geometric box navigation for touch-dependent Color Splash menus (Museum/Gallery, Help tab).
// Derived from SomeComputerGuy/paintsplash runtime/src/menu_pad.cpp (MPL-2.0).
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once

#include <cstdint>
#include "pmcs_menu_pad_rules.h"

struct Cpu;

namespace pmcs::menupad {

struct FocusHudState {
    bool active = false;
    Box box{};
};

bool focus_hud_state(FocusHudState& out);
void reset();

// Pause Help tab navigation (keeps L/R tab switching owned by pmcs_controls.cpp).
// Returns true if Help tab navigation handled the frame's input.
bool step_help(uint32_t status, uint32_t page);

// Museum / Gallery list and card donation navigation.
// Returns true if Gallery navigation is active and handled input for this frame.
bool step_gallery(Cpu* c, uint32_t status);

}  // namespace pmcs::menupad
