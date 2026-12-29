#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "input_map.h"

namespace pmcs::prompts {

struct PromptConfig {
    input_map::FaceStyle face = input_map::FaceStyle::kOriginal;
    input_map::ShoulderStyle shoulders = input_map::ShoulderStyle::kOriginal;
    std::array<int, 4> buttons = {0, 1, 2, 3}; // Wii U A/B/X/Y -> host A/B/X/Y
    bool nintendo = false;
    // Short key labels when face == kKeyboard: A, B, X, Y, L, R, ZL, ZR, Plus, Minus.
    std::array<std::string, 10> keys{};

    bool active() const {
        return face != input_map::FaceStyle::kOriginal ||
               shoulders != input_map::ShoulderStyle::kOriginal;
    }
    bool operator==(const PromptConfig&) const = default;
};

// Reads the currently active prompt style and key labels from input_map.
PromptConfig current_config();

enum class TargetKind : uint8_t {
    None,
    ACKeyA0,      // Btl/ACKeyA.0 (96x96, 0x433, dim unpressed state)
    ACKeyA1,      // Btl/ACKeyA.1 (96x96, 0x433, active lit state)
    ManualBarA,   // Fld/Manual BarA (342x86, 0x433)
    ManualBarB,   // Fld/Manual BarB (342x86, 0x433)
    ManualBarX,   // Fld/Manual BarX (342x86, 0x433)
    ManualBarY,   // Fld/Manual BarY (342x86, 0x433)
    ManualSelect, // Fld/Manual BarSelect (368x86, 0x433)
    TxtNext,        // Cmn/TxtNext (224x56, 0x433)
    TxtSkip,        // Cmn/TxtSkip (224x56, 0x433)
    TxtMaybe224,    // 224x56 0x433 unknown hash (EUR language fallback; verified on decoded RGBA)
    WdwAccess,      // Cmn/WdwAccess Access (238x100, 0x433, floating yellow (A) action bubble)
    WdwAccessL,     // Cmn/WdwAccessL AccessL (230x120, 0x433, larger yellow (A) action bubble)
    ManualBg,       // Fld/Manual Bg (864x486, 0x433, GamePad diagram face & +/- buttons)
    TitlePushA,     // Title/Title.* lg_UI_Title_PushA (700x66, 0x433)
    TitlePushAMaybe,// 700x66 0x433 unknown hash (EUR language fallback; verified on decoded RGBA)
};

TargetKind classify_picture(uint64_t hash, uint32_t width, uint32_t height, uint32_t format);
TargetKind detect_txt_224(const uint8_t* rgba, int w, int h);
TargetKind detect_title_push_a(const uint8_t* rgba, int w, int h);

enum class FontIcon : uint8_t { FaceA, FaceB, FaceX, FaceY, L, R, ZL, ZR, Plus, Minus };

struct FontCell {
    FontIcon icon;
    uint16_t col = 0;
    uint16_t row = 0;
};

struct FontLayout {
    uint16_t cellW = 0;
    uint16_t cellH = 0;
    uint16_t cols = 0;
    uint16_t rows = 0;
    uint16_t sheetW = 0;
    uint16_t sheetH = 0;
    std::vector<FontCell> cells;
};

// Parses a NintendoWare BFFNT header (in a raw buffer or live guest RAM) and collects
// button glyph cells (U+E000..E005, U+E045..E046, U+E083..E086).
// `readGuest(addr, size)` must return a host pointer valid for `size` bytes, or nullptr.
bool parse_bffnt_layout(uint32_t ffntAddr, uint32_t tglpAddr,
                        uint32_t expectSheetW, uint32_t expectSheetH,
                        uint32_t mem2Start,
                        const std::function<const uint8_t*(uint32_t, size_t)>& readGuest,
                        FontLayout& out);

// Patches a decoded straight-alpha sRGB RGBA8 UI texture in place at integer `scale` (1 or 2).
// Returns true if pixels were modified.
bool patch_picture(TargetKind kind, const PromptConfig& cfg,
                   uint8_t* rgba, int w, int h, int scale);

// Stamps a menu/options (+ or -) button icon over a 1x Manual ribbon circle in straight RGBA8.
// Used by pmcs_manual.cpp for its custom Open Menu / Return to World Map rows.
bool stamp_menu_button(uint8_t* rgba, int w, int h, float cx, float cy,
                       bool isPlus, const PromptConfig& cfg);

// Patches button glyph cells in a 1-channel GX2 bottom-up font sheet (size sheetW*scale * sheetH*scale).
void patch_font_sheet(const FontLayout& layout, const PromptConfig& cfg,
                      uint8_t* alphaPlane, int scale);

} // namespace pmcs::prompts
