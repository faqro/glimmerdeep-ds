#include "renderer.hpp"
#include "font.hpp"
#include "asset_ids.hpp"
#include "nyar_art.hpp"
#include "../data/enemies.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>

#define oamSet oamSetFast // renderer.hpp: three attribute stores instead of libnds' per-bitfield read-modify-writes

namespace Gfx {

Renderer g_renderer;

namespace {

constexpr int ENEMY_END = Assets::ENEMY_BASE + Assets::ENEMY_COUNT * 2;

int s_blankFrames = 0; // commitFrame() calls left until the screens come back after blankWhileLoading()

// VRAM ignores byte writes, so file data goes through a buffer and is stored as halfwords
bool readToVram(FILE* f, void* dst, size_t n) {
    static uint16_t buf[512];
    uint16_t* out = (uint16_t*)dst;
    while (n) {
        const size_t chunk = n < sizeof(buf) ? n : sizeof(buf);
        if (std::fread(buf, 1, chunk, f) != chunk) return false;
        for (size_t i = 0; i < chunk / 2; i++) *out++ = buf[i];
        n -= chunk;
    }
    return true;
}

// Loads a whole NitroFS file (at most maxBytes) into VRAM
void loadFileToVram(const char* path, void* dst, size_t maxBytes) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size > 0) readToVram(f, dst, std::min(maxBytes, (size_t)size) & ~size_t(1));
    std::fclose(f);
}

} // namespace

void commitFrame() {
    g_renderer.commitSubUi();
    commitText();
    if (s_blankFrames && --s_blankFrames == 0) setBrightness(3, 0);
}

void presentFrame() {
    swiWaitForVBlank();
    commitFrame();
}

void blankWhileLoading() {
    setBrightness(3, -16);
    s_blankFrames = 2; // the next frame is drawn first, then shown complete
}

void Renderer::commitSubUi() {
    if (!subUiVram_) return;
    DC_FlushRange(subUiShadow_, sizeof(subUiShadow_));
    dmaCopyHalfWords(3, subUiShadow_, subUiVram_, sizeof(subUiShadow_));
}

void Renderer::hideSprites() {
    beginFrame();
    endFrame();
}

void Renderer::loadSpriteSheets() {
    if (FILE* f = std::fopen("nitro:/gfx/sprites.pal", "rb")) {
        if (std::fread(spritePal_, 2, 256, f) != 256) std::memset(spritePal_, 0, sizeof(spritePal_));
        std::fclose(f);
    }
    // common.bin holds every cell except the enemies (enemies.bin); both are loaded once, so no menu or floor waits for the card
    if (FILE* f = std::fopen("nitro:/gfx/common.bin", "rb")) {
        for (uint16_t* vram : {vramAll_, subVramAll_}) {
            std::fseek(f, 0, SEEK_SET);
            readToVram(f, vram, Assets::ENEMY_BASE * 256);
            readToVram(f, vram + ENEMY_END * 128, (Assets::ATLAS_CELLS - ENEMY_END) * 256);
        }
        std::fclose(f);
    }
    loadFileToVram("nitro:/gfx/enemies.bin", vramAll_ + Assets::ENEMY_BASE * 128, Assets::ENEMY_COUNT * 512);
    loadFileToVram("nitro:/gfx/enemies.bin", subVramAll_ + Assets::ENEMY_BASE * 128, Assets::ENEMY_COUNT * 512);
    loadFileToVram("nitro:/gfx/bosses.bin", vramBosses_, Assets::BOSS_COUNT * 2 * 1024);
}

void Renderer::setFloorSprites(int levelIndex) {
    const int lvl = std::max(0, std::min(levelIndex, 6));
    if (lvl == spriteFloor_) return;
    spriteFloor_ = lvl;

    if (lvl == 6 && !nyarBody_) {
        nyarBody_ = (uint8_t*)std::malloc(NyarArt::BODY_SIZE);
        FILE* f = nyarBody_ ? std::fopen("nitro:/gfx/nyar_body.bin", "rb") : nullptr;
        if (!f || std::fread(nyarBody_, 1, NyarArt::BODY_SIZE, f) != (size_t)NyarArt::BODY_SIZE) {
            std::free(nyarBody_);
            nyarBody_ = nullptr;
        }
        if (f) std::fclose(f);
    } else if (lvl != 6 && nyarBody_) {
        std::free(nyarBody_);
        nyarBody_ = nullptr;
    }
}

// Helper to write a solid 8x8 4bpp tile (16 halfwords = 32 bytes) using 16-bit VRAM writes!
// (Nintendo DS VRAM ignores 8-bit byte writes.)
static void writeSolidTile4(uint16_t* dst, int tileIdx, uint8_t c) {
    uint16_t word = (uint16_t)((c << 12) | (c << 8) | (c << 4) | c);
    uint16_t* p = dst + tileIdx * 16;
    for (int i = 0; i < 16; i++) p[i] = word;
}

static void writeCheckerTile4(uint16_t* dst, int tileIdx, uint8_t c1, uint8_t c2) {
    uint16_t* p = dst + tileIdx * 16;
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 2; x++) {
            uint8_t p0 = ((x * 4 + 0 + y) & 1) ? c1 : c2;
            uint8_t p1 = ((x * 4 + 1 + y) & 1) ? c1 : c2;
            uint8_t p2 = ((x * 4 + 2 + y) & 1) ? c1 : c2;
            uint8_t p3 = ((x * 4 + 3 + y) & 1) ? c1 : c2;
            p[y * 2 + x] = (uint16_t)((p3 << 12) | (p2 << 8) | (p1 << 4) | p0);
        }
    }
}

static void writeBorderTile4(uint16_t* dst, int tileIdx, uint8_t fill, uint8_t border) {
    uint16_t* p = dst + tileIdx * 16;
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 2; x++) {
            auto pix = [&](int px) -> uint8_t {
                return (y == 0 || y == 7 || px == 0 || px == 7) ? border : fill;
            };
            p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
        }
    }
}

static void writeBoxSlice4(uint16_t* dst, int tileIdx, uint8_t fill, uint8_t border, bool t, bool b, bool l, bool r) {
    uint16_t* p = dst + tileIdx * 16;
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 2; x++) {
            auto pix = [&](int px) -> uint8_t {
                if ((t && y == 0) || (b && y == 7) || (l && px == 0) || (r && px == 7)) return border;
                return fill;
            };
            p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
        }
    }
}

static void writeCorrTile4(uint16_t* dst, int tileIdx, uint8_t bg, uint8_t line, bool horiz) {
    uint16_t* p = dst + tileIdx * 16;
    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 2; x++) {
            auto pix = [&](int px) -> uint8_t {
                if (horiz) return (y == 3 || y == 4) ? line : bg;
                return (px == 3 || px == 4) ? line : bg;
            };
            p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
        }
    }
}

// Helper to write a 16x16 2.5D block (four 8x8 4bpp tiles: TL, TR, BL, BR) using 16-bit VRAM writes,
// matching draw25DWallTile() in Phaser GameScene.ts.
static void write25DBlock4(uint16_t* dst, int baseTileIdx, uint8_t darkCol, uint8_t topCol, int insetX, int topH, bool cracked = false, uint8_t crackCol = 15, uint8_t glowCol = 5) {
    // 4 tiles: 0=TL (0..7,0..7), 1=TR (8..15,0..7), 2=BL (0..7,8..15), 3=BR (8..15,8..15)
    for (int q = 0; q < 4; q++) {
        int qx = (q & 1) * 8;
        int qy = (q >> 1) * 8;
        uint16_t* p = dst + (baseTileIdx + q) * 16;
        for (int y = 0; y < 8; y++) {
            int gy = qy + y;
            for (int x = 0; x < 2; x++) {
                auto pix = [&](int lx) -> uint8_t {
                    int gx = qx + lx;
                    if (cracked) {
                        if ((gx == gy && gx >= 3 && gx <= 12) || (gx + gy == 15 && gx >= 4 && gx <= 11)) {
                            return (gx & 1) ? crackCol : glowCol;
                        }
                    }
                    bool inTop = (gx >= insetX && gx < 16 - insetX && gy >= 1 && gy < 1 + topH);
                    return inTop ? topCol : darkCol;
                };
                p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
            }
        }
    }
}

// Writes a 16x16 (4 x 8x8 tiles) floor tile with a yellow arrow pointing out (0=N, 1=S, 2=W, 3=E)
static void writeDoorArrow4(uint16_t* gfx, int baseTile, int dir) {
    for (int sub = 0; sub < 4; sub++) {
        uint16_t* p = gfx + (baseTile + sub) * 16;
        int ox = (sub & 1) * 8;
        int oy = (sub >> 1) * 8;
        for (int y = 0; y < 8; y++) {
            for (int x = 0; x < 2; x++) {
                auto pix = [&](int pxLocal) -> uint16_t {
                    int gx = ox + pxLocal;
                    int gy = oy + y;
                    // Rotate into canonical "North/Up" coordinates (ux, uy)
                    int ux = gx, uy = gy;
                    if (dir == 1) { ux = gx; uy = 15 - gy; }       // South
                    else if (dir == 2) { ux = gy; uy = gx; }       // West
                    else if (dir == 3) { ux = gy; uy = 15 - gx; }  // East
                    bool inHead = (uy >= 3 && uy <= 7 && std::abs(ux - 8) <= (uy - 3));
                    bool inShaft = (uy >= 8 && uy <= 12 && (ux == 7 || ux == 8));
                    if (inHead || inShaft) return 13; // Yellow arrow
                    return 1; // Floor dark
                };
                p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
            }
        }
    }
}

// Writes a 16x16 (4 x 8x8 tiles) metal iron gate (horizontal for N/S doors, vertical for W/E doors)
static void writeDoorGate4(uint16_t* gfx, int baseTile, bool horizontal) {
    for (int sub = 0; sub < 4; sub++) {
        uint16_t* p = gfx + (baseTile + sub) * 16;
        int ox = (sub & 1) * 8;
        int oy = (sub >> 1) * 8;
        for (int y = 0; y < 8; y++) {
            for (int x = 0; x < 2; x++) {
                auto pix = [&](int pxLocal) -> uint16_t {
                    int gx = ox + pxLocal;
                    int gy = oy + y;
                    if (gx == 0 || gx == 15 || gy == 0 || gy == 15) return 12; // Iron frame
                    int u = horizontal ? gx : gy;
                    int v = horizontal ? gy : gx;
                    // Crossbar through middle
                    if (v == 7 || v == 8) return (v == 7) ? 9 : 12;
                    // 4 iron bars at u = 2..3, 6..7, 9..10, 13..14
                    if (v >= 2 && v <= 13) {
                        if (u == 2 || u == 6 || u == 9 || u == 13) return 14; // Highlight
                        if (u == 3 || u == 7 || u == 10 || u == 14) return 9; // Steel bar
                    }
                    return 15; // Dark iron backing
                };
                p[y * 2 + x] = (uint16_t)((pix(x * 4 + 3) << 12) | (pix(x * 4 + 2) << 8) | (pix(x * 4 + 1) << 4) | pix(x * 4 + 0));
            }
        }
    }
}

void Renderer::buildProceduralRoomTiles(uint16_t* gfx, uint16_t* pal) {
    // Palette 15 indices:
    // 0: transparent, 1: floorDark, 2: floorLight, 3: wallDark, 4: wallTop,
    // 5: accent, 6: doorOpen, 7: doorLocked, 8: hazard, 9: spike, 10: crate,
    // 11: uiDark, 12: uiBorder, 13: uiSel, 14: white, 15: black
    pal[15 * 16 + 0] = 0;
    pal[15 * 16 + 1] = RGB15(3, 3, 6);
    pal[15 * 16 + 2] = RGB15(5, 4, 8);
    pal[15 * 16 + 3] = RGB15(6, 5, 10);
    pal[15 * 16 + 4] = RGB15(10, 8, 16);
    pal[15 * 16 + 5] = RGB15(28, 18, 24);
    pal[15 * 16 + 6] = RGB15(12, 31, 26);
    pal[15 * 16 + 7] = RGB15(30, 8, 12);
    pal[15 * 16 + 8] = RGB15(26, 10, 4);
    pal[15 * 16 + 9] = RGB15(20, 20, 24);
    pal[15 * 16 + 10] = RGB15(18, 12, 6);
    pal[15 * 16 + 11] = RGB15(3, 2, 7);
    pal[15 * 16 + 12] = RGB15(12, 10, 20);
    pal[15 * 16 + 13] = RGB15(31, 27, 10);
    pal[15 * 16 + 14] = RGB15(31, 31, 31);
    pal[15 * 16 + 15] = RGB15(1, 1, 3);

    writeSolidTile4(gfx, RT_EMPTY, 0);
    writeSolidTile4(gfx, RT_FLOOR_DARK, 1);
    writeSolidTile4(gfx, RT_FLOOR_LIGHT, 2);
    // 2.5D walls & pillars (4 tiles per 16x16 block starting at tile index 48, 52, 56, 60)
    write25DBlock4(gfx, 48, 3, 4, 1, 10);                  // RT_WALL_DARK (hasBelow=false: 10px top, 5px front)
    write25DBlock4(gfx, 52, 3, 4, 1, 14);                  // RT_WALL_TOP  (hasBelow=true: 14px top)
    write25DBlock4(gfx, 56, 3, 4, 2, 10);                  // RT_PILLAR    (insetX=2, 10px top, 5px front)
    write25DBlock4(gfx, 60, 3, 4, 1, 10, true, 15, 5);      // RT_SECRET_CRACK
    writeDoorArrow4(gfx, 64, 0);                           // RT_DOOR_OPEN_N
    writeDoorArrow4(gfx, 68, 1);                           // RT_DOOR_OPEN_S
    writeDoorArrow4(gfx, 72, 2);                           // RT_DOOR_OPEN_W
    writeDoorArrow4(gfx, 76, 3);                           // RT_DOOR_OPEN_E
    writeDoorGate4(gfx, 80, true);                         // RT_DOOR_LOCKED_H
    writeDoorGate4(gfx, 84, false);                        // RT_DOOR_LOCKED_V
    writeBorderTile4(gfx, RT_DOOR_OPEN, 1, 13);
    writeBorderTile4(gfx, RT_DOOR_LOCKED, 15, 9);
    writeCheckerTile4(gfx, RT_HAZARD, 8, 5);
    writeCheckerTile4(gfx, RT_SPIKE_IDLE, 1, 9);
    writeCheckerTile4(gfx, RT_SPIKE_ACTIVE, 9, 14);
    writeBorderTile4(gfx, RT_CRATE, 10, 15);
    writeCheckerTile4(gfx, RT_EXIT_PORTAL, 6, 5);
    writeBorderTile4(gfx, RT_GOAL_TILE, 2, 6);
    writeSolidTile4(gfx, RT_UI_PANEL, 11);
    writeBorderTile4(gfx, RT_UI_SLOT, 11, 12);
    writeBorderTile4(gfx, RT_UI_SLOT_SEL, 11, 13);
    writeBorderTile4(gfx, RT_MAP_ROOM, 12, 15);
    writeBorderTile4(gfx, RT_MAP_CUR, 6, 14);
    writeBorderTile4(gfx, RT_MAP_BOSS, 7, 14);
    writeBorderTile4(gfx, RT_MAP_MERCHANT, 13, 15);
    writeBorderTile4(gfx, RT_MAP_TREASURE, 13, 14);
    writeBorderTile4(gfx, RT_MAP_HEAL, 5, 14);
    writeBorderTile4(gfx, RT_MAP_PUZZLE, 6, 12);
    writeSolidTile4(gfx, RT_MAP_CORRIDOR, 12);
    writeBorderTile4(gfx, RT_MAP_UNVISITED, 11, 12);
    writeCorrTile4(gfx, RT_MAP_CORR_H, 11, 14, true);
    writeCorrTile4(gfx, RT_MAP_CORR_V, 11, 14, false);

    // 9-slice box edges (0:T, 1:B, 2:L, 3:R, 4:TL, 5:TR, 6:BL, 7:BR)
    auto buildBoxSet = [&](int base, uint8_t border) {
        writeBoxSlice4(gfx, base + 0, 11, border, true,  false, false, false);
        writeBoxSlice4(gfx, base + 1, 11, border, false, true,  false, false);
        writeBoxSlice4(gfx, base + 2, 11, border, false, false, true,  false);
        writeBoxSlice4(gfx, base + 3, 11, border, false, false, false, true);
        writeBoxSlice4(gfx, base + 4, 11, border, true,  false, true,  false);
        writeBoxSlice4(gfx, base + 5, 11, border, true,  false, false, true);
        writeBoxSlice4(gfx, base + 6, 11, border, false, true,  true,  false);
        writeBoxSlice4(gfx, base + 7, 11, border, false, true,  false, true);
    };
    buildBoxSet(RT_BOX_N_BASE, 12);
    buildBoxSet(RT_BOX_S_BASE, 13);
}

void Renderer::init() {
    videoSetMode(MODE_0_2D);
    videoSetModeSub(MODE_0_2D);

    // VRAM banks
    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankB(VRAM_B_MAIN_SPRITE);
    vramSetBankC(VRAM_C_SUB_BG);
    vramSetBankD(VRAM_D_SUB_SPRITE);

    // Main BGs: BG0 = Text (32x24), BG1 = Room floor (512x512 map, streamed), BG2 = Splash (8bpp),
    // BG3 = Room walls (same tile set, drawn above actors that are y-sorted behind a wall: sprite prio 2 < wall prio 1)
    topTextBg_ = bgInit(0, BgType_Text4bpp, BgSize_T_256x256, 0, 1);
    topRoomBg_ = bgInit(1, BgType_Text4bpp, BgSize_T_512x512, 2, 2);
    topSplashBg_ = bgInit(2, BgType_Text8bpp, BgSize_T_256x256, 6, 4);
    topWallBg_ = bgInit(3, BgType_Text4bpp, BgSize_T_512x512, 28, 2);
    bgSetPriority(topTextBg_, 0);
    bgSetPriority(topWallBg_, 1);
    bgSetPriority(topRoomBg_, 3);
    bgSetPriority(topSplashBg_, 3);
    bgHide(topSplashBg_);

    // Sub BGs: BG0 = Text (32x24), BG1 = UI / Map (32x24)
    subTextBg_ = bgInitSub(0, BgType_Text4bpp, BgSize_T_256x256, 0, 1);
    subUiBg_ = bgInitSub(1, BgType_Text4bpp, BgSize_T_256x256, 2, 2);
    bgSetPriority(subTextBg_, 0);
    bgSetPriority(subUiBg_, 2);

    topRoomMap_ = bgGetMapPtr(topRoomBg_);
    topWallMap_ = bgGetMapPtr(topWallBg_);
    std::memset(roomTiles_, 0, sizeof(roomTiles_));
    std::memset(topRoomMap_, 0, 64 * 64 * 2);
    std::memset(topWallMap_, 0, 64 * 64 * 2);
    subUiVram_ = bgGetMapPtr(subUiBg_);
    subUiMap_ = subUiShadow_;

    initFont(topTextBg_, subTextBg_);
    buildTopRoomTiles(bgGetGfxPtr(topRoomBg_), BG_PALETTE);
    for (int i = 0; i < 16; i++) roomPal_[i] = BG_PALETTE[15 * 16 + i];
    buildProceduralRoomTiles(bgGetGfxPtr(subUiBg_), BG_PALETTE_SUB);

    // Load splash tiles (for title screen)
    loadFileToVram("nitro:/gfx/splash.img.bin", bgGetGfxPtr(topSplashBg_), 0x10000);
    loadFileToVram("nitro:/gfx/splash.map.bin", bgGetMapPtr(topSplashBg_), 0x800);
    if (FILE* f = std::fopen("nitro:/gfx/splash.pal.bin", "rb")) {
        if (std::fread(splashPal_, 2, 16, f) != 16) std::memset(splashPal_, 0, sizeof(splashPal_));
        std::fclose(f);
    }

    // Init OAM (extended 256-color sprite palettes on Main for solid-white hit flash)
    oamInit(&oamMain, SpriteMapping_1D_128, true);
    oamInit(&oamSub, SpriteMapping_1D_128, false);
    oamEnable(&oamMain);
    oamEnable(&oamSub);

    // Main Sprite VRAM: sprites_all cells from 0x0000, boss frames (8bpp, 14 KB) at 0xF000. Sub VRAM: sprites_all.
    vramAll_    = (uint16_t*)((uint8_t*)SPRITE_GFX + 0x0000);
    vramBosses_ = (uint16_t*)((uint8_t*)SPRITE_GFX + 0xF000);
    subVramAll_ = (uint16_t*)((uint8_t*)SPRITE_GFX_SUB + 0x0000);
    loadSpriteSheets();
    initSpriteVram();

    // VRAM_F holds Main Extended Sprite Palettes:
    // slot 0 = normal sprites, slot 1 = solid white flash, slot 2 = subtle weather (rain/acid/wind)
    vramSetBankF(VRAM_F_LCD);
    for (int i = 0; i < 256; i++) VRAM_F_EXT_SPR_PALETTE[0][i] = spritePal_[i];
    VRAM_F_EXT_SPR_PALETTE[1][0] = 0;
    for (int i = 1; i < 256; i++) VRAM_F_EXT_SPR_PALETTE[1][i] = RGB15(31, 31, 31);
    VRAM_F_EXT_SPR_PALETTE[2][0] = 0;
    VRAM_F_EXT_SPR_PALETTE[2][1] = RGB15(6, 12, 24);  // Dark blue rain
    VRAM_F_EXT_SPR_PALETTE[2][2] = RGB15(10, 26, 12); // Acid rain green
    VRAM_F_EXT_SPR_PALETTE[2][3] = RGB15(18, 26, 31); // Wind streak cyan
    VRAM_F_EXT_SPR_PALETTE[2][4] = RGB15(15, 12, 26); // Cloudbreaker tremor fill
    VRAM_F_EXT_SPR_PALETTE[2][5] = RGB15(23, 20, 31); // Cloudbreaker tremor rim
    VRAM_F_EXT_SPR_PALETTE[2][6] = RGB15(1, 0, 2);    // Blackhole void core (0x070412)
    VRAM_F_EXT_SPR_PALETTE[2][7] = RGB15(8, 1, 13);   // Blackhole inner purple (0x3b0764)
    VRAM_F_EXT_SPR_PALETTE[2][8] = RGB15(31, 9, 23);  // Blackhole magenta rim (0xff47b6)
    VRAM_F_EXT_SPR_PALETTE[2][9] = RGB15(13, 20, 2);  // Slime puddle base (0x65a30d)
    VRAM_F_EXT_SPR_PALETTE[2][10] = RGB15(21, 31, 10); // Slime puddle highlight (0xa6ff4d)
    VRAM_F_EXT_SPR_PALETTE[2][11] = RGB15(31, 17, 3);  // Beam outer orange (0xff8c1a)
    VRAM_F_EXT_SPR_PALETTE[2][12] = RGB15(31, 28, 12); // Beam mid gold (0xffe066)
    VRAM_F_EXT_SPR_PALETTE[2][13] = RGB15(31, 31, 31); // Beam white core (0xffffff)
    VRAM_F_EXT_SPR_PALETTE[2][14] = RGB15(31, 8, 0);   // Meteor fire red-orange (0xff4500)
    VRAM_F_EXT_SPR_PALETTE[2][15] = RGB15(31, 13, 6);  // Meteor orange (0xff6b35)
    VRAM_F_EXT_SPR_PALETTE[2][16] = RGB15(9, 4, 2);    // Meteor brown rock (0x4a2511)
    VRAM_F_EXT_SPR_PALETTE[2][17] = RGB15(31, 19, 3);  // Meteor warn/inner orange (0xff9f1c)
    VRAM_F_EXT_SPR_PALETTE[2][18] = RGB15(13, 30, 31); // Bubble cyan fill (0x6ef3ff)
    VRAM_F_EXT_SPR_PALETTE[2][19] = RGB15(21, 30, 31); // Bubble rim (0xa5f3fc)
    VRAM_F_EXT_SPR_PALETTE[2][20] = RGB15(11, 19, 22); // Ice cube fill (0x7dd3fc pre-dimmed for the 50% blend)
    VRAM_F_EXT_SPR_PALETTE[2][21] = RGB15(28, 30, 31); // Ice cube border (0xe0f2fe)
    VRAM_F_EXT_SPR_PALETTE[2][22] = RGB15(1, 9, 13);   // Ice crack (0x0c4a6e)
    VRAM_F_EXT_SPR_PALETTE[2][23] = RGB15(31, 31, 31); // Ice highlight
    VRAM_F_EXT_SPR_PALETTE[2][24] = RGB15(13, 30, 31); // Ward ring rim (0x6ef3ff)
    VRAM_F_EXT_SPR_PALETTE[2][25] = RGB15(3, 7, 7);    // Ward ring fill (0x6ef3ff x0.24 for the 50% blend)
    VRAM_F_EXT_SPR_PALETTE[2][26] = RGB15(1, 0, 1);    // Spawn-in circle fill (0x05030c)
    VRAM_F_EXT_SPR_PALETTE[2][27] = RGB15(17, 11, 30); // Spawn-in circle rim (0x8b5cf6)
    VRAM_F_EXT_SPR_PALETTE[2][28] = RGB15(13, 11, 22); // Spawn-in circle inner ring (0x6c5bb3)
    for (int i = 0; i < Gfx::NyarArt::PAL_COUNT; i++) VRAM_F_EXT_SPR_PALETTE[2][Gfx::NyarArt::PAL_BASE + i] = Gfx::NyarArt::PAL[i]; // Nyarlathotep art
    VRAM_F_EXT_SPR_PALETTE[3][0] = 0;
    VRAM_F_EXT_SPR_PALETTE[5][0] = 0;
    VRAM_F_EXT_SPR_PALETTE[6][0] = 0;
    for (int i = 1; i < 256; i++) {
        uint16_t c = spritePal_[i];
        int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        int nr = 31;
        int ng = std::min(31, (g + r) / 2 + 4);
        int nb = b / 5;
        VRAM_F_EXT_SPR_PALETTE[3][i] = RGB15(nr, ng, nb);
        int pr = std::min(31, (r * 24) / 31 + 8);
        int pg = (g * 16) / 31;
        int pb = 31;
        VRAM_F_EXT_SPR_PALETTE[4][i] = RGB15(pr, pg, pb);
        int lr = std::min(31, (r * 21) / 31 + 4);
        int lg = 31;
        int lb = std::min(31, (b * 10) / 31 + 2);
        VRAM_F_EXT_SPR_PALETTE[5][i] = RGB15(lr, lg, lb);
        // Slot 6: exact multiplicative tint for 0xff47b6 (RGB15(31, 9, 23)) - Eclipse Bow & Void Orb
        VRAM_F_EXT_SPR_PALETTE[6][i] = RGB15(r, (g * 9) / 31, (b * 23) / 31);
    }
    VRAM_F_EXT_SPR_PALETTE[4][0] = 0;
    {
        // Slots 12..15: multiplicative tints for Memory Simon runes (0xff5d8f, 0x66ffd9, 0xffe066, 0xc084fc)
        static const uint8_t kRuneTint[4][3] = { {31, 11, 17}, {12, 31, 26}, {31, 27, 12}, {23, 16, 31} };
        for (int t = 0; t < 4; t++) {
            VRAM_F_EXT_SPR_PALETTE[12 + t][0] = 0;
            for (int i = 1; i < 256; i++) {
                uint16_t c = spritePal_[i];
                int r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
                VRAM_F_EXT_SPR_PALETTE[12 + t][i] = RGB15((r * kRuneTint[t][0]) / 31, (g * kRuneTint[t][1]) / 31, (b * kRuneTint[t][2]) / 31);
            }
        }
    }
    vramSetBankF(VRAM_F_SPRITE_EXT_PALETTE);

    // Hardware alpha blending for OBJMODE_BLENDED weather sprites (50% opacity)
    REG_BLDCNT = BLEND_ALPHA | BLEND_DST_BG0 | BLEND_DST_BG1 | BLEND_DST_BG2 | BLEND_DST_BG3 | BLEND_DST_BACKDROP;
    REG_BLDALPHA = (8) | (8 << 8);

    // Procedural 16x16 8bpp weather sprites at 0x16000 (cell 352..354 in VRAM_B)
    {
        auto clearCell = [&](int cell) {
            uint16_t* dst = vramAll_ + cell * 128;
            for (int i = 0; i < 128; i++) dst[i] = 0;
        };
        auto setPx8 = [&](int cell, int px, int py, uint8_t col) {
            if (px < 0 || px >= 16 || py < 0 || py >= 16) return;
            uint16_t* dst = vramAll_ + cell * 128;
            int tx = px >> 3, ty = py >> 3;
            int lx = px & 7, ly = py & 7;
            int off = (ty * 2 + tx) * 32 + ly * 4 + (lx >> 1);
            uint16_t cur = dst[off];
            if (lx & 1) cur = (uint16_t)((cur & 0x00FF) | ((uint16_t)col << 8));
            else        cur = (uint16_t)((cur & 0xFF00) | (uint16_t)col);
            dst[off] = cur;
        };
        // 32x32 OAM sprites read 4 tiles per row (row-major), unlike the 2x2 layout of 16x16 cells
        auto setPx32 = [&](int baseCell, int px, int py, uint8_t col) {
            if (px < 0 || px >= 32 || py < 0 || py >= 32) return;
            uint16_t* dst = vramAll_ + baseCell * 128;
            int lx = px & 7, ly = py & 7;
            int off = ((py >> 3) * 4 + (px >> 3)) * 32 + ly * 4 + (lx >> 1);
            uint16_t cur = dst[off];
            if (lx & 1) cur = (uint16_t)((cur & 0x00FF) | ((uint16_t)col << 8));
            else        cur = (uint16_t)((cur & 0xFF00) | (uint16_t)col);
            dst[off] = cur;
        };
        // Cell 352: small 2x6 (3:1) dark-blue raindrop
        clearCell(352);
        for (int ry = 5; ry <= 10; ry++) {
            setPx8(352, 7, ry, 1);
            setPx8(352, 8, ry, 1);
        }
        // Cell 353: small 2x6 (3:1) acid raindrop
        clearCell(353);
        for (int ry = 5; ry <= 10; ry++) {
            setPx8(353, 7, ry, 2);
            setPx8(353, 8, ry, 2);
        }
        // Cell 354: thin 8x1 horizontal wind streak
        clearCell(354);
        for (int wx = 4; wx <= 11; wx++) setPx8(354, wx, 8, 3);
        // Cell 355: 16x16 Cloudbreaker tremor circle (radius ~7.5, rim=5, fill=4)
        clearCell(355);
        for (int cy = 0; cy < 16; cy++) {
            for (int cx = 0; cx < 16; cx++) {
                int dx2 = (cx * 2 + 1) - 16;
                int dy2 = (cy * 2 + 1) - 16;
                int d2 = dx2 * dx2 + dy2 * dy2; // radius 7.5 -> 2*r = 15 -> 225
                if (d2 <= 225) {
                    setPx8(355, cx, cy, (d2 >= 144) ? 5 : 4);
                }
            }
        }
        // Cell 356: 16x16 Void Orb blackhole circle (outer magenta rim=8, inner purple=7, void core=6)
        clearCell(356);
        for (int cy = 0; cy < 16; cy++) {
            for (int cx = 0; cx < 16; cx++) {
                int dx2 = (cx * 2 + 1) - 16;
                int dy2 = (cy * 2 + 1) - 16;
                int d2 = dx2 * dx2 + dy2 * dy2;
                if (d2 <= 225) {
                    uint8_t col = (d2 >= 156) ? 8 : (d2 >= 72) ? 7 : 6;
                    setPx8(356, cx, cy, col);
                }
            }
        }
        // Cell 357: 16x16 organic slime puddle (matching Phaser spawnSlimeSplatter circles)
        clearCell(357);
        auto fillDisk = [&](int cx0, int cy0, int r0, uint8_t col) {
            for (int py = 0; py < 16; py++) {
                for (int px = 0; px < 16; px++) {
                    int dx = px - cx0, dy = py - cy0;
                    if (dx * dx + dy * dy <= r0 * r0) setPx8(357, px, py, col);
                }
            }
        };
        fillDisk(8, 8, 5, 9);
        fillDisk(5, 9, 3, 9);
        fillDisk(11, 7, 3, 9);
        fillDisk(9, 11, 2, 9);
        fillDisk(6, 6, 2, 10);
        fillDisk(10, 9, 2, 10);
        // Cell 358: 16x16 continuous glowing laser beam segment (horizontal, 7px thick: orange/gold/white core)
        clearCell(358);
        for (int lx = 0; lx < 16; lx++) {
            setPx8(358, lx, 5, 11);
            setPx8(358, lx, 6, 12);
            setPx8(358, lx, 7, 13);
            setPx8(358, lx, 8, 13);
            setPx8(358, lx, 9, 12);
            setPx8(358, lx, 10, 11);
        }
        // Cells 365/366: puzzle beam line core (2px, white) and glow (4px) as horizontal 16px strips
        clearCell(365);
        clearCell(366);
        for (int lx = 0; lx < 16; lx++) {
            setPx8(365, lx, 7, 13);
            setPx8(365, lx, 8, 13);
            for (int ly = 6; ly <= 9; ly++) setPx8(366, lx, ly, 13);
        }
        // Cell 359: 16x16 glowing laser endpoint flare
        clearCell(359);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 30) {
                    setPx8(359, px, py, (d2 <= 6) ? 13 : (d2 <= 16) ? 12 : 11);
                }
            }
        }
        // Cell 360: 16x16 Rocky Fiery Meteor (outer 0xff4500=14, 0xff6b35=15, rock 0x4a2511=16, hotspot 0xffe066=12)
        clearCell(360);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 56) {
                    uint8_t col = (d2 > 38) ? 14 : (d2 > 22) ? 15 : 16;
                    if ((px - 6) * (px - 6) + (py - 10) * (py - 10) <= 5) col = 12;
                    setPx8(360, px, py, col);
                }
            }
        }
        // Cell 361: 16x16 Meteor ground warning ring (0xff9f1c=17)
        clearCell(361);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 >= 36 && d2 <= 56) setPx8(361, px, py, 17);
            }
        }
        // Cell 362: 16x16 Meteor impact blaze (rim 0xffe066=12, outer 0xff4500=14, inner 0xff9f1c=17)
        clearCell(362);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 56) setPx8(362, px, py, (d2 >= 42) ? 12 : (d2 >= 20) ? 14 : 17);
            }
        }
        // Cell 363: 16x16 Transparent Bubble (rim=19, fill=18, top-left white highlight=13)
        clearCell(363);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 56) {
                    uint8_t col = (d2 >= 42) ? 19 : 18;
                    if ((px - 5) * (px - 5) + (py - 5) * (py - 5) <= 2) col = 13;
                    setPx8(363, px, py, col);
                }
            }
        }
        // Cell 364: 16x16 Default Melee Slash Circle (white core=13)
        clearCell(364);
        for (int py = 0; py < 16; py++) {
            for (int px = 0; px < 16; px++) {
                int dx = px - 8, dy = py - 8;
                if (dx * dx + dy * dy <= 56) setPx8(364, px, py, 13);
            }
        }
        // Cells 368..371: 32x32 Large Melee Slash Circle (for Starcleaver & Lantern Flail, no clipping!)
        for (int c = 368; c <= 371; c++) clearCell(c);
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                if (dx * dx + dy * dy <= 225) {
                    setPx32(368, px, py, 13);
                }
            }
        }
        // Cells 372..375: 32x32 Phaser-exact Rocky Fiery Meteor (r=14 outer 0xff4500=14, r=11 mid 0xff6b35=15, r=8 rock 0x4a2511=16, (-2,+2) r=4 hotspot 0xffe066=12)
        for (int c = 372; c <= 375; c++) clearCell(c);
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 196) {
                    uint8_t col = (d2 > 121) ? 14 : (d2 > 64) ? 15 : 16;
                    if ((dx + 2) * (dx + 2) + (dy - 2) * (dy - 2) <= 16) col = 12;
                    setPx32(372, px, py, col);
                }
            }
        }
        // Cells 376..379: 32x32 Meteor Diagonal Fiery Trail (from (10,2) to (22,30); outer 0xff4500=14, inner 0xffe066=12)
        for (int c = 376; c <= 379; c++) clearCell(c);
        for (int py = 2; py <= 30; py++) {
            int cx = 10 + ((py - 2) * 12) / 28;
            for (int px = 0; px < 32; px++) {
                int adx = std::abs(px - cx);
                uint8_t col = 0;
                if (py >= 10 && adx <= 2) col = 12;
                else if (adx <= 4) col = 14;
                if (col) {
                    setPx32(376, px, py, col);
                }
            }
        }
        // Cells 380..383: 32x32 Meteor Ground Shadow + Warning Ring (shadow r=10 col 6, ring r=14..15 col 17, fill col 15)
        for (int c = 380; c <= 383; c++) clearCell(c);
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                int d2 = dx * dx + dy * dy;
                uint8_t col = 0;
                if (d2 >= 196 && d2 <= 232) col = 17;
                else if (d2 <= 100) col = 6;
                else if (d2 < 196 && ((px + py) & 1) == 0) col = 15;
                if (col) {
                    setPx32(380, px, py, col);
                }
            }
        }
        // Cells 384..387: 32x32 Meteor Impact Blaze (rim r=13..15 col 12, outer r<13 col 14, inner r<=8 col 17)
        for (int c = 384; c <= 387; c++) clearCell(c);
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 232) {
                    uint8_t col = (d2 >= 169) ? 12 : (d2 > 64) ? 14 : 17;
                    setPx32(384, px, py, col);
                }
            }
        }

        // Cells 426..429: stepped soft glow disc (3 rings -> palette entries 1..3 of the glow tint slot)
        for (int c = 426; c <= 429; c++) clearCell(c);
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 15 * 15) setPx32(426, px, py, d2 <= 6 * 6 ? 3 : (d2 <= 10 * 10 ? 2 : 1));
            }
        }
        // Cell 424/425: rain splash ellipse outline (rx 3.5, ry 1.8) in rain-blue (1) / acid-green (2)
        clearCell(424);
        clearCell(425);
        static constexpr int8_t kSplash[12][2] = { {4,0},{3,1},{2,2},{0,2},{-2,2},{-3,1},{-4,0},{-3,-1},{-2,-2},{0,-2},{2,-2},{3,-1} };
        for (const auto& p : kSplash) { setPx8(424, 8 + p[0], 8 + p[1], 1); setPx8(425, 8 + p[0], 8 + p[1], 2); }
        // Cells 404..415: 32x32 frozen-enemy ice cube (20x20 box centred at 16,16): fill 404, border+frost highlight 408, cracks 412
        for (int c = 404; c <= 423; c++) clearCell(c);
        for (int py = 6; py <= 25; py++) {
            for (int px = 6; px <= 25; px++) {
                setPx32(404, px, py, 20);
                if (px == 6 || px == 25 || py == 6 || py == 25) setPx32(408, px, py, 21);
            }
        }
        for (int k = 2; k <= 6; k++) { setPx32(408, 6 + k, 8, 23); setPx32(408, 8, 6 + k, 23); }
        for (int k = 0; k < 11; k++) {
            setPx32(412, 8 + (k * 8) / 10, 8 + (k * 7) / 10, 22);   // top-left corner -> centre
            setPx32(412, 16 + (k * 7) / 10, 15 + (k * 9) / 10, 22); // centre -> bottom right
            setPx32(412, 16 - (k * 3) / 10, 15 + (k * 8) / 10, 22); // centre -> bottom left
        }
        for (int k = 0; k < 8; k++) setPx32(412, 9 + k, 8 + (k * 7) / 8, 23);
        // Cells 416..423: starward ward ring (radius 13): ring 416 (opaque rim), fill 420 (blended)
        for (int py = 0; py < 32; py++) {
            for (int px = 0; px < 32; px++) {
                int dx = px - 16, dy = py - 16;
                int d2 = dx * dx + dy * dy;
                if (d2 <= 13 * 13) setPx32(420, px, py, 25);
                if (d2 <= 13 * 13 && d2 >= 12 * 12) setPx32(416, px, py, 24);
            }
        }
    }

    for (int i = 0; i < 256; i++) SPRITE_PALETTE_SUB[i] = spritePal_[i];
}

void Renderer::setSplashMode(bool enabled) {
    if (enabled) {
        bgShow(topSplashBg_);
        bgHide(topRoomBg_);
        bgHide(topWallBg_);
        bgShow(topTextBg_);
        bgSetPriority(topTextBg_, 1); // sprites (priority 1) draw over the menu card tiles
        for (int i = 0; i < 16; i++) BG_PALETTE[i] = splashPal_[i]; // the splash art only uses entries 0..11; text rows 1.. stay intact
    } else {
        bgSetPriority(topTextBg_, 0);
        bgHide(topSplashBg_);
        bgShow(topRoomBg_);
        bgShow(topWallBg_);
        bgShow(topTextBg_);
        // The splash only overwrote the text palettes and nothing rewrites the tiles, so restore colours, not tiles
        restoreTextPalettes();
        clearText(false);
        clearText(true);
        for (int i = 0; i < 16; i++) BG_PALETTE[15 * 16 + i] = roomPal_[i];
        bgSetScroll(topTextBg_, 0, 0);
        bgSetScroll(subTextBg_, 0, 0);
        bgSetScroll(subUiBg_, 0, 0);
    }
    bgUpdate();
}

// applyBiomePalette() lives in renderer_tiles.cpp

void Renderer::clearRoomMap() {
    std::memset(roomTiles_, 0, sizeof(roomTiles_));
    std::memset(topRoomMap_, 0, 64 * 64 * 2);
    std::memset(topWallMap_, 0, 64 * 64 * 2);
    winTx0_ = winTy0_ = -9999;
    winDirty_ = true;
}

void Renderer::setRoomTile(int tx, int ty, RoomTile rt) {
    if (tx < 0 || tx >= ROOM_MAX || ty < 0 || ty >= ROOM_MAX) return;
    roomTiles_[ty * ROOM_MAX + tx] = (uint8_t)rt;
    winDirty_ = true;
}

// Writes one logical 16x16 tile (2x2 hardware tiles) into the floor or wall map at its wrapped position.
void Renderer::writeHwTile(int tx, int ty) {
    uint8_t rt = (tx >= 0 && ty >= 0 && tx < ROOM_MAX && ty < ROOM_MAX) ? roomTiles_[ty * ROOM_MAX + tx] : 0;
    uint16_t base = 0;
    bool multi = false, wall = false;
    switch (rt) {
        case RT_WALL_DARK: base = 48; multi = wall = true; break;
        case RT_WALL_TOP: base = 52; multi = wall = true; break;
        case RT_PILLAR: base = 56; multi = wall = true; break;
        case RT_SECRET_CRACK: base = 60; multi = wall = true; break;
        case RT_PILLAR_TALL: case RT_SECRET_CRACK_TALL: case RT_OBSTACLE: case RT_OBSTACLE_TALL:
        case RT_BOSS_GATE: case RT_BOSS_GATE_TALL: case RT_ANVIL_DOOR: base = rt; multi = wall = true; break;
        case RT_FLOOR_DARK_VEIN: case RT_FLOOR_LIGHT_VEIN: base = rt; multi = true; break;
        case RT_DOOR_OPEN_N: case RT_DOOR_OPEN_S: case RT_DOOR_OPEN_W: case RT_DOOR_OPEN_E: base = rt; multi = true; break;
        case RT_DOOR_LOCKED_H: case RT_DOOR_LOCKED_V: base = rt; multi = wall = true; break;
        default: break;
    }
    for (int q = 0; q < 4; q++) {
        int hx = (tx * 2 + (q & 1)) & 63, hy = (ty * 2 + (q >> 1)) & 63;
        int pos = ((hx >> 5) + (hy >> 5) * 2) * 1024 + (hy & 31) * 32 + (hx & 31);
        uint16_t floorVal, wallVal;
        if (wall) {
            floorVal = RT_FLOOR_DARK | TILE_PALETTE(15);
            wallVal = (uint16_t)((base + q) | TILE_PALETTE(15));
        } else {
            floorVal = (uint16_t)((multi ? base + q : rt) | TILE_PALETTE(15));
            wallVal = 0;
        }
        topRoomMap_[pos] = floorVal;
        topWallMap_[pos] = wallVal;
    }
}

void Renderer::refreshRoomWindow(bool force) {
    int tx0 = (camX_ >> 4) - 1, ty0 = (camY_ >> 4) - 1;
    if (!force && tx0 == winTx0_ && ty0 == winTy0_) return;
    const int dx = tx0 - winTx0_, dy = ty0 - winTy0_;
    const bool incremental = !force && winTx0_ != -9999 && dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1;
    winTx0_ = tx0;
    winTy0_ = ty0;
    if (incremental) {
        // The camera moved by one tile: the rest of the 19x15 window is already in the wrapped hardware maps
        if (dx != 0) {
            const int tx = dx > 0 ? tx0 + 18 : tx0;
            for (int ty = ty0; ty <= ty0 + 14; ty++) writeHwTile(tx, ty);
        }
        if (dy != 0) {
            const int ty = dy > 0 ? ty0 + 14 : ty0;
            for (int tx = tx0; tx <= tx0 + 18; tx++) writeHwTile(tx, ty);
        }
        return;
    }
    for (int ty = ty0; ty <= ty0 + 14; ty++) {
        for (int tx = tx0; tx <= tx0 + 18; tx++) writeHwTile(tx, ty);
    }
}

void Renderer::setCameraScroll(int camX, int camY) {
    camX_ = camX;
    camY_ = camY;
    refreshRoomWindow(winDirty_);
    winDirty_ = false;
    bgSetScroll(topRoomBg_, camX, camY);
    bgSetScroll(topWallBg_, camX, camY);
    bgUpdate();
}

void Renderer::clearSubUi() {
    std::memset(subUiMap_, 0, 32 * 24 * 2);
}

void Renderer::setSubTile(int tx, int ty, uint16_t tile, uint8_t pal) {
    if (tx < 0 || tx >= 32 || ty < 0 || ty >= 24) return;
    subUiMap_[ty * 32 + tx] = tile | TILE_PALETTE(pal);
}

void Renderer::fillSubRect(int tx, int ty, int w, int h, RoomTile rt, uint8_t pal) {
    if (rt == RT_UI_SLOT || rt == RT_UI_SLOT_SEL) {
        int base = (rt == RT_UI_SLOT_SEL) ? RT_BOX_S_BASE : RT_BOX_N_BASE;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                bool top = (y == 0), bot = (y == h - 1);
                bool left = (x == 0), right = (x == w - 1);
                uint16_t tile = RT_UI_PANEL;
                if (top && left) tile = (uint16_t)(base + 4);
                else if (top && right) tile = (uint16_t)(base + 5);
                else if (bot && left) tile = (uint16_t)(base + 6);
                else if (bot && right) tile = (uint16_t)(base + 7);
                else if (top) tile = (uint16_t)(base + 0);
                else if (bot) tile = (uint16_t)(base + 1);
                else if (left) tile = (uint16_t)(base + 2);
                else if (right) tile = (uint16_t)(base + 3);
                setSubTile(tx + x, ty + y, tile, pal);
            }
        }
        return;
    }
    for (int y = ty; y < ty + h; y++) {
        for (int x = tx; x < tx + w; x++) {
            setSubTile(x, y, (uint16_t)rt, pal);
        }
    }
}

void Renderer::beginFrame() {
    oamTopIdx_ = 0;
    oamRotIdx_ = 0;
    rotValidMask_ = 0;
    oamSubIdx_ = 0;
    frameNo_++;
    for (int i = 0; i < oamPrevTop_; i++) oamKey_[i] = 14000; // directly-emitted effect sprites sit above gameplay objects (entries past last frame's count are still at the default)
}

static inline uint16_t* offset256(uint16_t* base, int cellIdx, int bytesPerCell) {
    return (uint16_t*)((uint8_t*)base + cellIdx * bytesPerCell);
}

// Sprite drawing primitives (player, enemies, bosses, items, projectiles, env, HUD icons, reticle) live in renderer_sprites.cpp.

void Renderer::drawTopWeather(int x, int y, int kind) {
    if (oamTopIdx_ >= 128) return;
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - 8, y - 8, 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 352 + kind, 256), -1, false, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopTremorCircle(int x, int y, int scale256) {
    if (oamTopIdx_ >= 128) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = true;
        int inv = (256 * 256) / scale256;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - (dbl ? 16 : 8), y - (dbl ? 16 : 8), 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 355, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopIceCube(int x, int y, bool boss, bool cracked) {
    if (oamTopIdx_ + 2 >= 128 || x < -32 || x > 288 || y < -32 || y > 224) return;
    int affine = -1;
    bool dbl = false;
    if (boss && oamRotIdx_ < 32) {
        affine = oamRotIdx_++;
        dbl = true;
        oamRotateScale(&oamMain, affine, 0, 171, 171); // 30px box = 20px x1.5
    }
    int half = dbl ? 32 : 16;
    const int cells[3] = { 404, 408, 412 };
    for (int i = 0; i < (cracked ? 3 : 2); i++) {
        int idx = oamTopIdx_++;
        oamSet(&oamMain, idx, x - half, y - half, 1, 2, SpriteSize_32x32, SpriteColorFormat_256Color,
               offset256(vramAll_, cells[i], 256), affine, dbl, false, false, false, false);
        if (i == 0) oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
        oamKey_[idx] = 8000 + i; // behind the enemy sprite (OBJ-over-OBJ alpha isn't possible in hardware)
    }
}

void Renderer::drawTopWardRing(int x, int y) {
    if (oamTopIdx_ + 1 >= 128 || x < -32 || x > 288 || y < -32 || y > 224) return;
    for (int i = 0; i < 2; i++) {
        int idx = oamTopIdx_++;
        oamSet(&oamMain, idx, x - 16, y - 16, i == 0 ? 2 : 1, 2, SpriteSize_32x32, SpriteColorFormat_256Color,
               offset256(vramAll_, i == 0 ? 420 : 416, 256), -1, false, false, false, false, false);
        if (i == 0) oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
        oamKey_[idx] = i == 0 ? 5000 : 11000; // fill under the player, rim over it
    }
}

void Renderer::drawTopBlackhole(int x, int y, int scale256) {
    if (oamTopIdx_ >= 128) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = true;
        int inv = (256 * 256) / scale256;
        if (inv > 1024) inv = 1024;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    oamSet(&oamMain, oamTopIdx_++, x - (dbl ? 16 : 8), y - (dbl ? 16 : 8), 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 356, 256), affine, dbl, false, false, false, false);
}

void Renderer::drawTopSlimePuddle(int x, int y, bool fromEnemy) {
    if (oamTopIdx_ >= 128) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32) {
        affine = oamRotIdx_++;
        dbl = true;
        int inv = fromEnemy ? 160 : 128; // ~1.6x for enemy, 2.0x for player (~32px diameter)
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - (dbl ? 16 : 8), y - (dbl ? 16 : 8), 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 357, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopLaserSeg(int x, int y, int16_t angle) {
    if (oamTopIdx_ >= 128 || x < -8 || x > 264 || y < -8 || y > 200) return;
    int affine = -1;
    if (oamRotIdx_ < 32) {
        affine = oamRotIdx_++;
        oamRotateScale(&oamMain, affine, -angle, 256, 256);
    }
    oamSet(&oamMain, oamTopIdx_++, x - 8, y - 8, 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 358, 256), affine, false, false, false, false, false);
}

void Renderer::drawTopBeamLine(int x, int y, int16_t angle, uint32_t glowTint24) {
    if (oamTopIdx_ + 1 >= 128 || x < -8 || x > 264 || y < -8 || y > 200) return;
    int affine = -1;
    if (oamRotIdx_ < 32) {
        affine = oamRotIdx_++;
        oamRotateScale(&oamMain, affine, -angle, 256, 256);
    }
    uint8_t gp = (uint8_t)tintSlot(0x1000000u | (glowTint24 & 0xFFFFFFu));
    if (!gp) gp = 2;
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - 8, y - 8, 2, gp, SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 366, 256), affine, false, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
    oamKey_[idx] = 5000;
    idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - 8, y - 8, 2, 2, SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 365, 256), affine, false, false, false, false, false);
    oamKey_[idx] = 5001;
}

void Renderer::drawTopLaserFlare(int x, int y) {
    if (oamTopIdx_ >= 128 || x < -8 || x > 264 || y < -8 || y > 200) return;
    oamSet(&oamMain, oamTopIdx_++, x - 8, y - 8, 1, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 359, 256), -1, false, false, false, false, false);
}

void Renderer::drawTopMeteor(int x, int y) {
    if (oamTopIdx_ >= 128 || x < -24 || x > 280 || y < -24 || y > 216) return;
    oamSet(&oamMain, oamTopIdx_++, x - 16, y - 16, 0, 2,
           SpriteSize_32x32, SpriteColorFormat_256Color,
           offset256(vramAll_, 372, 256), -1, false, false, false, false, false);
}

void Renderer::drawTopMeteorTrail(int x, int y) {
    if (oamTopIdx_ >= 128 || x < -32 || x > 288 || y < -48 || y > 224) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32) {
        affine = oamRotIdx_++;
        dbl = true;
        oamRotateScale(&oamMain, affine, 0, 175, 175); // ~1.46x (~41px tall diagonal streak)
    }
    int half = dbl ? 32 : 16;
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - 8 - half, y - 21 - half, 0, 2,
           SpriteSize_32x32, SpriteColorFormat_256Color,
           offset256(vramAll_, 376, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopMeteorRing(int x, int y, int scale256) {
    if (oamTopIdx_ >= 128 || x < -24 || x > 280 || y < -24 || y > 216) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = (scale256 > 256);
        int inv = (256 * 256) / scale256;
        if (inv > 1024) inv = 1024;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int half = dbl ? 32 : 16;
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - half, y - half, 1, 2,
           SpriteSize_32x32, SpriteColorFormat_256Color,
           offset256(vramAll_, 380, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopMeteorBlaze(int x, int y, int scale256) {
    if (oamTopIdx_ >= 128 || x < -32 || x > 288 || y < -32 || y > 224) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = (scale256 > 256);
        int inv = (256 * 256) / scale256;
        if (inv > 1024) inv = 1024;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int half = dbl ? 32 : 16;
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - half, y - half, 1, 2,
           SpriteSize_32x32, SpriteColorFormat_256Color,
           offset256(vramAll_, 384, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawTopBubble(int x, int y, int scale256) {
    if (oamTopIdx_ >= 128 || x < -24 || x > 280 || y < -24 || y > 216) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = true;
        int inv = (256 * 256) / scale256;
        if (inv > 1024) inv = 1024;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int idx = oamTopIdx_++;
    oamSet(&oamMain, idx, x - (dbl ? 16 : 8), y - (dbl ? 16 : 8), 0, 2,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, 363, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
    oamKey_[idx] = 8500; // behind the trapped enemy / bullet
}

void Renderer::drawTopSlashCircle(int x, int y, int scale256, uint8_t pal, bool large32, uint32_t tint24) {
    if (oamTopIdx_ >= 128 || x < -48 || x > 304 || y < -48 || y > 240) return;
    int affine = -1;
    bool dbl = false;
    if (oamRotIdx_ < 32 && scale256 > 0) {
        affine = oamRotIdx_++;
        dbl = true;
        int inv = (256 * 256) / scale256;
        if (inv > 1024) inv = 1024;
        oamRotateScale(&oamMain, affine, 0, inv, inv);
    }
    int half = large32 ? (dbl ? 32 : 16) : (dbl ? 16 : 8);
    int idx = oamTopIdx_++;
    uint8_t usePal = (pal == 0) ? 2 : pal; // pal 2 index 13 is pure white; pal 3=gold, pal 4=purple
    if (tint24) {
        uint8_t ts = (uint8_t)tintSlot(0x1000000u | (tint24 & 0xFFFFFFu));
        if (ts) usePal = ts;
    }
    oamSet(&oamMain, idx, x - half, y - half, 1, usePal,
           large32 ? SpriteSize_32x32 : SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(vramAll_, large32 ? 368 : 364, 256), affine, dbl, false, false, false, false);
    oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
}

void Renderer::drawSubItemIcon(int x, int y, int itemIconIdx) {
    if (oamSubIdx_ >= 128) return;
    oamSet(&oamSub, oamSubIdx_++, x, y, 1, 0,
           SpriteSize_16x16, SpriteColorFormat_256Color,
           offset256(subVramAll_, itemIconIdx, 256), -1, false, false, false, false, false);
}

void Renderer::endFrame() {
    // Entries past this frame's sprites only need hiding if they were visible last frame
    for (int i = oamTopIdx_; i < oamPrevTop_; i++) oamClearSprite(&oamMain, i);
    for (int i = oamSubIdx_; i < oamPrevSub_; i++) oamClearSprite(&oamSub, i);
    oamPrevTop_ = oamTopIdx_;
    oamPrevSub_ = oamSubIdx_;
    flushTints();
    sortOamByDepth();
    oamUpdate(&oamMain);
    oamUpdate(&oamSub);
}

} // namespace Gfx
