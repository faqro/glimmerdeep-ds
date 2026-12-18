// Top-screen room tile art, matching Phaser GameScene.loadRoom / draw25DWallTile / updateDoorVisuals pixel-for-pixel.
// Palette 15 (main engine) layout: 1 floorDark, 2 floorLight, 3 wallDark, 4 wallTop, 5 accent, 6 arrow yellow,
// 7 gate backing, 8 gate frame, 9 gate bar, 10 gate bar highlight, 11 gate crossbar,
// 12/13 secret-crack hint over wallTop/wallDark (boss-gate orange/centre in the Level 7 hallway),
// 14 obstacle accent (Level 7: void vein A), 15 (Level 7: void vein B).
// Anvil-room door block: 12 outline, 13 rivets, 15 cross bars (recoloured per room), 11 body, 10 light edge.
#include "renderer.hpp"
#include <cstdlib>

namespace Gfx {

namespace {

template <typename F>
void paintBlock4(uint16_t* gfx, int base, F f) {
    for (int q = 0; q < 4; q++) {
        uint16_t* p = gfx + (base + q) * 16;
        for (int y = 0; y < 8; y++) {
            int gy = (q >> 1) * 8 + y;
            for (int x = 0; x < 2; x++) {
                int gx = (q & 1) * 8 + x * 4;
                p[y * 2 + x] = (uint16_t)((f(gx + 3, gy) << 12) | (f(gx + 2, gy) << 8) | (f(gx + 1, gy) << 4) | f(gx, gy));
            }
        }
    }
}

inline bool inRect(int x, int y, int rx, int ry, int rw, int rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }

// Jagged crack of a secret-room wall (tile-local pixels); an accent glint trails it one pixel to the right (clamped to the tile)
constexpr uint8_t kCrack[][2] = {
    {8,0},{8,1},{8,2},{7,3},{8,3},{7,4},{8,4},{8,5},{9,5},{8,6},{9,6},{9,7},{10,7},{9,8},
    {8,9},{9,9},{7,10},{8,10},{7,11},{6,12},{7,12},{6,13},{5,14},{5,15},
    {6,4},{5,5},{4,5},{3,6},{2,6},{1,7},{0,7},
    {11,8},{12,8},{13,9},{14,10},{15,10},
    {6,10},{5,11},{4,11},{3,12},{2,13},{1,13},
    {10,5},{11,4},{12,4},{13,3},{14,3}
};

bool crackAt(int x, int y) {
    for (const auto& p : kCrack) if (p[0] == x && p[1] == y) return true;
    return false;
}
// kind: 0 plain, 1 secret-crack hint, 2 obstacle accent centre, 3 sealed boss gate
uint8_t wallPix(int x, int y, int inset, int topH, int kind) {
    bool top = x >= inset && x < 16 - inset && y >= 1 && y < 1 + topH;
    uint8_t c = top ? 4 : 3;
    if (kind == 1) {
        if (crackAt(x, y)) c = 15;
        else if (crackAt(x - 1, y) || (x == 15 && crackAt(15, y))) c = top ? 12 : 13;
    } else if (kind == 2) {
        if (inRect(x, y, 6, 4, 4, 4)) c = 14;
    } else if (kind == 3) {
        if (inRect(x, y, 4, 3, 8, 10)) c = 12;
        if (inRect(x, y, 6, 5, 4, 6)) c = 13;
    }
    return c;
}

// Open doorway: floorLight tile with the yellow arrow (triangle tip 4px out, shaft behind it). dir 0=N 1=S 2=W 3=E
uint8_t arrowPix(int x, int y, int dir) {
    int ux = x, uy = y;
    if (dir == 1) uy = 15 - y;
    else if (dir == 2) { ux = y; uy = x; }
    else if (dir == 3) { ux = y; uy = 15 - x; }
    int hw2 = 2 * (uy - 4) + 1; // twice the triangle half width at this row centre
    bool head = uy >= 4 && uy <= 7 && std::abs(2 * ux + 1 - 16) <= hw2;
    bool shaft = (ux == 7 || ux == 8) && uy >= 8 && uy <= 11;
    return (head || shaft) ? 6 : 2;
}

// Closed gate: dark backing, 1px frame, crossbar and four iron bars (horizontal gate for N/S doors)
uint8_t gatePix(int x, int y, bool horizontal) {
    int u = horizontal ? x : y; // along the gate
    int v = horizontal ? y : x; // across the gate
    uint8_t c = 7;
    if (v == 0 || v == 15) c = 8;
    if (v == 7 || v == 8) c = 11;
    // bars span 12px across the gate (v 2..13 for N/S, u 2..13 for W/E)
    if (horizontal) {
        if (y >= 2 && y <= 13) {
            int m = (x - 1) & 3, bar = (x - 1) >> 2;
            if (x >= 1 && x <= 14 && bar < 4 && m < 2) c = (m == 0) ? 10 : 9;
        }
    } else {
        if (x >= 2 && x <= 13) {
            int m = (y - 1) & 3, bar = (y - 1) >> 2;
            if (y >= 1 && y <= 14 && bar < 4 && m < 2) c = (m == 0) ? 10 : 9;
        }
    }
    (void)u;
    return c;
}

uint8_t veinPix(int x, int y, uint8_t floorIdx) {
    if (inRect(x, y, 4, 6, 3, 1)) return 15;
    if (inRect(x, y, 3, 5, 6, 1) || inRect(x, y, 7, 6, 1, 5)) return 14;
    return floorIdx;
}

// Reinforced block of an anvil room's doorway (palette: 12 outline, 11 body, 10 light edge, 15 cross bars, 13 rivets; see setAnvilDoorColors)
uint8_t anvilDoorPix(int x, int y) {
    if (x < 1 || x > 14 || y < 1 || y > 14) return 12;
    uint8_t c = 11;
    if (x == 1 || y == 1) c = 10;
    if (x == 7 || x == 8 || y == 7 || y == 8) c = 15;
    if ((x == 3 || x == 4 || x == 11 || x == 12) && (y == 3 || y == 4 || y == 11 || y == 12)) c = 13;
    return c;
}

uint16_t mix15(uint16_t fg, uint16_t bg, int alpha256) {
    int fr = fg & 31, fgn = (fg >> 5) & 31, fb = (fg >> 10) & 31;
    int br = bg & 31, bgn = (bg >> 5) & 31, bb = (bg >> 10) & 31;
    int r = (fr * alpha256 + br * (256 - alpha256)) >> 8;
    int g = (fgn * alpha256 + bgn * (256 - alpha256)) >> 8;
    int b = (fb * alpha256 + bb * (256 - alpha256)) >> 8;
    return (uint16_t)RGB15(r, g, b);
}

} // namespace

void Renderer::buildTopRoomTiles(uint16_t* gfx, uint16_t* pal) {
    pal[15 * 16 + 0] = 0;
    pal[15 * 16 + 1] = RGB15(3, 3, 6);
    pal[15 * 16 + 2] = RGB15(5, 4, 8);
    pal[15 * 16 + 3] = RGB15(6, 5, 10);
    pal[15 * 16 + 4] = RGB15(10, 8, 16);
    pal[15 * 16 + 5] = RGB15(28, 18, 24);
    pal[15 * 16 + 6] = RGB15(31, 28, 12);  // 0xffe066 arrow
    pal[15 * 16 + 7] = RGB15(2, 2, 6);     // gate backing (recomputed per biome)
    pal[15 * 16 + 8] = RGB15(6, 8, 10);    // 0x334155
    pal[15 * 16 + 9] = RGB15(8, 10, 13);   // 0x475569
    pal[15 * 16 + 10] = RGB15(18, 20, 23); // 0x94a3b8
    pal[15 * 16 + 11] = RGB15(12, 14, 17); // 0x64748b
    pal[15 * 16 + 12] = RGB15(20, 14, 22);
    pal[15 * 16 + 13] = RGB15(14, 10, 18);
    pal[15 * 16 + 14] = RGB15(18, 12, 20);
    pal[15 * 16 + 15] = RGB15(0, 0, 0);

    auto solid = [&](int tile, uint8_t c) {
        uint16_t w = (uint16_t)((c << 12) | (c << 8) | (c << 4) | c);
        for (int i = 0; i < 16; i++) gfx[tile * 16 + i] = w;
    };
    solid(RT_EMPTY, 0);
    solid(RT_FLOOR_DARK, 1);
    solid(RT_FLOOR_LIGHT, 2);

    paintBlock4(gfx, 48, [](int x, int y) { return wallPix(x, y, 1, 10, 0); });            // RT_WALL_DARK
    paintBlock4(gfx, 52, [](int x, int y) { return wallPix(x, y, 1, 14, 0); });            // RT_WALL_TOP
    paintBlock4(gfx, 56, [](int x, int y) { return wallPix(x, y, 2, 10, 0); });            // RT_PILLAR
    paintBlock4(gfx, 60, [](int x, int y) { return wallPix(x, y, 1, 10, 1); });            // RT_SECRET_CRACK
    paintBlock4(gfx, RT_PILLAR_TALL, [](int x, int y) { return wallPix(x, y, 2, 14, 0); });
    paintBlock4(gfx, RT_SECRET_CRACK_TALL, [](int x, int y) { return wallPix(x, y, 1, 14, 1); });
    paintBlock4(gfx, RT_OBSTACLE, [](int x, int y) { return wallPix(x, y, 2, 10, 2); });
    paintBlock4(gfx, RT_OBSTACLE_TALL, [](int x, int y) { return wallPix(x, y, 2, 14, 2); });
    paintBlock4(gfx, RT_BOSS_GATE, [](int x, int y) { return wallPix(x, y, 1, 10, 3); });
    paintBlock4(gfx, RT_BOSS_GATE_TALL, [](int x, int y) { return wallPix(x, y, 1, 14, 3); });
    paintBlock4(gfx, RT_ANVIL_DOOR, [](int x, int y) { return anvilDoorPix(x, y); });
    paintBlock4(gfx, RT_FLOOR_DARK_VEIN, [](int x, int y) { return veinPix(x, y, 1); });
    paintBlock4(gfx, RT_FLOOR_LIGHT_VEIN, [](int x, int y) { return veinPix(x, y, 2); });
    paintBlock4(gfx, RT_DOOR_OPEN_N, [](int x, int y) { return arrowPix(x, y, 0); });
    paintBlock4(gfx, RT_DOOR_OPEN_S, [](int x, int y) { return arrowPix(x, y, 1); });
    paintBlock4(gfx, RT_DOOR_OPEN_W, [](int x, int y) { return arrowPix(x, y, 2); });
    paintBlock4(gfx, RT_DOOR_OPEN_E, [](int x, int y) { return arrowPix(x, y, 3); });
    paintBlock4(gfx, RT_DOOR_LOCKED_H, [](int x, int y) { return gatePix(x, y, true); });
    paintBlock4(gfx, RT_DOOR_LOCKED_V, [](int x, int y) { return gatePix(x, y, false); });
}

void Renderer::applyBiomePalette(const Data::BiomeDef& biome) {
    BG_PALETTE[15 * 16 + 1] = biome.floorDark15;
    BG_PALETTE[15 * 16 + 2] = biome.floorLight15;
    BG_PALETTE[15 * 16 + 3] = biome.wallDark15;
    BG_PALETTE[15 * 16 + 4] = biome.wallTop15;
    BG_PALETTE[15 * 16 + 5] = biome.accent15;
    BG_PALETTE[15 * 16 + 7] = mix15(RGB15(2, 1, 4), biome.floorLight15, 184); // 0x100d24 at alpha .72
    BG_PALETTE[15 * 16 + 12] = mix15(biome.accent15, biome.wallTop15, 153);    // crack glint: accent at alpha .6
    BG_PALETTE[15 * 16 + 13] = mix15(biome.accent15, biome.wallDark15, 153);
    if (biome.level == 7) {
        BG_PALETTE[15 * 16 + 14] = mix15(RGB15(2, 1, 4), biome.floorLight15, 217); // 0x140a26 at alpha .85
        BG_PALETTE[15 * 16 + 15] = mix15(RGB15(0, 0, 0), biome.floorLight15, 230);  // 0x020105 at alpha .9
    } else {
        BG_PALETTE[15 * 16 + 14] = mix15(biome.accent15, biome.wallTop15, 115);     // accent at alpha .45
        BG_PALETTE[15 * 16 + 15] = mix15(RGB15(1, 1, 2), biome.wallDark15, 230);    // crack: 0x0b0917 at alpha .9
    }
}

void Renderer::setBossGateColors() {
    uint16_t orange = mix15(RGB15(31, 17, 3), BG_PALETTE[15 * 16 + 4], 192); // 0xff8c1a at alpha .75
    BG_PALETTE[15 * 16 + 12] = orange;
    BG_PALETTE[15 * 16 + 13] = mix15(RGB15(1, 1, 2), orange, 230);           // 0x0b0917 at alpha .9
}

// Anvil-room doors share the room with other doors/obstacles, so only entries free there are recoloured: 12/13 (secret-crack hint, unused
// beside an anvil door) and 15 (Level 7 void vein only). Body and light edge reuse the gate bar colours (10/11).
void Renderer::setAnvilDoorColors() {
    BG_PALETTE[15 * 16 + 12] = RGB15(3, 5, 6);    // 0x1f2937 outline
    BG_PALETTE[15 * 16 + 13] = RGB15(26, 26, 27); // 0xd1d5db rivets
    BG_PALETTE[15 * 16 + 15] = RGB15(6, 8, 10);   // 0x374151 cross bars
}

} // namespace Gfx
