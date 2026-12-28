// Standalone CPU checks. Compile with runtime/src/gfx/vulkan/pmcs_letters.cpp (C++20).
#include "../src/gfx/vulkan/pmcs_letters.h"
#include "../src/gfx/vulkan/bc_reference.h"
#include <algorithm>
#include <cassert>
#include <iostream>

using namespace pmcs::letters;

int main() {
    // Fingerprint alone must never substitute an unrelated texture layout.
    constexpr uint64_t coin = 0xb91ac024f02a72d6ull;
    assert(picture(coin, 96, 64, 0x433));
    assert(!picture(coin, 96, 64, 0x41a));
    assert(!picture(coin, 64, 96, 0x433));
    assert(!picture(coin + 1, 96, 64, 0x433));
    assert(picture(0x82026d0861d154e7ull, 834, 300, 0x433)); // large speech bubble
    assert(picture(0xcbc0eb2314aaab18ull, 264, 112, 0x41a)); // back button
    assert(picture(0x5a7b5793ee702abbull, 216, 92, 0x433)); // buy button

    // Every catalogued grayscale image, including future additions, must bypass
    // the font threshold. Reject a mismatched layout without leaking the flag.
    struct Entry { uint64_t key; unsigned w, h, fmt; };
    constexpr Entry catalog[] = {
#include "../src/gfx/vulkan/pmcs_ui_catalog.inc"
    };
    for (auto e : catalog) {
        bool preserve = false;
        assert(picture(e.key, e.w, e.h, e.fmt, &preserve));
        assert(preserve == (e.fmt == 0x34 || e.fmt == 0x35));
        assert(!picture(e.key, e.w + 1, e.h, e.fmt, &preserve) && !preserve);
    }

    // HammerBase, HammerBaseWLine, HammerFrm, empty paint tank and battle buttons.
    // These actual BC5 luminance/opacity values used to become 0 or 255.
    struct Sample { uint64_t key; unsigned w, h; uint8_t gray, opacity; };
    constexpr Sample samples[] = {
        {0x0da4cf2ef766af53ull, 168, 176, 9, 255},
        {0x6518a00ad0406d47ull, 168, 176, 254, 51},
        {0x66348ca18b7b09edull, 168, 176, 12, 238},
        {0xbad03c76e9c40880ull, 32, 120, 4, 255},
        // Back and Opponents share the two states of BtnSelBack.
        {0x4e96a8596f3542f1ull, 288, 104, 14, 255},
        {0x5a7cb6cc6f88a269ull, 288, 104, 40, 255},
        // Escape uses separate backgrounds, three effects and a progress meter.
        {0x8abe687126dbda1bull, 288, 104, 11, 255},
        {0xfce674372991cc5eull, 288, 104, 18, 255},
        {0xb09c26285264cc0eull, 288, 104, 34, 64},
        {0x407838a46f4cd852ull, 288, 104, 36, 191},
        {0xde77cdd6e8c484aeull, 288, 104, 255, 31},
        {0x2ccf1244c16adf53ull, 538, 84, 67, 255},
        {0xcd9238fa9803aeffull, 128, 128, 11, 255}, // battle name panel
        {0x5f8bb9c02a08ad0bull, 260, 98, 40, 255}, // shop back button
        {0x7d8639c98b84e4afull, 32, 28, 78, 255}, // timer
    };
    for (const auto& sample : samples) {
        bool tones = false;
        assert(picture(sample.key, sample.w, sample.h, 0x35, &tones) && tones);
        for (bool compress : {false, true}) {
            Sheet tile{4, 4, 1, 0x35, Bytes(16), {}, tones};
            tile.original[0] = sample.gray;
            tile.original[8] = sample.opacity;
            assert(prepare(tile, compress) == 0x07);
            assert(tile.original.size() == 32 && tile.enlarged.size() == 128);
            for (size_t i = 0; i < tile.enlarged.size(); i += 2) {
                assert(tile.enlarged[i] == sample.gray);
                assert(tile.enlarged[i+1] == sample.opacity);
            }
        }
    }
    bool tones = true;
    assert(picture(0x4085912e59f1c8b1ull, 104, 36, 0x433, &tones) && !tones); // Máx.

    // BC5 array, two planes and two layers with opposite coverage.
    Bytes blocks(32);
    blocks[0] = blocks[24] = 255;
    for (bool compress : {true, false}) {
        Sheet s{4, 4, 2, 0x35, blocks, {}};
        assert(prepare(s, compress) == (compress ? 0x35 : 7));
        if (compress) assert(s.original == blocks);
        else assert(s.original.size() == 64);
        assert(s.enlarged.size() == s.original.size() * 4);
        auto pixels = compress ? gfxvk::bc::decode(s.enlarged, 8, 8, 2, 5) : s.enlarged;
        const size_t stride = compress ? 4 : 2;
        for (size_t i = 0; i < 128; ++i) {
            assert(pixels[i*stride] == (i < 64 ? 255 : 0));
            assert(pixels[i*stride+1] == (i < 64 ? 0 : 255));
        }
    }

    // Non-block-aligned textures have partial final rows and columns.
    Sheet mask{7, 5, 1, 0x34, Bytes(32), {}};
    assert(prepare(mask, true) == 1);
    assert(mask.original.size() == 35 && mask.enlarged == Bytes(140));
    assert(picture(0x7b628ad6f36f4c34ull, 256, 256, 0x34, &tones) && tones);
    Sheet gray{4, 4, 1, 0x34, Bytes(8), {}, tones};
    gray.original[0] = 35;
    assert(prepare(gray, true) == 1 && gray.enlarged == Bytes(64, 35));
    Sheet colour{7, 5, 1, 0x433, Bytes(64), {}};
    assert(prepare(colour, true) == 0x41a);
    assert(colour.original.size() == 140 && colour.enlarged == Bytes(560));

    // An opaque button with a transparent margin must keep both regions.
    Sheet button{32, 24, 1, 0x41a, Bytes(32*24*4), {}};
    for (unsigned y=6; y<18; ++y)
        for (unsigned x=6; x<26; ++x) {
            auto* p = &button.original[4*(32*y+x)];
            p[0]=255; p[1]=144; p[2]=64; p[3]=255;
        }
    const auto original = button.original;
    assert(prepare(button, true) == 0x41a);
    assert(button.original == original && button.enlarged.size() == original.size()*4);
    assert(button.enlarged[3] == 0);
    for (unsigned c=0; c<4; ++c)
        assert(button.enlarged[4*(64*24+32)+c] == original[4*(32*12+16)+c]);
    // A bright translucent inset on dark paper must survive the shadow pass.
    // Its centre lies within the six-pixel spread of the opaque border.
    Sheet panel{32, 32, 1, 0x41a, Bytes(32*32*4), {}};
    for (int y=0; y<32; ++y)
        for (int x=0; x<32; ++x) {
            auto* p = &panel.original[4*(32*y+x)];
            const bool inset = x>=11 && x<21 && y>=11 && y<21;
            p[0]=p[1]=p[2]=inset ? 184 : 4;
            p[3]=inset ? 128 : 255;
        }
    assert(prepare(panel, true) == 0x41a);
    const auto* center = &panel.enlarged[4*(64*32+32)];
    assert(center[0]==184 && center[1]==184 && center[2]==184 && center[3]==128);
    assert(panel.enlarged[0]==4 && panel.enlarged[3]==255);
    Sheet invalid{32, 24, 1, 0x41a, Bytes(16), {}};
    assert(!prepare(invalid, false));
    std::cout << "PMCS HD UI tests passed\n";
}
