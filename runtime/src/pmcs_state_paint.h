// CNFE01 character paint is stored in tiled R8 render targets, not in
// the linear textures GX2DrawDone writes back to guest memory.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <map>

namespace pmcs::paint {
using Pixels=std::array<uint8_t,64*64>;
using Masks=std::map<uint32_t,Pixels>;
constexpr unsigned maxMasks=2048;
inline bool address(uint32_t a) {
    return a>=0x10000000 && a<=0x54000000-sizeof(Pixels) && !(a&255);
}
// The main thread hands off ownership only across synchronous GX2
// DrawDone commands, with game workers quiesced.
inline std::atomic<bool> captureRequested{};
inline Masks transfer;
inline bool legacy=false;
}
namespace gfxvk {
bool capture_paint_masks();
void restore_paint_masks();
}
