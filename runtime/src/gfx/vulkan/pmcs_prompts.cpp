#include "pmcs_prompts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace pmcs::prompts {
namespace {

using input_map::FaceStyle;
using input_map::ShoulderStyle;

struct RGBA {
    uint8_t r, g, b, a;
};

constexpr RGBA kPsColors[4] = {
    {103, 167, 245, 255}, // Cross (A) - blue
    {240, 100, 100, 255}, // Circle (B) - red
    {238, 130, 198, 255}, // Square (X) - pink
    {82,  200, 155, 255}, // Triangle (Y) - green
};
constexpr RGBA kXboxColors[4] = {
    {47,  168, 79,  255}, // A - green
    {217, 65,  65,  255}, // B - red
    {46,  123, 230, 255}, // X - blue
    {227, 179, 33,  255}, // Y - yellow
};
constexpr RGBA kNinRings[4] = {
    {232, 76,  72,  255}, // A - red
    {235, 190, 56,  255}, // B - yellow
    {72,  148, 232, 255}, // X - blue
    {76,  186, 94,  255}, // Y - green
};
constexpr RGBA kGcColors[4] = {
    {38,  166, 140, 255}, // A - teal
    {217, 72,  72,  255}, // B - red
    {207, 212, 220, 255}, // X - grey
    {207, 212, 220, 255}, // Y - grey
};
constexpr RGBA kDarkDisc{34, 38, 46, 255};
constexpr RGBA kDarkInk{52, 56, 62, 255};
constexpr RGBA kDarkOutline{22, 25, 31, 255};
constexpr RGBA kLightRim{228, 234, 242, 255};
constexpr RGBA kWhite{255, 255, 255, 255};
constexpr RGBA kShadow{0, 0, 0, 72};

std::string shorten_key(const std::string& raw) {
    std::string up;
    up.reserve(raw.size());
    for (unsigned char c : raw) {
        if (c >= 'a' && c <= 'z') up.push_back(char(c - 'a' + 'A'));
        else if (!std::isspace(c)) up.push_back(char(c));
    }
    if (up.empty()) return "?";
    if (up == "SPACE") return "SPC";
    if (up == "RETURN" || up == "ENTER") return "ENT";
    if (up == "ESCAPE") return "ESC";
    if (up == "LEFTSHIFT" || up == "RIGHTSHIFT" || up == "SHIFT") return "SHF";
    if (up == "LEFTCTRL" || up == "RIGHTCTRL" || up == "CTRL" || up == "CONTROL") return "CTL";
    if (up == "LEFTALT" || up == "RIGHTALT" || up == "OPTION") return "ALT";
    if (up == "BACKSPACE") return "BSP";
    if (up == "TAB") return "TAB";
    if (up == "MOUSE1" || up == "LMB" || up == "LEFTCLICK") return "M1";
    if (up == "MOUSE2" || up == "RMB" || up == "RIGHTCLICK") return "M2";
    if (up == "MOUSE3" || up == "MMB") return "M3";
    if (up == "ARROWUP" || up == "UP") return "U";
    if (up == "ARROWDOWN" || up == "DOWN") return "D";
    if (up == "ARROWLEFT" || up == "LEFT") return "L";
    if (up == "ARROWRIGHT" || up == "RIGHT") return "R";
    std::string filtered;
    for (char c : up) {
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '+' || c == '-')
            filtered.push_back(c);
    }
    if (filtered.empty()) return "?";
    if (filtered.size() > 3) filtered.resize(3);
    return filtered;
}

// ---------------------------------------------------------------------------
// SDF primitives

inline float dist_seg(float px, float py, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay;
    const float len2 = dx * dx + dy * dy;
    const float t = len2 > 1e-6f ? std::clamp(((px - ax) * dx + (py - ay) * dy) / len2, 0.0f, 1.0f) : 0.0f;
    return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

inline float dist_rbox(float x, float y, float hw, float hh, float r) {
    const float qx = std::fabs(x) - (hw - r);
    const float qy = std::fabs(y) - (hh - r);
    return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}

inline float dist_ps_shape(int shape, float x, float y, float s) {
    switch (shape & 3) {
    case 0: // Cross
        return std::min(dist_seg(x, y, -s, -s, s, s), dist_seg(x, y, -s, s, s, -s));
    case 1: // Circle
        return std::fabs(std::hypot(x, y) - s * 1.02f);
    case 2: // Square
        return std::fabs(std::max(std::fabs(x), std::fabs(y)) - s * 0.90f);
    default: { // Triangle (point UP in Y-down coordinates!)
        const float top = -s * 1.05f, base = s * 0.78f, half = s * 1.08f;
        return std::min({
            dist_seg(x, y, 0.0f, top, -half, base),
            dist_seg(x, y, -half, base, half, base),
            dist_seg(x, y, half, base, 0.0f, top),
        });
    }
    }
}

// Compact 2x4 vector stroke font (normalized coords x in [-1, 1], y in [-1, 1], Y down).
float dist_char(char ch, float x, float y) {
    auto s = [&](float x0, float y0, float x1, float y1) { return dist_seg(x, y, x0, y0, x1, y1); };
    float d = 1e6f;
    auto seg = [&](float x0, float y0, float x1, float y1) { d = std::min(d, s(x0, y0, x1, y1)); };
    auto arc_ring = [&](float cx, float cy, float rx, float ry) {
        const float nx = (x - cx) / rx, ny = (y - cy) / ry;
        const float len = std::hypot(nx, ny);
        return std::fabs(len - 1.0f) * std::min(rx, ry);
    };
    switch (ch) {
    case 'A':
        seg(-0.78f, 0.92f, 0.0f, -0.92f);
        seg(0.0f, -0.92f, 0.78f, 0.92f);
        seg(-0.46f, 0.25f, 0.46f, 0.25f);
        return d;
    case 'B':
        seg(-0.62f, -0.92f, -0.62f, 0.92f);
        seg(-0.62f, -0.92f, 0.25f, -0.92f);
        seg(0.25f, -0.92f, 0.58f, -0.65f);
        seg(0.58f, -0.65f, 0.58f, -0.22f);
        seg(0.58f, -0.22f, 0.25f, -0.02f);
        seg(-0.62f, -0.02f, 0.30f, -0.02f);
        seg(0.30f, -0.02f, 0.66f, 0.22f);
        seg(0.66f, 0.22f, 0.66f, 0.68f);
        seg(0.66f, 0.68f, 0.28f, 0.92f);
        seg(-0.62f, 0.92f, 0.28f, 0.92f);
        return d;
    case 'C':
        seg(0.62f, -0.62f, 0.28f, -0.92f);
        seg(0.28f, -0.92f, -0.28f, -0.92f);
        seg(-0.28f, -0.92f, -0.65f, -0.45f);
        seg(-0.65f, -0.45f, -0.65f, 0.45f);
        seg(-0.65f, 0.45f, -0.28f, 0.92f);
        seg(-0.28f, 0.92f, 0.28f, 0.92f);
        seg(0.28f, 0.92f, 0.62f, 0.62f);
        return d;
    case 'D':
        seg(-0.62f, -0.92f, -0.62f, 0.92f);
        seg(-0.62f, -0.92f, 0.12f, -0.92f);
        seg(0.12f, -0.92f, 0.62f, -0.42f);
        seg(0.62f, -0.42f, 0.62f, 0.42f);
        seg(0.62f, 0.42f, 0.12f, 0.92f);
        seg(-0.62f, 0.92f, 0.12f, 0.92f);
        return d;
    case 'E':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(-0.58f, -0.92f, 0.58f, -0.92f);
        seg(-0.58f, -0.02f, 0.42f, -0.02f);
        seg(-0.58f, 0.92f, 0.58f, 0.92f);
        return d;
    case 'F':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(-0.58f, -0.92f, 0.58f, -0.92f);
        seg(-0.58f, -0.02f, 0.42f, -0.02f);
        return d;
    case 'G':
        seg(0.62f, -0.62f, 0.25f, -0.92f);
        seg(0.25f, -0.92f, -0.28f, -0.92f);
        seg(-0.28f, -0.92f, -0.65f, -0.45f);
        seg(-0.65f, -0.45f, -0.65f, 0.45f);
        seg(-0.65f, 0.45f, -0.28f, 0.92f);
        seg(-0.28f, 0.92f, 0.35f, 0.92f);
        seg(0.35f, 0.92f, 0.65f, 0.55f);
        seg(0.65f, 0.55f, 0.65f, 0.08f);
        seg(0.10f, 0.08f, 0.65f, 0.08f);
        return d;
    case 'H':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(0.58f, -0.92f, 0.58f, 0.92f);
        seg(-0.58f, -0.02f, 0.58f, -0.02f);
        return d;
    case 'I':
        seg(0.0f, -0.92f, 0.0f, 0.92f);
        seg(-0.42f, -0.92f, 0.42f, -0.92f);
        seg(-0.42f, 0.92f, 0.42f, 0.92f);
        return d;
    case 'J':
        seg(0.38f, -0.92f, 0.38f, 0.52f);
        seg(0.38f, 0.52f, 0.08f, 0.92f);
        seg(0.08f, 0.92f, -0.32f, 0.92f);
        seg(-0.32f, 0.92f, -0.55f, 0.58f);
        return d;
    case 'K':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(0.58f, -0.92f, -0.58f, 0.12f);
        seg(-0.18f, -0.22f, 0.62f, 0.92f);
        return d;
    case 'L':
        seg(-0.52f, -0.92f, -0.52f, 0.92f);
        seg(-0.52f, 0.92f, 0.58f, 0.92f);
        return d;
    case 'M':
        seg(-0.72f, 0.92f, -0.72f, -0.92f);
        seg(-0.72f, -0.92f, 0.0f, 0.15f);
        seg(0.0f, 0.15f, 0.72f, -0.92f);
        seg(0.72f, -0.92f, 0.72f, 0.92f);
        return d;
    case 'N':
        seg(-0.58f, 0.92f, -0.58f, -0.92f);
        seg(-0.58f, -0.92f, 0.58f, 0.92f);
        seg(0.58f, 0.92f, 0.58f, -0.92f);
        return d;
    case 'O':
    case '0':
        return arc_ring(0.0f, 0.0f, 0.62f, 0.90f);
    case 'P':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(-0.58f, -0.92f, 0.25f, -0.92f);
        seg(0.25f, -0.92f, 0.62f, -0.60f);
        seg(0.62f, -0.60f, 0.62f, -0.25f);
        seg(0.62f, -0.25f, 0.25f, 0.05f);
        seg(-0.58f, 0.05f, 0.25f, 0.05f);
        return d;
    case 'Q':
        d = arc_ring(0.0f, -0.05f, 0.62f, 0.85f);
        seg(0.18f, 0.35f, 0.68f, 0.95f);
        return d;
    case 'R':
        seg(-0.58f, -0.92f, -0.58f, 0.92f);
        seg(-0.58f, -0.92f, 0.22f, -0.92f);
        seg(0.22f, -0.92f, 0.58f, -0.62f);
        seg(0.58f, -0.62f, 0.58f, -0.28f);
        seg(0.58f, -0.28f, 0.22f, 0.02f);
        seg(-0.58f, 0.02f, 0.22f, 0.02f);
        seg(0.12f, 0.02f, 0.62f, 0.92f);
        return d;
    case 'S':
        seg(0.55f, -0.65f, 0.25f, -0.92f);
        seg(0.25f, -0.92f, -0.28f, -0.92f);
        seg(-0.28f, -0.92f, -0.58f, -0.62f);
        seg(-0.58f, -0.62f, -0.58f, -0.28f);
        seg(-0.58f, -0.28f, 0.58f, 0.28f);
        seg(0.58f, 0.28f, 0.58f, 0.62f);
        seg(0.58f, 0.62f, 0.25f, 0.92f);
        seg(0.25f, 0.92f, -0.28f, 0.92f);
        seg(-0.28f, 0.92f, -0.58f, 0.62f);
        return d;
    case 'T':
        seg(-0.68f, -0.92f, 0.68f, -0.92f);
        seg(0.0f, -0.92f, 0.0f, 0.92f);
        return d;
    case 'U':
        seg(-0.58f, -0.92f, -0.58f, 0.45f);
        seg(-0.58f, 0.45f, -0.25f, 0.92f);
        seg(-0.25f, 0.92f, 0.25f, 0.92f);
        seg(0.25f, 0.92f, 0.58f, 0.45f);
        seg(0.58f, 0.45f, 0.58f, -0.92f);
        return d;
    case 'V':
        seg(-0.68f, -0.92f, 0.0f, 0.92f);
        seg(0.0f, 0.92f, 0.68f, -0.92f);
        return d;
    case 'W':
        seg(-0.78f, -0.92f, -0.45f, 0.92f);
        seg(-0.45f, 0.92f, 0.0f, -0.15f);
        seg(0.0f, -0.15f, 0.45f, 0.92f);
        seg(0.45f, 0.92f, 0.78f, -0.92f);
        return d;
    case 'X':
        seg(-0.65f, -0.92f, 0.65f, 0.92f);
        seg(0.65f, -0.92f, -0.65f, 0.92f);
        return d;
    case 'Y':
        seg(-0.68f, -0.92f, 0.0f, 0.08f);
        seg(0.68f, -0.92f, 0.0f, 0.08f);
        seg(0.0f, 0.08f, 0.0f, 0.92f);
        return d;
    case 'Z':
        seg(-0.62f, -0.92f, 0.62f, -0.92f);
        seg(0.62f, -0.92f, -0.62f, 0.92f);
        seg(-0.62f, 0.92f, 0.62f, 0.92f);
        return d;
    case '1':
        seg(-0.28f, -0.58f, 0.12f, -0.92f);
        seg(0.12f, -0.92f, 0.12f, 0.92f);
        seg(-0.36f, 0.92f, 0.50f, 0.92f);
        return d;
    case '2':
        seg(-0.56f, -0.55f, -0.22f, -0.92f);
        seg(-0.22f, -0.92f, 0.25f, -0.92f);
        seg(0.25f, -0.92f, 0.58f, -0.55f);
        seg(0.58f, -0.55f, 0.52f, -0.15f);
        seg(0.52f, -0.15f, -0.58f, 0.92f);
        seg(-0.58f, 0.92f, 0.60f, 0.92f);
        return d;
    case '3':
        seg(-0.52f, -0.68f, -0.18f, -0.92f);
        seg(-0.18f, -0.92f, 0.28f, -0.92f);
        seg(0.28f, -0.92f, 0.56f, -0.60f);
        seg(0.56f, -0.60f, 0.56f, -0.25f);
        seg(0.56f, -0.25f, 0.0f, -0.02f);
        seg(0.0f, -0.02f, 0.58f, 0.25f);
        seg(0.58f, 0.25f, 0.58f, 0.62f);
        seg(0.58f, 0.62f, 0.25f, 0.92f);
        seg(0.25f, 0.92f, -0.22f, 0.92f);
        seg(-0.22f, 0.92f, -0.56f, 0.65f);
        return d;
    case '4':
        seg(0.32f, 0.92f, 0.32f, -0.92f);
        seg(0.32f, -0.92f, -0.62f, 0.32f);
        seg(-0.62f, 0.32f, 0.64f, 0.32f);
        return d;
    case '5':
        seg(0.54f, -0.92f, -0.52f, -0.92f);
        seg(-0.52f, -0.92f, -0.55f, -0.05f);
        seg(-0.55f, -0.05f, 0.28f, -0.05f);
        seg(0.28f, -0.05f, 0.58f, 0.25f);
        seg(0.58f, 0.25f, 0.58f, 0.62f);
        seg(0.58f, 0.62f, 0.25f, 0.92f);
        seg(0.25f, 0.92f, -0.25f, 0.92f);
        seg(-0.25f, 0.92f, -0.58f, 0.62f);
        return d;
    case '6':
        seg(0.45f, -0.92f, -0.22f, -0.92f);
        seg(-0.22f, -0.92f, -0.58f, -0.35f);
        seg(-0.58f, -0.35f, -0.58f, 0.52f);
        seg(-0.58f, 0.52f, -0.22f, 0.92f);
        seg(-0.22f, 0.92f, 0.28f, 0.92f);
        seg(0.28f, 0.92f, 0.58f, 0.55f);
        seg(0.58f, 0.55f, 0.58f, 0.18f);
        seg(0.58f, 0.18f, 0.25f, -0.08f);
        seg(0.25f, -0.08f, -0.55f, -0.08f);
        return d;
    case '7':
        seg(-0.62f, -0.92f, 0.62f, -0.92f);
        seg(0.62f, -0.92f, -0.18f, 0.92f);
        return d;
    case '8':
        return std::min(arc_ring(0.0f, -0.45f, 0.48f, 0.45f),
                        arc_ring(0.0f, 0.44f, 0.54f, 0.48f));
    case '9':
        seg(-0.45f, 0.92f, 0.22f, 0.92f);
        seg(0.22f, 0.92f, 0.58f, 0.35f);
        seg(0.58f, 0.35f, 0.58f, -0.52f);
        seg(0.58f, -0.52f, 0.22f, -0.92f);
        seg(0.22f, -0.92f, -0.28f, -0.92f);
        seg(-0.28f, -0.92f, -0.58f, -0.55f);
        seg(-0.58f, -0.55f, -0.58f, -0.18f);
        seg(-0.58f, -0.18f, -0.25f, 0.08f);
        seg(-0.25f, 0.08f, 0.55f, 0.08f);
        return d;
    case '+':
        seg(-0.55f, 0.0f, 0.55f, 0.0f);
        seg(0.0f, -0.55f, 0.0f, 0.55f);
        return d;
    case '-':
        seg(-0.55f, 0.0f, 0.55f, 0.0f);
        return d;
    default: // '?' fallback
        seg(-0.48f, -0.58f, -0.15f, -0.92f);
        seg(-0.15f, -0.92f, 0.28f, -0.92f);
        seg(0.28f, -0.92f, 0.55f, -0.60f);
        seg(0.55f, -0.60f, 0.50f, -0.25f);
        seg(0.50f, -0.25f, 0.0f, 0.10f);
        seg(0.0f, 0.10f, 0.0f, 0.38f);
        seg(0.0f, 0.78f, 0.0f, 0.88f);
        return d;
    }
}

float dist_text(const char* text, float x, float y, float charH) {
    const size_t n = std::strlen(text);
    if (!n) return 1e6f;
    const float halfH = charH * 0.5f;
    const float step = halfH * 1.62f;
    const float x0 = -0.5f * float(n - 1) * step;
    float best = 1e6f;
    for (size_t i = 0; i < n; ++i) {
        const float cx = x0 + float(i) * step;
        const float nx = (x - cx) / halfH;
        const float ny = y / halfH;
        best = std::min(best, dist_char(text[i], nx, ny) * halfH);
    }
    return best;
}

float dist_menu_bars(float x, float y, float hw, float spacing) {
    return std::min({
        dist_seg(x, y, -hw, -spacing, hw, -spacing),
        dist_seg(x, y, -hw, 0.0f, hw, 0.0f),
        dist_seg(x, y, -hw, spacing, hw, spacing),
    });
}

float dist_view_icon(float x, float y, float s, bool playstation) {
    if (playstation) {
        // Rounded pill / Share-Create style rectangle
        return std::fabs(dist_rbox(x, y, s * 0.62f, s * 0.92f, s * 0.32f));
    }
    // Xbox View icon: two overlapping rectangles
    const float back = dist_rbox(x + s * 0.24f, y + s * 0.20f, s * 0.58f, s * 0.44f, s * 0.08f);
    const float front = dist_rbox(x - s * 0.22f, y - s * 0.20f, s * 0.58f, s * 0.44f, s * 0.08f);
    if (front < 0.0f) return std::fabs(front);
    return std::min(std::fabs(front), std::fabs(back));
}

// ---------------------------------------------------------------------------
// Pixel compositing helpers (straight sRGB RGBA8)

inline void over_px(RGBA& dst, RGBA src) {
    if (src.a == 0) return;
    if (src.a == 255 || dst.a == 0) { dst = src; return; }
    const float sa = src.a / 255.0f;
    const float da = dst.a / 255.0f;
    const float oa = sa + da * (1.0f - sa);
    dst.r = uint8_t(std::clamp((src.r * sa + dst.r * da * (1.0f - sa)) / oa + 0.5f, 0.0f, 255.0f));
    dst.g = uint8_t(std::clamp((src.g * sa + dst.g * da * (1.0f - sa)) / oa + 0.5f, 0.0f, 255.0f));
    dst.b = uint8_t(std::clamp((src.b * sa + dst.b * da * (1.0f - sa)) / oa + 0.5f, 0.0f, 255.0f));
    dst.a = uint8_t(std::clamp(oa * 255.0f + 0.5f, 0.0f, 255.0f));
}

inline RGBA blend_col(RGBA base, RGBA top, float cov) {
    if (cov <= 0.0f) return base;
    top.a = uint8_t(std::clamp(top.a * std::min(cov, 1.0f) + 0.5f, 0.0f, 255.0f));
    over_px(base, top);
    return base;
}

template <class Fn>
void render_region_rgba(uint8_t* rgba, int w, int h, float cx, float cy,
                        float rx, float ry, bool clearFirst, bool replaceCircle,
                        float alphaScale, Fn&& sample) {
    const int x0 = std::max(0, int(std::floor(cx - rx - 1.0f)));
    const int x1 = std::min(w - 1, int(std::ceil(cx + rx + 1.0f)));
    const int y0 = std::max(0, int(std::floor(cy - ry - 1.0f)));
    const int y1 = std::min(h - 1, int(std::ceil(cy + ry + 1.0f)));
    constexpr int kSS = 4;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float sr = 0, sg = 0, sb = 0, sa = 0;
            for (int sy = 0; sy < kSS; ++sy) {
                for (int sx = 0; sx < kSS; ++sx) {
                    const float px = (x + (sx + 0.5f) / kSS) - cx;
                    const float py = (y + (sy + 0.5f) / kSS) - cy;
                    const RGBA c = sample(px, py);
                    const float a = c.a / 255.0f;
                    sr += c.r * a;
                    sg += c.g * a;
                    sb += c.b * a;
                    sa += a;
                }
            }
            const float cov = sa / (kSS * kSS);
            const float avgA = cov * alphaScale;
            uint8_t* p = rgba + (size_t(y) * w + x) * 4;
            if (replaceCircle) {
                if (cov <= 0.001f) continue;
                RGBA out{
                    uint8_t(std::clamp(sr / sa + 0.5f, 0.0f, 255.0f)),
                    uint8_t(std::clamp(sg / sa + 0.5f, 0.0f, 255.0f)),
                    uint8_t(std::clamp(sb / sa + 0.5f, 0.0f, 255.0f)),
                    uint8_t(std::clamp(avgA * 255.0f + 0.5f, 0.0f, 255.0f)),
                };
                if (cov >= 0.99f) {
                    p[0] = out.r; p[1] = out.g; p[2] = out.b; p[3] = out.a;
                } else {
                    // Interpolate straight over background so semi-transparent ACKeyA.0 stays crisp with no dark seam.
                    const float da = p[3] / 255.0f;
                    const float oa = out.a / 255.0f * cov + da * (1.0f - cov);
                    if (oa <= 0.001f) { p[0] = p[1] = p[2] = p[3] = 0; }
                    else {
                        const float k = cov;
                        p[0] = uint8_t(std::clamp(out.r * k + p[0] * (1.0f - k) + 0.5f, 0.0f, 255.0f));
                        p[1] = uint8_t(std::clamp(out.g * k + p[1] * (1.0f - k) + 0.5f, 0.0f, 255.0f));
                        p[2] = uint8_t(std::clamp(out.b * k + p[2] * (1.0f - k) + 0.5f, 0.0f, 255.0f));
                        p[3] = uint8_t(std::clamp((255.0f * alphaScale) * k + p[3] * (1.0f - k) + 0.5f, 0.0f, 255.0f));
                    }
                }
                continue;
            }
            if (avgA <= 0.001f) {
                if (clearFirst) { p[0] = p[1] = p[2] = p[3] = 0; }
                continue;
            }
            RGBA out{
                uint8_t(std::clamp(sr / sa + 0.5f, 0.0f, 255.0f)),
                uint8_t(std::clamp(sg / sa + 0.5f, 0.0f, 255.0f)),
                uint8_t(std::clamp(sb / sa + 0.5f, 0.0f, 255.0f)),
                uint8_t(std::clamp(avgA * 255.0f + 0.5f, 0.0f, 255.0f)),
            };
            if (clearFirst) {
                p[0] = out.r; p[1] = out.g; p[2] = out.b; p[3] = out.a;
            } else {
                RGBA dst{p[0], p[1], p[2], p[3]};
                over_px(dst, out);
                p[0] = dst.r; p[1] = dst.g; p[2] = dst.b; p[3] = dst.a;
            }
        }
    }
}

void draw_face_disc(uint8_t* rgba, int w, int h, float cx, float cy, float radius,
                    int wiiuIdx, const PromptConfig& cfg, bool replaceCircle,
                    bool stickerHalo, float alphaScale, bool keyCompact = false,
                    bool darkBorder = false) {
    const int mapped = std::clamp(cfg.buttons[std::clamp(wiiuIdx, 0, 3)], 0, 3);
    static constexpr const char* kLetters[4] = {"A", "B", "X", "Y"};
    const float reach = stickerHalo ? radius + 5.5f : darkBorder ? radius + 4.0f : radius + 1.0f;
    const float borderW = darkBorder ? std::max(1.8f, radius * 0.145f) : 0.0f;
    constexpr RGBA kTitleOutline{52, 57, 54, 255};

    render_region_rgba(rgba, w, h, cx, cy, reach, reach, false, replaceCircle, alphaScale,
                       [&](float px, float py) -> RGBA {
        RGBA c{0, 0, 0, 0};
        const float d = std::hypot(px, py);
        if (stickerHalo) {
            const float sd = std::hypot(px - radius * 0.04f, py - radius * 0.13f);
            if (sd <= radius + 3.2f) c = kShadow;
            if (d <= radius + 2.8f) c = kWhite;
        }
        if (cfg.face == FaceStyle::kKeyboard) {
            if (keyCompact && d <= radius * 0.94f)
                c = kWhite;
            const float kScale = keyCompact ? 0.78f : 1.0f;
            const float hw = radius * 0.98f * kScale, hh = radius * 0.84f * kScale;
            const float rr = radius * 0.24f * kScale;
            const float bd = dist_rbox(px, py, hw, hh, rr);
            if (darkBorder && bd <= borderW) c = kTitleOutline;
            if (bd <= 0.0f) {
                c = kDarkDisc;
                const float rim = radius * 0.12f * kScale;
                if (bd >= -rim) c = kLightRim;
                const std::string& label = cfg.keys[std::clamp(wiiuIdx, 0, 3)];
                const float ch = (label.size() <= 1 ? radius * 0.92f
                                : label.size() == 2 ? radius * 0.72f
                                                    : radius * 0.56f) * kScale;
                if (dist_text(label.c_str(), px, py, ch) <= std::max(0.8f, radius * 0.10f * kScale))
                    c = kWhite;
            }
            return c;
        }
        if (darkBorder && d <= radius + borderW) c = kTitleOutline;
        if (d > radius) return c;
        if (cfg.face == FaceStyle::kPlayStation) {
            c = kDarkDisc;
            if (d >= radius * 0.84f) c = kLightRim;
            if (dist_ps_shape(mapped, px, py, radius * 0.44f) <= radius * 0.125f)
                c = kPsColors[mapped];
            return c;
        }
        if (cfg.face == FaceStyle::kXbox && !cfg.nintendo) {
            c = kXboxColors[mapped];
            if (d >= radius * 0.85f) c = kDarkOutline;
            const RGBA ink = (mapped == 3) ? RGBA{30, 28, 20, 255} : kWhite;
            if (dist_text(kLetters[mapped], px, py, radius * 0.95f) <= radius * 0.12f)
                c = ink;
            return c;
        }
        if (cfg.face == FaceStyle::kGameCube) {
            c = kGcColors[mapped];
            if (d >= radius * 0.85f) c = kDarkOutline;
            const RGBA ink = (mapped >= 2) ? kDarkOutline : kWhite;
            if (dist_text(kLetters[mapped], px, py, radius * 0.95f) <= radius * 0.12f)
                c = ink;
            return c;
        }
        // Nintendo manual style (dark disc + Nintendo colored ring)
        c = kDarkDisc;
        if (d >= radius * 0.82f) c = kNinRings[mapped];
        if (dist_text(kLetters[mapped], px, py, radius * 0.95f) <= radius * 0.12f)
            c = kWhite;
        return c;
    });
}

const char* shoulder_label(ShoulderStyle style, int idx /*0=L,1=R,2=ZL,3=ZR*/) {
    static constexpr const char* kPs[4] = {"L1", "R1", "L2", "R2"};
    static constexpr const char* kXb[4] = {"LB", "RB", "LT", "RT"};
    static constexpr const char* kGc[4] = {"L", "R", "Z", "Z"};
    static constexpr const char* kNin[4] = {"L", "R", "ZL", "ZR"};
    if (style == ShoulderStyle::kNumbered) return kPs[idx & 3];
    if (style == ShoulderStyle::kXbox) return kXb[idx & 3];
    if (style == ShoulderStyle::kGameCube) return kGc[idx & 3];
    return kNin[idx & 3];
}

void draw_shoulder_badge(uint8_t* rgba, int w, int h, float cx, float cy,
                         float hw, float hh, int shoulderIdx /*0=L,1=R,2=ZL,3=ZR*/,
                         const PromptConfig& cfg, bool clearInside, bool stickerHalo) {
    std::string labelBuf;
    const char* label = nullptr;
    if (cfg.face == FaceStyle::kKeyboard) {
        labelBuf = cfg.keys[4 + (shoulderIdx & 3)];
        label = labelBuf.c_str();
    } else {
        label = shoulder_label(cfg.shoulders, shoulderIdx);
    }
    const size_t len = std::strlen(label);
    const float ch = len <= 1 ? hh * 1.05f : len == 2 ? hh * 0.90f : hh * 0.72f;
    const float stroke = std::max(0.85f, hh * 0.135f);
    const float r = hh * 0.42f;
    const float rx = stickerHalo ? hw + 5.5f : hw + 1.0f;
    const float ry = stickerHalo ? hh + 5.5f : hh + 1.0f;
    const bool gcZ = cfg.shoulders == ShoulderStyle::kGameCube && shoulderIdx >= 2 &&
                     cfg.face != FaceStyle::kKeyboard;

    render_region_rgba(rgba, w, h, cx, cy, rx, ry, clearInside, false, 1.0f,
                       [&](float px, float py) -> RGBA {
        RGBA c{0, 0, 0, 0};
        if (stickerHalo) {
            const float sd = dist_rbox(px - 0.6f, py - 1.8f, hw + 2.8f, hh + 2.8f, r + 2.2f);
            if (sd <= 0.0f) c = kShadow;
            const float hd = dist_rbox(px, py, hw + 2.8f, hh + 2.8f, r + 2.2f);
            if (hd <= 0.0f) c = kWhite;
        }
        const float bd = dist_rbox(px, py, hw, hh, r);
        if (bd <= 0.0f) {
            c = gcZ ? RGBA{120, 64, 184, 255} : kDarkDisc;
            if (bd >= -std::max(1.2f, hh * 0.16f)) c = kLightRim;
            if (dist_text(label, px, py, ch) <= stroke) c = kWhite;
        }
        return c;
    });
}

void draw_menu_disc(uint8_t* rgba, int w, int h, float cx, float cy, float radius,
                    bool isPlus, const PromptConfig& cfg, bool clearInside) {
    render_region_rgba(rgba, w, h, cx, cy, radius + 1.0f, radius + 1.0f, clearInside, false, 1.0f,
                       [&](float px, float py) -> RGBA {
        RGBA c{0, 0, 0, 0};
        const float d = std::hypot(px, py);
        if (cfg.face == FaceStyle::kKeyboard) {
            if (d <= radius * 0.94f)
                c = kWhite;
            const float hw = radius * 0.78f, hh = radius * 0.68f;
            const float bd = dist_rbox(px, py, hw, hh, radius * 0.20f);
            if (bd <= 0.0f) {
                c = kDarkDisc;
                if (bd >= -radius * 0.10f) c = kLightRim;
                const std::string& label = cfg.keys[isPlus ? 8 : 9];
                const float ch = label.size() <= 1 ? radius * 0.72f
                               : label.size() == 2 ? radius * 0.56f
                                                   : radius * 0.44f;
                if (dist_text(label.c_str(), px, py, ch) <= std::max(0.8f, radius * 0.08f))
                    c = kWhite;
            }
            return c;
        }
        if (d > radius) return c;
        c = kDarkDisc;
        if (d >= radius * 0.84f) c = kLightRim;
        const float iconD = isPlus
            ? dist_menu_bars(px, py, radius * 0.42f, radius * 0.30f)
            : dist_view_icon(px, py, radius * 0.48f, cfg.face == FaceStyle::kPlayStation);
        if (iconD <= radius * 0.10f) c = kWhite;
        return c;
    });
}

int find_txt_left_x0(const uint8_t* rgba, int w, int h, int scale) {
    const int y0 = 6 * scale;
    const int y1 = std::min(h, 50 * scale);
    for (int x = 0; x < w; ++x) {
        for (int y = y0; y < y1; ++y) {
            if (rgba[(size_t(y) * w + x) * 4 + 3] > 16) return x;
        }
    }
    return -1;
}

void clear_rect(uint8_t* rgba, int w, int h, int x0, int x1) {
    x0 = std::max(0, x0);
    x1 = std::min(w, x1);
    for (int y = 0; y < h; ++y) {
        std::memset(rgba + (size_t(y) * w + x0) * 4, 0, size_t(x1 - x0) * 4);
    }
}

void fill_solid_rect(uint8_t* rgba, int w, int h, int x0, int y0, int x1, int y1, RGBA col) {
    x0 = std::max(0, x0); x1 = std::min(w, x1);
    y0 = std::max(0, y0); y1 = std::min(h, y1);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            uint8_t* p = rgba + (size_t(y) * w + x) * 4;
            p[0] = col.r; p[1] = col.g; p[2] = col.b; p[3] = col.a;
        }
    }
}

void fill_disc(uint8_t* rgba, int w, int h, float cx, float cy, float radius, RGBA col) {
    render_region_rgba(rgba, w, h, cx, cy, radius + 1.0f, radius + 1.0f, false, false, 1.0f,
                       [&](float px, float py) -> RGBA {
        return std::hypot(px, py) <= radius ? col : RGBA{0, 0, 0, 0};
    });
}

bool find_title_push_a_span(const uint8_t* rgba, int w, int h, int scale, int& outX0, int& outX1) {
    if (!rgba || w != 700 * scale || h != 66 * scale) return false;
    struct Span { int x0, x1, y0, y1; };
    std::vector<Span> spans;
    bool inSpan = false;
    int s0 = 0;
    for (int x = 0; x < w; ++x) {
        bool on = false;
        for (int y = 0; y < h; ++y) {
            if (rgba[(size_t(y) * w + x) * 4 + 3] > 20) { on = true; break; }
        }
        if (on && !inSpan) { s0 = x; inSpan = true; }
        else if (!on && inSpan) { spans.push_back({s0, x - 1, h, -1}); inSpan = false; }
    }
    if (inSpan) spans.push_back({s0, w - 1, h, -1});
    if (spans.size() < 3) return false;

    for (auto& sp : spans) {
        for (int y = 0; y < h; ++y) {
            for (int x = sp.x0; x <= sp.x1; ++x) {
                if (rgba[(size_t(y) * w + x) * 4 + 3] > 20) {
                    sp.y0 = std::min(sp.y0, y);
                    sp.y1 = std::max(sp.y1, y);
                }
            }
        }
    }
    auto is_a_sized = [&](const Span& sp) {
        const int sw = sp.x1 - sp.x0 + 1;
        const int sh = sp.y1 - sp.y0 + 1;
        return sw >= 28 * scale && sw <= 42 * scale && sh >= 26 * scale && sh <= 42 * scale;
    };
    // Spanish / French / Italian / Russian place standalone "A" at the right end.
    if (is_a_sized(spans.back())) {
        outX0 = spans.back().x0;
        outX1 = spans.back().x1;
        return true;
    }
    // English / Portuguese ("Press the A Button") have an isolated triangular 'A' mid-sentence.
    int matchIdx = -1;
    for (size_t i = 0; i < spans.size(); ++i) {
        const auto& sp = spans[i];
        if (!is_a_sized(sp)) continue;
        const int sh = sp.y1 - sp.y0 + 1;
        auto row_span = [&](int y) {
            int l = w, r = -1;
            for (int x = sp.x0; x <= sp.x1; ++x) {
                if (rgba[(size_t(y) * w + x) * 4 + 3] > 20) { l = std::min(l, x); r = std::max(r, x); }
            }
            return r >= l ? (r - l + 1) : 0;
        };
        const int topW = row_span(sp.y0 + sh / 6);
        const int botW = row_span(sp.y1 - sh / 6);
        if (topW > 0 && botW > 0 && float(topW) <= float(botW) * 0.78f) {
            if (matchIdx >= 0) return false; // ambiguous
            matchIdx = int(i);
        }
    }
    if (matchIdx >= 0) {
        outX0 = spans[matchIdx].x0;
        outX1 = spans[matchIdx].x1;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Monochrome font glyph rasterizer (1-channel coverage, top-down cell coords)

void raster_font_cell(uint8_t* alphaPlane, int sheetW, int sheetH,
                      int cellX, int cellY, int cellW, int cellH,
                      FontIcon icon, const PromptConfig& cfg) {
    const float cx = cellW * 0.5f;
    const float cy = cellH * 0.5f;
    const float unit = std::min(float(cellW), float(cellH));
    constexpr int kSS = 4;

    auto eval_alpha = [&](float px, float py) -> float {
        // Face buttons (A, B, X, Y)
        if (icon == FontIcon::FaceA || icon == FontIcon::FaceB ||
            icon == FontIcon::FaceX || icon == FontIcon::FaceY) {
            const int wiiuIdx = int(icon) - int(FontIcon::FaceA);
            if (cfg.face == FaceStyle::kKeyboard) {
                const float bd = dist_rbox(px, py, unit * 0.45f, unit * 0.37f, unit * 0.12f);
                const float rim = std::fabs(bd) <= unit * 0.052f ? 1.0f : 0.0f;
                const std::string& lbl = cfg.keys[wiiuIdx];
                const float ch = lbl.size() <= 1 ? unit * 0.44f
                               : lbl.size() == 2 ? unit * 0.34f
                                                 : unit * 0.27f;
                const float txt = dist_text(lbl.c_str(), px, py, ch) <= unit * 0.050f ? 1.0f : 0.0f;
                return std::max(rim, txt);
            }
            const int mapped = std::clamp(cfg.buttons[wiiuIdx], 0, 3);
            const float r = unit * 0.43f;
            const float ring = std::fabs(std::hypot(px, py) - r) <= unit * 0.052f ? 1.0f : 0.0f;
            if (cfg.face == FaceStyle::kPlayStation) {
                const float sh = dist_ps_shape(mapped, px, py, unit * 0.20f) <= unit * 0.062f ? 1.0f : 0.0f;
                return std::max(ring, sh);
            }
            static constexpr const char* kLetters[4] = {"A", "B", "X", "Y"};
            const float txt = dist_text(kLetters[mapped], px, py, unit * 0.42f) <= unit * 0.058f ? 1.0f : 0.0f;
            return std::max(ring, txt);
        }
        // Shoulders (L, R, ZL, ZR)
        if (icon == FontIcon::L || icon == FontIcon::R ||
            icon == FontIcon::ZL || icon == FontIcon::ZR) {
            const int sIdx = int(icon) - int(FontIcon::L);
            std::string lblBuf;
            const char* lbl = nullptr;
            if (cfg.face == FaceStyle::kKeyboard) {
                lblBuf = cfg.keys[4 + sIdx];
                lbl = lblBuf.c_str();
            } else {
                lbl = shoulder_label(cfg.shoulders, sIdx);
            }
            const float bd = dist_rbox(px, py, unit * 0.45f, unit * 0.34f, unit * 0.13f);
            const float rim = std::fabs(bd) <= unit * 0.052f ? 1.0f : 0.0f;
            const size_t len = std::strlen(lbl);
            const float ch = len <= 1 ? unit * 0.40f : len == 2 ? unit * 0.34f : unit * 0.26f;
            const float txt = dist_text(lbl, px, py, ch) <= unit * 0.050f ? 1.0f : 0.0f;
            return std::max(rim, txt);
        }
        // Plus / Minus
        const bool isPlus = (icon == FontIcon::Plus);
        if (cfg.face == FaceStyle::kKeyboard) {
            const float bd = dist_rbox(px, py, unit * 0.45f, unit * 0.37f, unit * 0.12f);
            const float rim = std::fabs(bd) <= unit * 0.052f ? 1.0f : 0.0f;
            const std::string& lbl = cfg.keys[isPlus ? 8 : 9];
            const float ch = lbl.size() <= 1 ? unit * 0.44f
                           : lbl.size() == 2 ? unit * 0.34f
                                             : unit * 0.27f;
            const float txt = dist_text(lbl.c_str(), px, py, ch) <= unit * 0.050f ? 1.0f : 0.0f;
            return std::max(rim, txt);
        }
        const float r = unit * 0.43f;
        const float ring = std::fabs(std::hypot(px, py) - r) <= unit * 0.052f ? 1.0f : 0.0f;
        const float innerD = isPlus
            ? dist_menu_bars(px, py, unit * 0.21f, unit * 0.15f)
            : dist_view_icon(px, py, unit * 0.22f, cfg.face == FaceStyle::kPlayStation);
        const float inner = innerD <= unit * 0.052f ? 1.0f : 0.0f;
        return std::max(ring, inner);
    };

    for (int y = 0; y < cellH; ++y) {
        const int sy = (sheetH - 1) - (cellY + y);
        if (sy < 0 || sy >= sheetH) continue;
        for (int x = 0; x < cellW; ++x) {
            const int sx = cellX + x;
            if (sx < 0 || sx >= sheetW) continue;
            float sum = 0.0f;
            for (int jy = 0; jy < kSS; ++jy) {
                for (int jx = 0; jx < kSS; ++jx) {
                    const float px = (x + (jx + 0.5f) / kSS) - cx;
                    const float py = (y + (jy + 0.5f) / kSS) - cy;
                    sum += eval_alpha(px, py);
                }
            }
            alphaPlane[size_t(sy) * sheetW + sx] = uint8_t(std::clamp(sum / (kSS * kSS) * 255.0f + 0.5f, 0.0f, 255.0f));
        }
    }
}

inline uint16_t be16(const uint8_t* p) { return uint16_t((uint16_t(p[0]) << 8) | p[1]); }
inline uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

bool icon_for_codepoint(uint32_t cp, FontIcon& out) {
    switch (cp) {
    case 0xE000: out = FontIcon::FaceA; return true;
    case 0xE001: out = FontIcon::FaceB; return true;
    case 0xE002: out = FontIcon::FaceX; return true;
    case 0xE003: out = FontIcon::FaceY; return true;
    case 0xE004: case 0xE083: out = FontIcon::L; return true;
    case 0xE005: case 0xE084: out = FontIcon::R; return true;
    case 0xE085: out = FontIcon::ZL; return true;
    case 0xE086: out = FontIcon::ZR; return true;
    case 0xE045: out = FontIcon::Plus; return true;
    case 0xE046: out = FontIcon::Minus; return true;
    default: return false;
    }
}

} // namespace

PromptConfig current_config() {
    PromptConfig cfg;
    const auto style = input_map::active_prompt_style();
    const auto mapping = input_map::current();
    cfg.face = style.face;
    cfg.shoulders = style.shoulders;
    cfg.buttons = style.buttons;
    cfg.nintendo = (mapping.prompts == input_map::Mapping::Prompts::kNintendo);
    if (cfg.face == FaceStyle::kKeyboard) {
        static constexpr int kActions[10] = {
            input_map::kA, input_map::kB, input_map::kX, input_map::kY,
            input_map::kL, input_map::kR, input_map::kZL, input_map::kZR,
            input_map::kPlus, input_map::kMinus,
        };
        for (int i = 0; i < 10; ++i)
            cfg.keys[i] = shorten_key(input_map::prompt_key_label(mapping, kActions[i]));
    }
    return cfg;
}

TargetKind classify_picture(uint64_t hash, uint32_t width, uint32_t height, uint32_t format) {
    if (format != 0x433) return TargetKind::None;
    if (width == 96 && height == 96) {
        if (hash == 0x3c8f6f4536e9ca7full) return TargetKind::ACKeyA0;
        if (hash == 0x107f4f82851d58f4ull) return TargetKind::ACKeyA1;
        return TargetKind::None;
    }
    if (width == 342 && height == 86) {
        if (hash == 0x8145b3c8e2155ed0ull) return TargetKind::ManualBarA;
        if (hash == 0x4d7b77dc47ea000dull) return TargetKind::ManualBarB;
        if (hash == 0xf1d0f0f48b5c2280ull) return TargetKind::ManualBarX;
        if (hash == 0xd36082622d69f8f0ull) return TargetKind::ManualBarY;
        return TargetKind::None;
    }
    if (width == 368 && height == 86) {
        if (hash == 0xb35af085002c11d8ull) return TargetKind::ManualSelect;
        return TargetKind::None;
    }
    if (width == 224 && height == 56) {
        if (hash == 0xd075240c05a9bd1bull || hash == 0xeac60659bd0a0cf1ull || hash == 0x21948f5211bb794full)
            return TargetKind::TxtNext;
        if (hash == 0xf0fc3d69a6bf2242ull || hash == 0x07b8f77e39d98261ull || hash == 0x99e63d2b2d1efdf7ull)
            return TargetKind::TxtSkip;
        return TargetKind::TxtMaybe224;
    }
    if (width == 238 && height == 100 && hash == 0x4492e014b767c044ull)
        return TargetKind::WdwAccess;
    if (width == 230 && height == 120 && hash == 0x43020b097dd0bc93ull)
        return TargetKind::WdwAccessL;
    if (width == 864 && height == 486 && hash == 0xa1d43c40d25939daull)
        return TargetKind::ManualBg;
    if (width == 700 && height == 66) {
        if (hash == 0xedc5ff5d79271d67ull || hash == 0x6c96f960b3a1c9b6ull || hash == 0xe0ddd2dffc326b42ull)
            return TargetKind::TitlePushA;
        return TargetKind::TitlePushAMaybe;
    }
    return TargetKind::None;
}

TargetKind detect_title_push_a(const uint8_t* rgba, int w, int h) {
    int x0 = 0, x1 = 0;
    return find_title_push_a_span(rgba, w, h, 1, x0, x1) ? TargetKind::TitlePushA : TargetKind::None;
}

TargetKind detect_txt_224(const uint8_t* rgba, int w, int h) {
    if (!rgba || w != 224 || h != 56) return TargetKind::None;
    const int x0 = find_txt_left_x0(rgba, w, h, 1);
    if (x0 < 4 || x0 > 140) return TargetKind::None;

    auto alpha_at = [&](int x, int y) -> uint8_t {
        if (x < 0 || x >= w || y < 0 || y >= h) return 0;
        return rgba[(size_t(y) * w + x) * 4 + 3];
    };
    auto is_white_at = [&](int x, int y) -> bool {
        if (x < 0 || x >= w || y < 0 || y >= h) return false;
        const uint8_t* p = rgba + (size_t(y) * w + x) * 4;
        return p[3] > 200 && p[0] > 215 && p[1] > 215 && p[2] > 215;
    };

    // Must look like the white-sticker button icon at left of TxtNext/TxtSkip.
    if (!is_white_at(x0 + 3, 27)) return TargetKind::None;

    const uint8_t tl = alpha_at(x0 + 2, 10);
    const uint8_t bl = alpha_at(x0 + 2, 44);
    const uint8_t mid = alpha_at(x0 + 3, 27);
    if (tl < 64 && bl < 64 && mid > 180) {
        // Round [A] button (TxtNext): verify gap or dip around x0 + 41.
        bool hasColGap = false;
        for (int gx = x0 + 39; gx <= x0 + 44 && gx < w; ++gx) {
            uint8_t maxA = 0;
            for (int y = 10; y < 46; ++y) maxA = std::max(maxA, alpha_at(gx, y));
            if (maxA < 80) { hasColGap = true; break; }
        }
        if (hasColGap) return TargetKind::TxtNext;
    }

    const uint8_t ulWall = alpha_at(x0 + 5, 16);
    const uint8_t llWall = alpha_at(x0 + 5, 38);
    const uint8_t urCut = alpha_at(x0 + 44, 13);
    if (ulWall > 180 && llWall > 180 && urCut < 64) {
        return TargetKind::TxtSkip;
    }
    return TargetKind::None;
}

bool parse_bffnt_layout(uint32_t ffntAddr, uint32_t tglpAddr,
                        uint32_t expectSheetW, uint32_t expectSheetH,
                        uint32_t mem2Start,
                        const std::function<const uint8_t*(uint32_t, size_t)>& readGuest,
                        FontLayout& out) {
    out = {};
    const uint8_t* ffnt = readGuest(ffntAddr, 0x34);
    const uint8_t* tglp = readGuest(tglpAddr, 32);
    if (!ffnt || !tglp) return false;
    if ((std::memcmp(ffnt, "FFNT", 4) != 0 && std::memcmp(ffnt, "FFNU", 4) != 0) ||
        std::memcmp(ffnt + 0x14, "FINF", 4) != 0)
        return false;
    if (std::memcmp(tglp, "TGLP", 4) != 0) return false;

    const uint8_t cellW = tglp[8];
    const uint8_t cellH = tglp[9];
    const uint8_t sheets = tglp[10];
    const uint16_t cols = be16(tglp + 20);
    const uint16_t rows = be16(tglp + 22);
    const uint16_t sheetW = be16(tglp + 24);
    const uint16_t sheetH = be16(tglp + 26);
    if (sheets != 1 || !cellW || !cellH || !cols || !rows) return false;
    if (sheetW != expectSheetW || sheetH != expectSheetH) return false;
    if (uint32_t(cols) * (cellW + 1) + 1 > sheetW || uint32_t(rows) * (cellH + 1) + 1 > sheetH)
        return false;

    auto resolve = [&](uint32_t ptr) -> uint32_t {
        if (!ptr) return 0;
        return ptr < mem2Start ? (ffntAddr + ptr) : ptr;
    };

    static constexpr uint32_t kWanted[] = {
        0xE000, 0xE001, 0xE002, 0xE003,
        0xE004, 0xE005,
        0xE045, 0xE046,
        0xE083, 0xE084, 0xE085, 0xE086,
    };

    uint32_t cmap = resolve(be32(ffnt + 0x14 + 28));
    for (int hop = 0; cmap && hop < 32; ++hop) {
        const uint8_t* hdr = readGuest(cmap, 14);
        if (!hdr) break;
        const uint16_t lo = be16(hdr + 0);
        const uint16_t hi = be16(hdr + 2);
        const uint16_t type = be16(hdr + 4);
        const uint32_t next = resolve(be32(hdr + 8));

        if (hi >= 0xE000 && lo <= 0xE086) {
            if (type == 0) {
                const uint16_t firstGlyph = be16(hdr + 12);
                for (uint32_t cp : kWanted) {
                    if (cp < lo || cp > hi) continue;
                    const uint32_t g = firstGlyph + (cp - lo);
                    FontIcon icon{};
                    if (g < uint32_t(cols) * rows && icon_for_codepoint(cp, icon))
                        out.cells.push_back({icon, uint16_t(g % cols), uint16_t(g / cols)});
                }
            } else if (type == 1) {
                const size_t count = size_t(hi - lo) + 1;
                if (count <= 4096) {
                    const uint8_t* tbl = readGuest(cmap + 12, count * 2);
                    if (tbl) {
                        for (uint32_t cp : kWanted) {
                            if (cp < lo || cp > hi) continue;
                            const uint16_t g = be16(tbl + (cp - lo) * 2);
                            FontIcon icon{};
                            if (g != 0xFFFF && g < uint32_t(cols) * rows && icon_for_codepoint(cp, icon))
                                out.cells.push_back({icon, uint16_t(g % cols), uint16_t(g / cols)});
                        }
                    }
                }
            } else if (type == 2) {
                const uint16_t count = be16(hdr + 12);
                if (count <= 4096) {
                    const uint8_t* tbl = readGuest(cmap + 14, size_t(count) * 4);
                    if (tbl) {
                        for (uint16_t i = 0; i < count; ++i) {
                            const uint16_t cp = be16(tbl + i * 4);
                            const uint16_t g = be16(tbl + i * 4 + 2);
                            FontIcon icon{};
                            if (g != 0xFFFF && g < uint32_t(cols) * rows && icon_for_codepoint(cp, icon))
                                out.cells.push_back({icon, uint16_t(g % cols), uint16_t(g / cols)});
                        }
                    }
                }
            }
        }
        cmap = next;
    }

    if (out.cells.empty()) return false;
    out.cellW = cellW;
    out.cellH = cellH;
    out.cols = cols;
    out.rows = rows;
    out.sheetW = sheetW;
    out.sheetH = sheetH;
    return true;
}

bool stamp_menu_button(uint8_t* rgba, int w, int h, float cx, float cy,
                       bool isPlus, const PromptConfig& cfg) {
    if (!rgba) return false;
    if (cfg.face != FaceStyle::kPlayStation && cfg.face != FaceStyle::kXbox &&
        cfg.face != FaceStyle::kKeyboard)
        return false;
    draw_menu_disc(rgba, w, h, cx, cy, 18.2f, isPlus, cfg, /*clearInside=*/false);
    return true;
}

bool patch_picture(TargetKind kind, const PromptConfig& cfg,
                   uint8_t* rgba, int w, int h, int scale) {
    if (!rgba || !cfg.active() || scale < 1) return false;
    const float s = float(scale);
    const bool hasFace = (cfg.face != FaceStyle::kOriginal);
    const bool hasShoulder = (cfg.shoulders != ShoulderStyle::kOriginal || cfg.face == FaceStyle::kKeyboard);
    const bool hasMenu = (cfg.face == FaceStyle::kPlayStation || cfg.face == FaceStyle::kXbox ||
                          cfg.face == FaceStyle::kKeyboard);

    switch (kind) {
    case TargetKind::ACKeyA0:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 47.5f * s, 47.5f * s, 16.8f * s, 0, cfg,
                       /*replaceCircle=*/true, /*stickerHalo=*/false, 128.0f / 255.0f);
        return true;
    case TargetKind::ACKeyA1:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 47.5f * s, 47.5f * s, 32.5f * s, 0, cfg,
                       /*replaceCircle=*/true, /*stickerHalo=*/false, 1.0f);
        return true;
    case TargetKind::ManualBarA:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 47.0f * s, 43.5f * s, 18.8f * s, 0, cfg,
                       /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f, /*keyCompact=*/true);
        return true;
    case TargetKind::ManualBarB:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 47.0f * s, 38.5f * s, 18.8f * s, 1, cfg,
                       /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f, /*keyCompact=*/true);
        return true;
    case TargetKind::ManualBarX:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 46.0f * s, 41.5f * s, 18.8f * s, 2, cfg,
                       /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f, /*keyCompact=*/true);
        return true;
    case TargetKind::ManualBarY:
        if (!hasFace) return false;
        draw_face_disc(rgba, w, h, 48.0f * s, 44.5f * s, 18.8f * s, 3, cfg,
                       /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f, /*keyCompact=*/true);
        return true;
    case TargetKind::ManualSelect:
        if (!hasMenu) return false;
        draw_menu_disc(rgba, w, h, 39.0f * s, 42.0f * s, 18.8f * s, true, cfg,
                       /*clearInside=*/false);
        return true;
    case TargetKind::TxtNext: {
        if (!hasFace) return false;
        const int x0 = find_txt_left_x0(rgba, w, h, scale);
        if (x0 < 0) return false;
        clear_rect(rgba, w, h, x0, x0 + 41 * scale);
        draw_face_disc(rgba, w, h, float(x0) + 20.0f * s, 27.0f * s, 14.5f * s, 0, cfg,
                       /*clearInside=*/false, /*stickerHalo=*/true, 1.0f);
        return true;
    }
    case TargetKind::TxtSkip: {
        if (!hasShoulder) return false;
        const int x0 = find_txt_left_x0(rgba, w, h, scale);
        if (x0 < 0) return false;
        clear_rect(rgba, w, h, x0, x0 + 47 * scale);
        draw_shoulder_badge(rgba, w, h, float(x0) + 23.0f * s, 27.0f * s,
                            18.0f * s, 12.2f * s, 1 /*R*/, cfg,
                            /*clearInside=*/false, /*stickerHalo=*/true);
        return true;
    }
    case TargetKind::WdwAccess:
    case TargetKind::WdwAccessL: {
        if (!hasFace) return false;
        const float cx = (kind == TargetKind::WdwAccess ? 53.0f : 47.0f) * s;
        const float cy = (kind == TargetKind::WdwAccess ? 49.5f : 47.5f) * s;
        if (cfg.face == FaceStyle::kKeyboard) {
            constexpr RGBA kCreamPaper{252, 248, 232, 255};
            fill_disc(rgba, w, h, cx, cy, 24.8f * s, kCreamPaper);
            draw_face_disc(rgba, w, h, cx, cy, 21.5f * s, 0, cfg,
                           /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f, /*keyCompact=*/false);
        } else {
            draw_face_disc(rgba, w, h, cx, cy, 22.8f * s, 0, cfg,
                           /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f);
        }
        return true;
    }
    case TargetKind::ManualBg: {
        if (!hasFace && !hasMenu) return false;
        if (hasFace) {
            // GamePad diamond face buttons: A=East, B=South, X=North, Y=West
            static constexpr float kPos[4][2] = {
                {591.0f, 241.0f}, // A (East)
                {573.0f, 258.0f}, // B (South)
                {573.0f, 223.5f}, // X (North)
                {555.0f, 241.0f}, // Y (West)
            };
            for (int i = 0; i < 4; ++i) {
                const float cx = kPos[i][0] * s, cy = kPos[i][1] * s;
                fill_disc(rgba, w, h, cx, cy, 10.6f * s, kWhite);
                draw_face_disc(rgba, w, h, cx, cy, 8.6f * s, i, cfg,
                               /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f,
                               /*keyCompact=*/false);
            }
        }
        if (hasMenu) {
            // Erase micro "START"/"SELECT" text under + and - and replace both discs
            fill_solid_rect(rgba, w, h, 548 * scale, 292 * scale, 563 * scale, 297 * scale, kWhite);
            fill_solid_rect(rgba, w, h, 547 * scale, 313 * scale, 564 * scale, 319 * scale, kWhite);
            fill_disc(rgba, w, h, 554.5f * s, 284.5f * s, 6.8f * s, kWhite);
            fill_disc(rgba, w, h, 554.5f * s, 305.5f * s, 6.8f * s, kWhite);
            const float mr = (cfg.face == FaceStyle::kKeyboard ? 7.2f : 6.3f) * s;
            draw_menu_disc(rgba, w, h, 554.5f * s, 284.5f * s, mr, true, cfg, false);
            draw_menu_disc(rgba, w, h, 554.5f * s, 305.5f * s, mr, false, cfg, false);
        }
        return true;
    }
    case TargetKind::TitlePushA: {
        if (!hasFace) return false;
        int x0 = 0, x1 = 0;
        if (!find_title_push_a_span(rgba, w, h, scale, x0, x1)) return false;
        clear_rect(rgba, w, h, x0 - 1 * scale, x1 + 2 * scale);
        const float cx = 0.5f * float(x0 + x1);
        const float cy = 36.5f * s;
        draw_face_disc(rgba, w, h, cx, cy, 16.5f * s, 0, cfg,
                       /*replaceCircle=*/false, /*stickerHalo=*/false, 1.0f,
                       /*keyCompact=*/false, /*darkBorder=*/true);
        return true;
    }
    default:
        return false;
    }
}

void patch_font_sheet(const FontLayout& layout, const PromptConfig& cfg,
                      uint8_t* alphaPlane, int scale) {
    if (!alphaPlane || !cfg.active() || scale < 1) return;
    const int sheetW = int(layout.sheetW) * scale;
    const int sheetH = int(layout.sheetH) * scale;
    const int cellW = int(layout.cellW) * scale;
    const int cellH = int(layout.cellH) * scale;
    const bool hasFace = (cfg.face != FaceStyle::kOriginal);
    const bool hasShoulder = (cfg.shoulders != ShoulderStyle::kOriginal || cfg.face == FaceStyle::kKeyboard);
    const bool hasMenu = (cfg.face == FaceStyle::kPlayStation || cfg.face == FaceStyle::kXbox ||
                          cfg.face == FaceStyle::kKeyboard);

    for (const FontCell& cell : layout.cells) {
        const bool isFace = (cell.icon == FontIcon::FaceA || cell.icon == FontIcon::FaceB ||
                             cell.icon == FontIcon::FaceX || cell.icon == FontIcon::FaceY);
        const bool isShoulder = (cell.icon == FontIcon::L || cell.icon == FontIcon::R ||
                                 cell.icon == FontIcon::ZL || cell.icon == FontIcon::ZR);
        const bool isMenu = (cell.icon == FontIcon::Plus || cell.icon == FontIcon::Minus);
        if ((isFace && !hasFace) || (isShoulder && !hasShoulder) || (isMenu && !hasMenu))
            continue;
        const int cellX = (1 + int(cell.col) * (int(layout.cellW) + 1)) * scale;
        const int cellY = (1 + int(cell.row) * (int(layout.cellH) + 1)) * scale;
        raster_font_cell(alphaPlane, sheetW, sheetH, cellX, cellY, cellW, cellH, cell.icon, cfg);
    }
}

} // namespace pmcs::prompts
