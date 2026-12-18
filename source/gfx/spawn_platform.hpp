#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <nds.h>

namespace Gfx {

// Crumbling stone slab the player spawns on (floors 2-6): 58x38 pixels: a 34x32 slab (22px top face, 10px front face) drawn 12 px from the left, with three steps down its front and both sides.
// Mirrors PixelArtGenerator.drawSpawnPlatform pixel for pixel, including its LCG, so every port draws the same slab.
// Pixels are palette indices 1..SPAWN_PLATFORM_COLORS (0 = transparent).
constexpr int SPAWN_PLATFORM_W = 58, SPAWN_PLATFORM_H = 38, SPAWN_PLATFORM_COLORS = 10;

struct SpawnPlatformArt {
    uint8_t px[SPAWN_PLATFORM_W * SPAWN_PLATFORM_H];
    uint16_t pal[SPAWN_PLATFORM_COLORS]; // BGR555
};

inline void paintSpawnPlatform(SpawnPlatformArt& out, int levelIndex, uint16_t floorDark15, uint16_t floorLight15, uint16_t wallTop15, uint16_t accent15) {
    if (levelIndex == 6) wallTop15 = (uint16_t)(11 | (9 << 5) | (17 << 10)); // floor 7's wall colour is nearly black: use the lifted 0x5a4a8a for every slab colour
    constexpr int CW = SPAWN_PLATFORM_W, CH = SPAWN_PLATFORM_H, OX = 12, W = 34, H = 32, TOP_H = 22; // W x H = slab body drawn at x = OX, CW x CH = canvas incl. the steps
    enum { OUTLINE = 1, TOP_BASE, TOP_HI, TOP_LO, FRONT_BASE, FRONT_LO, FRONT_EDGE, FRONT_SPECK, CRACK, MOSS };
    struct Rgb { int r, g, b; };
    auto hex = [](uint16_t c) {
        const int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        return Rgb{ (r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2) };
    };
    auto toPal = [](int r, int g, int b) { return (uint16_t)RGB15((r * 31 + 127) / 255, (g * 31 + 127) / 255, (b * 31 + 127) / 255); };
    auto shade = [&](uint16_t c, double f) {
        const Rgb v = hex(c);
        auto cl = [&](int x) { return std::max(0, std::min(255, (int)std::lround(x * f))); };
        return toPal(cl(v.r), cl(v.g), cl(v.b));
    };
    auto mix = [&](uint16_t a, uint16_t b, double t) {
        const Rgb x = hex(a), y = hex(b);
        return toPal((int)std::lround(x.r + (y.r - x.r) * t), (int)std::lround(x.g + (y.g - x.g) * t), (int)std::lround(x.b + (y.b - x.b) * t));
    };
    out.pal[OUTLINE - 1] = shade(floorDark15, 0.55);
    out.pal[TOP_BASE - 1] = mix(wallTop15, floorLight15, 0.25);
    out.pal[TOP_HI - 1] = shade(wallTop15, 1.35);
    out.pal[TOP_LO - 1] = shade(wallTop15, 0.8);
    out.pal[FRONT_BASE - 1] = shade(wallTop15, 0.55);
    out.pal[FRONT_LO - 1] = shade(wallTop15, 0.38);
    out.pal[FRONT_EDGE - 1] = shade(wallTop15, 0.9);
    out.pal[FRONT_SPECK - 1] = shade(wallTop15, 0.7);
    out.pal[CRACK - 1] = shade(wallTop15, 0.6);
    out.pal[MOSS - 1] = mix(wallTop15, accent15, 0.35);

    uint32_t seed = 0x51abu + (uint32_t)levelIndex * 7919u;
    auto rnd = [&]() -> double {
        seed = seed * 1664525u + 1013904223u;
        return seed / 4294967296.0;
    };
    for (int i = 0; i < CW * CH; i++) out.px[i] = 0;
    auto rect = [&](int x, int y, int w, int h, int c) {
        for (int yy = std::max(0, y); yy < std::min(CH, y + h); yy++)
            for (int xx = std::max(0, x + OX); xx < std::min(CW, x + OX + w); xx++) out.px[yy * CW + xx] = (uint8_t)c;
    };
    auto chip = [&](int x, int y, int w, int h) { rect(x, y, w, h, 0); };

    rect(0, 0, W, H, OUTLINE);
    rect(1, 1, W - 2, TOP_H - 1, TOP_BASE);
    rect(1, TOP_H, W - 2, H - TOP_H - 1, FRONT_BASE);

    rect(1, 1, W - 2, 1, TOP_HI);
    rect(1, 1, 1, TOP_H - 1, TOP_HI);
    for (int sy : { 8, 15 }) rect(1, sy, W - 2, 1, TOP_LO);
    struct Seam { int y; int xs[3]; int n; };
    const Seam seams[3] = { { 1, { 12, 24, 0 }, 2 }, { 9, { 7, 19, 28 }, 3 }, { 16, { 13, 23, 0 }, 2 } };
    for (const Seam& s : seams)
        for (int k = 0; k < s.n; k++) rect(s.xs[k], s.y, 1, s.y == 1 ? 7 : s.y == 9 ? 6 : 5, TOP_LO);
    for (int i = 0; i < 40; i++) {
        const int x = 2 + (int)(rnd() * (W - 4));
        const int y = 2 + (int)(rnd() * (TOP_H - 3));
        rect(x, y, 1, 1, rnd() < 0.5 ? TOP_HI : TOP_LO);
    }

    rect(1, TOP_H, W - 2, 1, FRONT_EDGE);
    rect(1, H - 4, W - 2, 3, FRONT_LO);
    for (int sx : { 10, 22 }) rect(sx, TOP_H + 1, 1, H - TOP_H - 5, FRONT_LO);
    rect(1, TOP_H + 4, W - 2, 1, FRONT_LO);
    for (int i = 0; i < 16; i++) {
        const int x = 2 + (int)(rnd() * (W - 4));
        const int y = TOP_H + 1 + (int)(rnd() * (H - TOP_H - 3));
        rect(x, y, 1, 1, rnd() < 0.5 ? FRONT_LO : FRONT_SPECK);
    }

    for (int c = 0; c < 3; c++) {
        int x = 4 + (int)(rnd() * (W - 8));
        int y = 2 + (int)(rnd() * 4);
        const int len = 8 + (int)(rnd() * 8);
        for (int i = 0; i < len && y < TOP_H + 4; i++) {
            rect(x, y, 1, 1, CRACK);
            y += 1;
            if (rnd() < 0.5) x += rnd() < 0.5 ? -1 : 1;
            if (x < 2 || x > W - 3) break;
        }
    }

    for (int i = 0; i < 7; i++) {
        const int x = 2 + (int)(rnd() * (W - 4));
        const int y = 2 + (int)(rnd() * (H - 5));
        rect(x, y, 1 + (rnd() < 0.4 ? 1 : 0), 1, MOSS);
    }

    chip(0, 0, 3, 2);
    chip(0, 0, 1, 4);
    chip(W - 4, 0, 4, 2);
    chip(W - 1, 0, 1, 5);
    chip(0, H - 3, 4, 3);
    chip(W - 5, H - 2, 5, 2);
    chip(W - 2, H - 5, 2, 5);
    for (int i = 0; i < 6; i++) {
        const int x = 4 + (int)(rnd() * (W - 8));
        const int y = H - 1 - (rnd() < 0.5 ? 1 : 0);
        const int w = 1 + (int)(rnd() * 2);
        chip(x, y, w, 2);
    }
    for (int i = 0; i < 4; i++) {
        const int x = 3 + (int)(rnd() * (W - 6));
        rect(x, 0, 1, 1, OUTLINE);
        chip(x + 1, 0, 1, 1);
    }
    for (int i = 0; i < 3; i++) {
        const int w = 12 + i * 4;
        const int x = (W - w) / 2;
        const int y = TOP_H + i * 5;
        rect(x - 1, y, w + 2, i == 2 ? 6 : 5, OUTLINE);
        rect(x, y, w, 2, TOP_BASE);
        rect(x, y + 2, w, 3, FRONT_BASE);
        rect(x, y + 4, w, 1, FRONT_LO);
    }
    for (int side = 0; side < 2; side++) {
        for (int i = 0; i < 3; i++) {
            const int x = side == 0 ? -4 * (i + 1) : W + 4 * i;
            const int y = TOP_H + 3 + i * 2;
            const int h = H - y;
            rect(x - (side == 0 ? 1 : 0), y - 1, 5, h + 1, OUTLINE);
            rect(x, y, 4, 2, TOP_BASE);
            rect(x, y + 2, 4, h - 2, FRONT_BASE);
            rect(x, H - 1, 4, 1, FRONT_LO);
        }
    }
}

} // namespace Gfx
