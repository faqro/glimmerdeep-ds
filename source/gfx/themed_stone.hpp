#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Gfx {

// Floor-themed 16x20 shrine and altar sprites, mirroring PixelArtGenerator.drawShrineAndAltar (top face + front face).
// Pixels are palette indices 1..STONE_COLORS (0 = transparent); `pal` holds the 0xRRGGBB colours.
constexpr int STONE_W = 16, STONE_H = 20, STONE_COLORS = 8;

struct ThemedStone {
    uint8_t px[STONE_W * STONE_H];
    uint32_t pal[STONE_COLORS];
};

inline void paintThemedStone(ThemedStone& out, bool altar, uint16_t floorDark15, uint16_t floorLight15, uint16_t wallTop15, uint16_t accent15) {
    enum { OUTLINE = 1, TOP, TOP_HI, FRONT, FRONT_LO, GLOW, GLOW_HI, GLOW_LO };
    auto expand = [](uint16_t c, int shift) { const int v = (c >> shift) & 31; return (v << 3) | (v >> 2); };
    const double ac[3] = { (double)expand(accent15, 0), (double)expand(accent15, 5), (double)expand(accent15, 10) };
    const double fl[3] = { (double)expand(floorLight15, 0), (double)expand(floorLight15, 5), (double)expand(floorLight15, 10) };
    double st[3] = { (double)expand(wallTop15, 0), (double)expand(wallTop15, 5), (double)expand(wallTop15, 10) };
    for (int i = 0; i < 3; i++) st[i] += (fl[i] - st[i]) * 0.2;
    if (0.3 * st[0] + 0.59 * st[1] + 0.11 * st[2] < 70)
        for (int i = 0; i < 3; i++) st[i] += (ac[i] - st[i]) * 0.3;
    auto pack = [](double r, double g, double b) {
        auto q = [](double v) { return (uint32_t)std::max(0L, std::min(255L, std::lround(v))); };
        return (q(r) << 16) | (q(g) << 8) | q(b);
    };
    auto stone = [&](double f) { return pack(st[0] * f, st[1] * f, st[2] * f); };
    out.pal[OUTLINE - 1] = pack(expand(floorDark15, 0) * 0.5, expand(floorDark15, 5) * 0.5, expand(floorDark15, 10) * 0.5);
    out.pal[TOP - 1] = stone(1.1);
    out.pal[TOP_HI - 1] = stone(1.45);
    out.pal[FRONT - 1] = stone(0.65);
    out.pal[FRONT_LO - 1] = stone(0.45);
    out.pal[GLOW - 1] = pack(ac[0], ac[1], ac[2]);
    out.pal[GLOW_HI - 1] = pack(ac[0] + (255 - ac[0]) * 0.6, ac[1] + (255 - ac[1]) * 0.6, ac[2] + (255 - ac[2]) * 0.6);
    out.pal[GLOW_LO - 1] = pack(ac[0] * 0.6, ac[1] * 0.6, ac[2] * 0.6);

    for (int i = 0; i < STONE_W * STONE_H; i++) out.px[i] = 0;
    auto r = [&](int x, int y, int w, int h, int col) {
        for (int yy = std::max(0, y); yy < std::min(STONE_H, y + h); yy++)
            for (int xx = std::max(0, x); xx < std::min(STONE_W, x + w); xx++) out.px[yy * STONE_W + xx] = (uint8_t)col;
    };

    if (!altar) {
        static const char* const heart[7] = { ".oo..oo.", "oHHooGGo", "oHGGGGGo", "oGGGGGGo", ".oGGGGo.", "..oGGo..", "...oo..." };
        for (int y = 0; y < 7; y++)
            for (int x = 0; x < 8; x++) {
                const char ch = heart[y][x];
                if (ch != '.') r(4 + x, y, 1, 1, ch == 'o' ? GLOW_LO : ch == 'H' ? GLOW_HI : GLOW);
            }
        r(1, 8, 14, 11, OUTLINE);
        r(2, 9, 12, 4, TOP);
        r(2, 9, 12, 1, TOP_HI);
        r(2, 13, 12, 5, FRONT);
        r(2, 17, 12, 1, FRONT_LO);
        r(8, 14, 1, 3, FRONT_LO);
        r(4, 15, 1, 1, FRONT_LO);
        r(6, 10, 4, 2, GLOW_LO);
        r(7, 10, 2, 1, GLOW);
        r(7, 14, 2, 3, GLOW);
        r(6, 15, 4, 1, GLOW);
    } else {
        r(3, 1, 10, 14, OUTLINE);
        r(4, 2, 8, 3, TOP);
        r(4, 2, 8, 1, TOP_HI);
        r(4, 5, 8, 9, FRONT);
        r(4, 13, 8, 1, FRONT_LO);
        r(5, 5, 1, 2, FRONT_LO);
        r(11, 9, 1, 3, FRONT_LO);
        r(7, 6, 2, 1, GLOW);
        r(6, 7, 1, 3, GLOW);
        r(9, 7, 1, 3, GLOW);
        r(7, 10, 2, 1, GLOW);
        r(7, 8, 2, 1, GLOW_HI);
        r(1, 13, 14, 6, OUTLINE);
        r(2, 14, 12, 2, TOP);
        r(2, 14, 12, 1, TOP_HI);
        r(2, 16, 12, 2, FRONT);
        r(2, 17, 12, 1, FRONT_LO);
    }
}

} // namespace Gfx