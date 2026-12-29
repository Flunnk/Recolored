// Standalone host test for pmcs_prompts + pmcs_letters integration.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "gfx/vulkan/bc_reference.h"
#include "gfx/vulkan/pmcs_letters.h"
#include "gfx/vulkan/pmcs_prompts.h"

// Minimal input_map stubs so pmcs_prompts.cpp links standalone without the full runtime.
namespace input_map {
std::array<ShortcutBinding, kShortcutCount> shortcut_defaults() { return {}; }
static PromptStyle g_style{};
static Mapping g_mapping{};
PromptStyle active_prompt_style() { return g_style; }
Mapping current() { return g_mapping; }
std::string prompt_key_label(const Mapping&, int a) {
    static constexpr const char* k[10] = {"Z", "X", "C", "V", "Q", "E", "1", "3", "Return", "Tab"};
    return (a >= 0 && a < 10) ? k[a] : "?";
}
} // namespace input_map

namespace {

using namespace pmcs::prompts;
using namespace pmcs::letters;
namespace fs = std::filesystem;

std::vector<uint8_t> read_bin(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    assert(f && "missing input file");
    return {std::istreambuf_iterator<char>(f), {}};
}

std::vector<uint8_t> decompress_lz(const fs::path& p) {
    const auto d = read_bin(p);
    const size_t sz = size_t(d[4]) | (size_t(d[5]) << 8) | (size_t(d[6]) << 16);
    assert(d[8] == 0x13 && d[12] == 0x11 && sz > 0);
    std::vector<uint8_t> out;
    out.reserve(sz);
    size_t pos = 16;
    while (out.size() < sz) {
        const uint8_t flags = d[pos++];
        for (int bit = 7; bit >= 0 && out.size() < sz; --bit) {
            if (!((flags >> bit) & 1)) { out.push_back(d[pos++]); continue; }
            uint32_t tok = (uint32_t(d[pos]) << 8) | d[pos + 1];
            pos += 2;
            const uint32_t kind = tok >> 12;
            size_t len = kind + 1;
            if (kind < 2) {
                for (uint32_t k = 0; k < 1 + kind; ++k) tok = (tok << 8) | d[pos++];
                len = ((tok >> 12) & 0xFFFFu) + (kind ? 273u : 17u);
            }
            const size_t off = (tok & 0xFFFu) + 1;
            for (size_t k = 0; k < len && out.size() < sz; ++k)
                out.push_back(out[out.size() - off]);
        }
    }
    return out;
}

uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
int32_t be32s(const uint8_t* p) { return int32_t(be32(p)); }

// Minimal GX2 2D thin macro-tiled (mode 4, swizzle 0) untiler for BC3/BC4.
size_t elem_index(int x, int y, int bpp) {
    auto b = [](int v, int i) { return (v >> i) & 1; };
    int bits[6];
    if (bpp == 64) {
        bits[0] = b(x, 0); bits[1] = b(y, 0); bits[2] = b(x, 1);
        bits[3] = b(x, 2); bits[4] = b(y, 1); bits[5] = b(y, 2);
    } else if (bpp == 128) {
        bits[0] = b(y, 0); bits[1] = b(x, 0); bits[2] = b(x, 1);
        bits[3] = b(x, 2); bits[4] = b(y, 1); bits[5] = b(y, 2);
    } else {
        bits[0] = b(x, 0); bits[1] = b(x, 1); bits[2] = b(y, 0);
        bits[3] = b(x, 2); bits[4] = b(y, 1); bits[5] = b(y, 2);
    }
    size_t idx = 0;
    for (int i = 0; i < 6; ++i) idx |= size_t(bits[i]) << i;
    return idx;
}

size_t surf_addr_mode4(int ex, int ey, int epitch, int bpp) {
    const size_t pix = elem_index(ex, ey, bpp) * (bpp / 8);
    int pipe = ((ey >> 3) ^ (ex >> 3)) & 1;
    int bank = (ey >> 4) & 3;
    bank = ((bank >> 1) | (bank << 1)) & 3;
    bank = (bank ^ (ex >> 3)) & 3;
    const size_t macro_bytes = size_t(32) * 16 * bpp / 8;
    size_t off = ((((ex / 32) + (epitch / 32) * (ey / 16)) * macro_bytes) >> 3) + pix;
    off = ((off & ~size_t(0xFF)) << 3) | (off & 0xFF);
    return off | (size_t(pipe) << 8) | (size_t(bank) << 9);
}

std::vector<uint8_t> untile_bc(const uint8_t* src, int w, int h, int pitchBlocks, int bcType) {
    const int bpp = bcType == 4 ? 64 : 128;
    const int bsz = bpp / 8;
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    std::vector<uint8_t> lin(size_t(bw) * bh * bsz);
    for (int ey = 0; ey < bh; ++ey) {
        for (int ex = 0; ex < bw; ++ex) {
            const size_t off = surf_addr_mode4(ex, ey, pitchBlocks, bpp);
            std::memcpy(lin.data() + (size_t(ey) * bw + ex) * bsz, src + off, bsz);
        }
    }
    return lin;
}

void write_png(const fs::path& p, int w, int h, const uint8_t* rgba) {
    auto crc32_buf = [](const uint8_t* data, size_t n) -> uint32_t {
        uint32_t c = 0xFFFFFFFFu;
        for (size_t i = 0; i < n; ++i) {
            c ^= data[i];
            for (int b = 0; b < 8; ++b) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
        return ~c;
    };
    auto adler32_buf = [](const uint8_t* data, size_t n) -> uint32_t {
        uint32_t a = 1, b = 0;
        for (size_t i = 0; i < n; ++i) { a = (a + data[i]) % 65521u; b = (b + a) % 65521u; }
        return (b << 16) | a;
    };
    auto chunk = [&](std::vector<uint8_t>& out, const char tag[4], const uint8_t* data, size_t n) {
        uint32_t len = uint32_t(n);
        out.push_back(uint8_t(len >> 24)); out.push_back(uint8_t(len >> 16));
        out.push_back(uint8_t(len >> 8));  out.push_back(uint8_t(len));
        size_t start = out.size();
        out.insert(out.end(), tag, tag + 4);
        out.insert(out.end(), data, data + n);
        uint32_t crc = crc32_buf(out.data() + start, 4 + n);
        out.push_back(uint8_t(crc >> 24)); out.push_back(uint8_t(crc >> 16));
        out.push_back(uint8_t(crc >> 8));  out.push_back(uint8_t(crc));
    };
    std::vector<uint8_t> raw;
    raw.reserve(size_t(h) * (1 + size_t(w) * 4));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba + size_t(y) * w * 4, rgba + size_t(y + 1) * w * 4);
    }
    // Uncompressed zlib stream (stored deflate blocks)
    std::vector<uint8_t> zbuf{0x78, 0x01};
    size_t pos = 0;
    while (pos < raw.size()) {
        const size_t n = std::min<size_t>(65535u, raw.size() - pos);
        const bool last = (pos + n == raw.size());
        zbuf.push_back(last ? 1 : 0);
        zbuf.push_back(uint8_t(n & 0xFF));
        zbuf.push_back(uint8_t(n >> 8));
        zbuf.push_back(uint8_t((~n) & 0xFF));
        zbuf.push_back(uint8_t(((~n) >> 8) & 0xFF));
        zbuf.insert(zbuf.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    const uint32_t adl = adler32_buf(raw.data(), raw.size());
    zbuf.push_back(uint8_t(adl >> 24)); zbuf.push_back(uint8_t(adl >> 16));
    zbuf.push_back(uint8_t(adl >> 8));  zbuf.push_back(uint8_t(adl));

    std::vector<uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    uint8_t ihdr[13] = {
        uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w),
        uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h),
        8, 6, 0, 0, 0
    };
    chunk(png, "IHDR", ihdr, 13);
    chunk(png, "IDAT", zbuf.data(), zbuf.size());
    chunk(png, "IEND", nullptr, 0);
    std::ofstream f(p, std::ios::binary);
    f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
}

struct FoundTex { int w, h, pitch, fmt; std::vector<uint8_t> untiled; };
FoundTex load_ftex(const fs::path& bfresLz, const std::string& wantName) {
    const auto d = decompress_lz(bfresLz);
    for (size_t i = 0; i + 180 <= d.size(); ++i) {
        if (std::memcmp(d.data() + i, "FTEX", 4) != 0) continue;
        const size_t nameOff = i + 168 + be32s(d.data() + i + 168);
        if (nameOff >= d.size()) continue;
        const char* nm = reinterpret_cast<const char*>(d.data() + nameOff);
        if (wantName != nm) continue;
        const int w = int(be32(d.data() + i + 8));
        const int h = int(be32(d.data() + i + 12));
        const int fmt = int(be32(d.data() + i + 24));
        const int pitch = int(be32(d.data() + i + 64));
        const size_t dataOff = i + 176 + be32s(d.data() + i + 176);
        return {w, h, pitch, fmt, untile_bc(d.data() + dataOff, w, h, pitch, fmt & 15)};
    }
    assert(false && "texture not found");
    return {};
}

PromptConfig ps_cfg() {
    PromptConfig c;
    c.face = input_map::FaceStyle::kPlayStation;
    c.shoulders = input_map::ShoulderStyle::kNumbered;
    c.buttons = {0, 1, 2, 3};
    return c;
}

PromptConfig xbox_cfg() {
    PromptConfig c;
    c.face = input_map::FaceStyle::kXbox;
    c.shoulders = input_map::ShoulderStyle::kXbox;
    c.buttons = {0, 1, 2, 3};
    return c;
}

PromptConfig kb_cfg() {
    PromptConfig c;
    c.face = input_map::FaceStyle::kKeyboard;
    c.shoulders = input_map::ShoulderStyle::kOriginal;
    c.keys = {"Z", "X", "C", "V", "Q", "E", "1", "3", "ENT", "TAB"};
    return c;
}

} // namespace

int main(int argc, char** argv) {
    const fs::path game = (argc > 1) ? argv[1] : "data-pmcs/game/content";
    const fs::path outDir = (argc > 2) ? argv[2] : "C:/Users/Ernestoilet/.gemini/antigravity/brain/4ae45127-7dd0-45e9-85ce-d93df6895983/scratch";
    fs::create_directories(outDir);

    // 1. Verify all 13 USA hashes classify properly
    assert(classify_picture(0x3c8f6f4536e9ca7full, 96, 96, 0x433) == TargetKind::ACKeyA0);
    assert(classify_picture(0x107f4f82851d58f4ull, 96, 96, 0x433) == TargetKind::ACKeyA1);
    assert(classify_picture(0x8145b3c8e2155ed0ull, 342, 86, 0x433) == TargetKind::ManualBarA);
    assert(classify_picture(0x4d7b77dc47ea000dull, 342, 86, 0x433) == TargetKind::ManualBarB);
    assert(classify_picture(0xf1d0f0f48b5c2280ull, 342, 86, 0x433) == TargetKind::ManualBarX);
    assert(classify_picture(0xd36082622d69f8f0ull, 342, 86, 0x433) == TargetKind::ManualBarY);
    assert(classify_picture(0xb35af085002c11d8ull, 368, 86, 0x433) == TargetKind::ManualSelect);
    assert(classify_picture(0xd075240c05a9bd1bull, 224, 56, 0x433) == TargetKind::TxtNext);
    assert(classify_picture(0xeac60659bd0a0cf1ull, 224, 56, 0x433) == TargetKind::TxtNext);
    assert(classify_picture(0x21948f5211bb794full, 224, 56, 0x433) == TargetKind::TxtNext);
    assert(classify_picture(0xf0fc3d69a6bf2242ull, 224, 56, 0x433) == TargetKind::TxtSkip);
    assert(classify_picture(0x07b8f77e39d98261ull, 224, 56, 0x433) == TargetKind::TxtSkip);
    assert(classify_picture(0x99e63d2b2d1efdf7ull, 224, 56, 0x433) == TargetKind::TxtSkip);
    assert(classify_picture(0xdeadbeefcafebabeull, 224, 56, 0x433) == TargetKind::TxtMaybe224);
    assert(classify_picture(0x4492e014b767c044ull, 238, 100, 0x433) == TargetKind::WdwAccess);
    assert(classify_picture(0x43020b097dd0bc93ull, 230, 120, 0x433) == TargetKind::WdwAccessL);
    assert(classify_picture(0xa1d43c40d25939daull, 864, 486, 0x433) == TargetKind::ManualBg);
    assert(classify_picture(0xedc5ff5d79271d67ull, 700, 66, 0x433) == TargetKind::TitlePushA);
    assert(classify_picture(0x6c96f960b3a1c9b6ull, 700, 66, 0x433) == TargetKind::TitlePushA);
    assert(classify_picture(0xe0ddd2dffc326b42ull, 700, 66, 0x433) == TargetKind::TitlePushA);
    assert(classify_picture(0xdeadbeefcafebabeull, 700, 66, 0x433) == TargetKind::TitlePushAMaybe);
    assert(classify_picture(0xdeadbeefcafebabeull, 128, 128, 0x433) == TargetKind::None);
    std::puts("[OK] hash classification");

    // 2. Test ACKeyA0 / ACKeyA1 invariants + 2x PS previews
    const auto ac0 = load_ftex(game / "Graphics/UI/Btl/ACKeyA.bfres.lz", "ACKeyA.0");
    const auto ac1 = load_ftex(game / "Graphics/UI/Btl/ACKeyA.bfres.lz", "ACKeyA.1");
    {
        Sheet s0{uint32_t(ac0.w), uint32_t(ac0.h), 1, 0x433, ac0.untiled, {}, false, true, TargetKind::ACKeyA0, ps_cfg(), {}};
        assert(prepare(s0, true) == 0x41a);
        uint8_t maxA0 = 0;
        for (size_t i = 3; i < s0.enlarged.size(); i += 4) maxA0 = std::max(maxA0, s0.enlarged[i]);
        assert(maxA0 <= 140);
        write_png(outDir / "preview_ps_ACKeyA0_2x.png", ac0.w * 2, ac0.h * 2, s0.enlarged.data());

        Sheet s1{uint32_t(ac1.w), uint32_t(ac1.h), 1, 0x433, ac1.untiled, {}, false, true, TargetKind::ACKeyA1, ps_cfg(), {}};
        assert(prepare(s1, true) == 0x41a);
        uint8_t maxA1 = 0;
        for (size_t i = 3; i < s1.enlarged.size(); i += 4) maxA1 = std::max(maxA1, s1.enlarged[i]);
        assert(maxA1 == 255);
        write_png(outDir / "preview_ps_ACKeyA1_2x.png", ac1.w * 2, ac1.h * 2, s1.enlarged.data());

        // 1x prompt-only mode (HD Interface Off)
        Sheet s1_1x{uint32_t(ac1.w), uint32_t(ac1.h), 1, 0x433, ac1.untiled, {}, false, false, TargetKind::ACKeyA1, xbox_cfg(), {}};
        assert(prepare(s1_1x, true) == 0x41a && s1_1x.enlarged.empty());
        write_png(outDir / "preview_xb_ACKeyA1_1x.png", ac1.w, ac1.h, s1_1x.original.data());
    }
    std::puts("[OK] ACKeyA.0 / ACKeyA.1 (1x & 2x, alpha invariants)");

    // 3. Test TxtNext & TxtSkip (EN/ES/FR) including EUR detect_txt_224 fallback + text preservation
    for (const char* lang : {"USA_en", "USA_es", "USA_fr"}) {
        const auto tn = load_ftex(game / (std::string("Graphics/UI/Cmn/TxtNext.") + lang + ".bfres.lz"), "lg_UI_Cmn_TxtNext");
        const auto origNext = gfxvk::bc::decode(tn.untiled, tn.w, tn.h, 1, 3);
        assert(detect_txt_224(origNext.data(), tn.w, tn.h) == TargetKind::TxtNext);
        Sheet sNext{uint32_t(tn.w), uint32_t(tn.h), 1, 0x433, tn.untiled, {}, false, true, TargetKind::TxtMaybe224, ps_cfg(), {}};
        assert(prepare(sNext, true) == 0x41a && sNext.promptKind == TargetKind::TxtNext);
        // Rightmost "Next"/"Seguir" text (x >= 145) must remain pixel-for-pixel identical on 1x
        for (int y = 0; y < tn.h; ++y)
            for (int x = 145; x < tn.w; ++x)
                assert(std::memcmp(&sNext.original[(y * tn.w + x) * 4], &origNext[(y * tn.w + x) * 4], 4) == 0);
        if (std::string(lang) == "USA_en")
            write_png(outDir / "preview_ps_TxtNext_en_2x.png", tn.w * 2, tn.h * 2, sNext.enlarged.data());

        const auto ts = load_ftex(game / (std::string("Graphics/UI/Cmn/TxtSkip.") + lang + ".bfres.lz"), "lg_UI_Cmn_TxtSkip_Txt");
        const auto origSkip = gfxvk::bc::decode(ts.untiled, ts.w, ts.h, 1, 3);
        assert(detect_txt_224(origSkip.data(), ts.w, ts.h) == TargetKind::TxtSkip);
        Sheet sSkip{uint32_t(ts.w), uint32_t(ts.h), 1, 0x433, ts.untiled, {}, false, true, TargetKind::TxtMaybe224, ps_cfg(), {}};
        assert(prepare(sSkip, true) == 0x41a && sSkip.promptKind == TargetKind::TxtSkip);
        for (int y = 0; y < ts.h; ++y)
            for (int x = 160; x < ts.w; ++x)
                assert(std::memcmp(&sSkip.original[(y * ts.w + x) * 4], &origSkip[(y * ts.w + x) * 4], 4) == 0);
        if (std::string(lang) == "USA_en")
            write_png(outDir / "preview_ps_TxtSkip_en_2x.png", ts.w * 2, ts.h * 2, sSkip.enlarged.data());
    }
    // Uncataloged non-prompt 224x56 texture must not be enlarged when allowHdFallback is false.
    {
        std::vector<uint8_t> blank224(224 * 56 * 4, 0);
        Sheet sBlank{224, 56, 1, 0x41a, blank224, {}, false, true, TargetKind::TxtMaybe224, ps_cfg(), {}, false};
        assert(prepare(sBlank, true) == 0);
    }
    std::puts("[OK] TxtNext & TxtSkip (EN/ES/FR, detect_txt_224, text preserved)");

    // 4. Test Manual BarA..Y & BarSelect
    const auto barA = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "BarA");
    const auto barB = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "BarB");
    const auto barX = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "BarX");
    const auto barY = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "BarY");
    const auto barS = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "BarSelect");
    {
        Sheet sA{uint32_t(barA.w), uint32_t(barA.h), 1, 0x433, barA.untiled, {}, false, true, TargetKind::ManualBarA, ps_cfg(), {}};
        assert(prepare(sA, true) == 0x41a);
        write_png(outDir / "preview_ps_ManualBarA_2x.png", barA.w * 2, barA.h * 2, sA.enlarged.data());
        Sheet sB{uint32_t(barB.w), uint32_t(barB.h), 1, 0x433, barB.untiled, {}, false, true, TargetKind::ManualBarB, ps_cfg(), {}};
        assert(prepare(sB, true) == 0x41a);
        Sheet sX{uint32_t(barX.w), uint32_t(barX.h), 1, 0x433, barX.untiled, {}, false, true, TargetKind::ManualBarX, ps_cfg(), {}};
        assert(prepare(sX, true) == 0x41a);
        Sheet sY{uint32_t(barY.w), uint32_t(barY.h), 1, 0x433, barY.untiled, {}, false, true, TargetKind::ManualBarY, ps_cfg(), {}};
        assert(prepare(sY, true) == 0x41a);
        Sheet sS{uint32_t(barS.w), uint32_t(barS.h), 1, 0x433, barS.untiled, {}, false, true, TargetKind::ManualSelect, ps_cfg(), {}};
        assert(prepare(sS, true) == 0x41a);
        write_png(outDir / "preview_ps_ManualSelect_2x.png", barS.w * 2, barS.h * 2, sS.enlarged.data());
        Sheet sKb{uint32_t(barA.w), uint32_t(barA.h), 1, 0x433, barA.untiled, {}, false, false, TargetKind::ManualBarA, kb_cfg(), {}};
        assert(prepare(sKb, true) == 0x41a);
        write_png(outDir / "preview_kb_ManualBarA_1x.png", barA.w, barA.h, sKb.original.data());
    }
    std::puts("[OK] Manual BarA/B/X/Y/Select");

    // 5. Test pop.bffnt.lz parse_bffnt_layout & patch_font_sheet (verify ASCII 'A' untouched!)
    const auto font = decompress_lz(game / "fonts/pop.bffnt.lz");
    const uint32_t sheetOff = be32(font.data() + 80);
    auto readBuf = [&](uint32_t addr, size_t sz) -> const uint8_t* {
        if (addr >= font.size() || sz > font.size() - addr) return nullptr;
        return font.data() + addr;
    };
    FontLayout layout{};
    assert(parse_bffnt_layout(0, 0x34, 512, 1024, 0x10000000u, readBuf, layout));
    assert(layout.cells.size() >= 10);

    // Simulate nw::font::ResFont::Rebuild in guest RAM: magic becomes "FFNU" and pointers are relocated.
    {
        std::vector<uint8_t> reloc = font;
        std::memcpy(reloc.data(), "FFNU", 4);
        constexpr uint32_t kBase = 0x12000000u;
        auto wr32 = [&](size_t off, uint32_t v) {
            reloc[off + 0] = uint8_t(v >> 24);
            reloc[off + 1] = uint8_t(v >> 16);
            reloc[off + 2] = uint8_t(v >> 8);
            reloc[off + 3] = uint8_t(v);
        };
        auto relocPtr = [&](size_t off) {
            const uint32_t v = be32(reloc.data() + off);
            if (v) wr32(off, kBase + v);
            return v;
        };
        relocPtr(0x28);
        relocPtr(0x2C);
        uint32_t cmapOff = relocPtr(0x30);
        relocPtr(0x34 + 28);
        for (int hop = 0; cmapOff && hop < 32; ++hop) {
            cmapOff = relocPtr(cmapOff + 8);
        }
        auto readRelocated = [&](uint32_t addr, size_t sz) -> const uint8_t* {
            if (addr < kBase) return nullptr;
            const size_t off = addr - kBase;
            if (off >= reloc.size() || sz > reloc.size() - off) return nullptr;
            return reloc.data() + off;
        };
        FontLayout relocLayout{};
        assert(parse_bffnt_layout(kBase, kBase + 0x34, 512, 1024, 0x10000000u, readRelocated, relocLayout));
        assert(relocLayout.cells.size() == layout.cells.size());
        for (size_t i = 0; i < layout.cells.size(); ++i) {
            assert(relocLayout.cells[i].icon == layout.cells[i].icon &&
                   relocLayout.cells[i].col == layout.cells[i].col &&
                   relocLayout.cells[i].row == layout.cells[i].row);
        }
    }
    std::printf("[OK] pop.bffnt parsed (FFNT + relocated FFNU): %zu cells (%ux%u grid %ux%u)\n",
                layout.cells.size(), layout.cellW, layout.cellH, layout.cols, layout.rows);

    const auto untiledFont = untile_bc(font.data() + sheetOff, 512, 1024, 128, 4);
    const auto origFontRgba = gfxvk::bc::decode(untiledFont, 512, 1024, 1, 4);
    Sheet sf{512, 1024, 1, 0x34, untiledFont, {}, false, true, TargetKind::None, ps_cfg(), layout};
    const uint32_t resFmt = prepare(sf, true);
    assert(resFmt == 0x01); // R8 (no BC4 ringing)
    assert(sf.original.size() == 512 * 1024 && sf.enlarged.size() == 1024 * 2048);

    // Check glyph cell (0,0) (top-left of sheet, ordinary char) stayed identical on 1x
    for (int y = 0; y < 32; ++y) {
        const int sy = 1023 - (1 + y);
        for (int x = 0; x < 28; ++x) {
            const int sx = 1 + x;
            assert(sf.original[size_t(sy) * 512 + sx] == origFontRgba[(size_t(sy) * 512 + sx) * 4]);
        }
    }

    // Export top-down preview strip of rows 17..25 of the 2x PlayStation font sheet (1024 wide)
    const int y0 = 17 * 33 * 2, y1 = 26 * 33 * 2;
    const int ph = y1 - y0;
    std::vector<uint8_t> strip(size_t(1024) * ph * 4);
    for (int y = 0; y < ph; ++y) {
        const int sy = (2048 - 1) - (y0 + y);
        for (int x = 0; x < 1024; ++x) {
            const uint8_t v = sf.enlarged[size_t(sy) * 1024 + x];
            uint8_t* p = &strip[(size_t(y) * 1024 + x) * 4];
            p[0] = v; p[1] = v; p[2] = v; p[3] = 255;
        }
    }
    write_png(outDir / "preview_ps_pop_font_2x.png", 1024, ph, strip.data());
    std::puts("[OK] pop.bffnt 1x/2x patch + ASCII untouched + preview PNG");

    // 6. Test Phase 2: WdwAccess / WdwAccessL, TitlePushA (EN/ES/FR/PT + EUR fallback), ManualBg
    {
        const auto acc = load_ftex(game / "Graphics/UI/Cmn/WdwAccess.bfres.lz", "Access");
        Sheet sAccPs{uint32_t(acc.w), uint32_t(acc.h), 1, 0x433, acc.untiled, {}, false, true, TargetKind::WdwAccess, ps_cfg(), {}};
        assert(prepare(sAccPs, true) == 0x41a);
        write_png(outDir / "preview_ps_WdwAccess_2x.png", acc.w * 2, acc.h * 2, sAccPs.enlarged.data());
        Sheet sAccXb{uint32_t(acc.w), uint32_t(acc.h), 1, 0x433, acc.untiled, {}, false, false, TargetKind::WdwAccess, xbox_cfg(), {}};
        assert(prepare(sAccXb, true) == 0x41a);
        Sheet sAccKb{uint32_t(acc.w), uint32_t(acc.h), 1, 0x433, acc.untiled, {}, false, false, TargetKind::WdwAccess, kb_cfg(), {}};
        assert(prepare(sAccKb, true) == 0x41a);
        write_png(outDir / "preview_kb_WdwAccess_1x.png", acc.w, acc.h, sAccKb.original.data());

        const auto accL = load_ftex(game / "Graphics/UI/Cmn/WdwAccessL.bfres.lz", "AccessL");
        Sheet sAccLPs{uint32_t(accL.w), uint32_t(accL.h), 1, 0x433, accL.untiled, {}, false, true, TargetKind::WdwAccessL, ps_cfg(), {}};
        assert(prepare(sAccLPs, true) == 0x41a);
        write_png(outDir / "preview_ps_WdwAccessL_2x.png", accL.w * 2, accL.h * 2, sAccLPs.enlarged.data());
    }
    std::puts("[OK] WdwAccess / WdwAccessL (1x & 2x)");

    {
        for (const char* lang : {"USA_en", "USA_es", "USA_fr", "USA_pt"}) {
            const auto tp = load_ftex(game / (std::string("Graphics/UI/Title/Title.") + lang + ".bfres.lz"), "lg_UI_Title_PushA");
            const auto orig = gfxvk::bc::decode(tp.untiled, tp.w, tp.h, 1, 3);
            assert(detect_title_push_a(orig.data(), tp.w, tp.h) == TargetKind::TitlePushA);
            Sheet sTp{uint32_t(tp.w), uint32_t(tp.h), 1, 0x433, tp.untiled, {}, false, true, TargetKind::TitlePushAMaybe, ps_cfg(), {}};
            assert(prepare(sTp, true) == 0x41a && sTp.promptKind == TargetKind::TitlePushA);
            if (std::string(lang) == "USA_en") {
                write_png(outDir / "preview_ps_TitlePushA_en_2x.png", tp.w * 2, tp.h * 2, sTp.enlarged.data());
                Sheet sTpKb{uint32_t(tp.w), uint32_t(tp.h), 1, 0x433, tp.untiled, {}, false, false, TargetKind::TitlePushA, kb_cfg(), {}};
                assert(prepare(sTpKb, true) == 0x41a);
                write_png(outDir / "preview_kb_TitlePushA_en_1x.png", tp.w, tp.h, sTpKb.original.data());
            } else if (std::string(lang) == "USA_es") {
                write_png(outDir / "preview_ps_TitlePushA_es_2x.png", tp.w * 2, tp.h * 2, sTp.enlarged.data());
            }
        }
        std::vector<uint8_t> blank700(700 * 66 * 4, 0);
        Sheet sBlank700{700, 66, 1, 0x41a, blank700, {}, false, true, TargetKind::TitlePushAMaybe, ps_cfg(), {}, false};
        assert(prepare(sBlank700, true) == 0);
    }
    std::puts("[OK] TitlePushA (EN/ES/FR/PT + detect_title_push_a + allowHdFallback=false)");

    {
        const auto bg = load_ftex(game / "Graphics/UI/Fld/Manual.bfres.lz", "Bg");
        auto write_bg_crop = [&](const fs::path& p, const uint8_t* rgba, int w, int scale) {
            const int x0 = 535 * scale, x1 = 610 * scale, y0 = 210 * scale, y1 = 325 * scale;
            const int cw = x1 - x0, ch = y1 - y0;
            std::vector<uint8_t> crop(size_t(cw) * ch * 4);
            for (int y = 0; y < ch; ++y)
                std::memcpy(&crop[size_t(y) * cw * 4], &rgba[(size_t(y0 + y) * w + x0) * 4], size_t(cw) * 4);
            write_png(p, cw, ch, crop.data());
        };
        Sheet sBgPs{uint32_t(bg.w), uint32_t(bg.h), 1, 0x433, bg.untiled, {}, false, true, TargetKind::ManualBg, ps_cfg(), {}};
        assert(prepare(sBgPs, true) == 0x41a);
        write_bg_crop(outDir / "preview_ps_ManualBg_btns_2x.png", sBgPs.enlarged.data(), bg.w * 2, 2);
        write_png(outDir / "preview_ps_ManualBg_full_1x.png", bg.w, bg.h, sBgPs.original.data());

        Sheet sBgKb{uint32_t(bg.w), uint32_t(bg.h), 1, 0x433, bg.untiled, {}, false, true, TargetKind::ManualBg, kb_cfg(), {}};
        assert(prepare(sBgKb, true) == 0x41a);
        write_bg_crop(outDir / "preview_kb_ManualBg_btns_2x.png", sBgKb.enlarged.data(), bg.w * 2, 2);
    }
    std::puts("[OK] ManualBg (PS & KB, 1x & 2x)");
    return 0;
}
