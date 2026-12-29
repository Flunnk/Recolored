// Adapted from SomeComputerGuy/paintsplash v0.7.1-rc1, runtime/src/letters.cpp and letters.h.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>
#include <vector>

#include "pmcs_prompts.h"

namespace pmcs::letters {
using Bytes = std::vector<uint8_t>;
struct Sheet {
    uint32_t width, height, layers, format;
    Bytes original, enlarged;
    bool preserveTones = false;
    bool enlarge2x = true;
    prompts::TargetKind promptKind = prompts::TargetKind::None;
    prompts::PromptConfig promptConfig{};
    prompts::FontLayout fontLayout{};
    bool allowHdFallback = true;
};
// Input is untiled GX2 data. Output is two mip levels (when enlarge2x) or one mip (1x prompt-only)
// in the returned GX2 format.
uint32_t prepare(Sheet& sheet, bool compress);
bool picture(uint64_t hash, uint32_t width, uint32_t height, uint32_t format, bool* preserveTones = nullptr);
void enlarge(const uint8_t* in, int w, int h, uint8_t* out, bool crisp);
void enlarge_picture(const uint8_t* rgba, int w, int h, uint8_t* out);
std::vector<uint8_t> packed(const std::vector<uint8_t>* planes, int count, int w, int h);
}
