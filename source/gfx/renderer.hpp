#pragma once
#include <nds.h>
#include <cstdint>
#include <cstdio>
#include "../data/biomes.hpp"

namespace Gfx {

// Room tile IDs in BG1 (4bpp, palette 15 = biome palette)
enum RoomTile : uint16_t {
    RT_EMPTY = 0,
    RT_FLOOR_DARK = 1,
    RT_FLOOR_LIGHT = 2,
    RT_WALL_DARK = 3,
    RT_WALL_TOP = 4,
    RT_DOOR_OPEN = 5,
    RT_DOOR_LOCKED = 6,
    RT_PILLAR = 7,
    RT_HAZARD = 8,
    RT_SPIKE_IDLE = 9,
    RT_SPIKE_ACTIVE = 10,
    RT_CRATE = 11,
    RT_EXIT_PORTAL = 12,
    RT_SECRET_CRACK = 13,
    RT_GOAL_TILE = 14,
    RT_UI_PANEL = 15,
    RT_UI_SLOT = 16,
    RT_UI_SLOT_SEL = 17,
    RT_MAP_ROOM = 18,
    RT_MAP_CUR = 19,
    RT_MAP_BOSS = 20,
    RT_MAP_MERCHANT = 21,
    RT_MAP_TREASURE = 22,
    RT_MAP_HEAL = 23,
    RT_MAP_PUZZLE = 24,
    RT_MAP_CORRIDOR = 25,
    RT_MAP_UNVISITED = 26,
    RT_MAP_CORR_H = 27,
    RT_MAP_CORR_V = 28,
    // 9-slice box border tiles (normal + selected)
    RT_BOX_N_BASE = 32, // 8 edge/corner tiles: T, B, L, R, TL, TR, BL, BR
    RT_BOX_S_BASE = 40,
    RT_DOOR_OPEN_N = 64,
    RT_DOOR_OPEN_S = 68,
    RT_DOOR_OPEN_W = 72,
    RT_DOOR_OPEN_E = 76,
    RT_DOOR_LOCKED_H = 80,
    RT_DOOR_LOCKED_V = 84,
    // Wall variants (4 hardware tiles each, base index = enum value); *_TALL = another wall tile directly below
    RT_PILLAR_TALL = 88,
    RT_SECRET_CRACK_TALL = 92,
    RT_OBSTACLE = 96,        // puzzle/secret obstacle (pillar with accent centre)
    RT_OBSTACLE_TALL = 100,
    RT_BOSS_GATE = 104,      // sealed Level 7 boss gate in the hallway wall
    RT_BOSS_GATE_TALL = 108,
    RT_FLOOR_DARK_VEIN = 112, // Level 7 void-vein floors
    RT_FLOOR_LIGHT_VEIN = 116,
    RT_ANVIL_DOOR = 120,      // reinforced stone block sealing the doorway of an anvil room (4 hardware tiles)
};

class Renderer {
public:
    void init(); // loads the sprite sheets and splash art from NitroFS
    void setSplashMode(bool enabled);
    const uint16_t* splashPal() const { return splashPal_; }
    // Loads Nyarlathotep's body into RAM on floor 7 (enemy sprites are all in VRAM from boot). Cheap when the floor is unchanged.
    void setFloorSprites(int levelIndex);
    void commitSubUi();
    void hideSprites(); // clears every sprite on both screens (scene changes)
    void applyBiomePalette(const Data::BiomeDef& biome);
    void setBossGateColors(); // call after applyBiomePalette for rooms containing RT_BOSS_GATE tiles
    void setAnvilDoorColors(); // call after applyBiomePalette for rooms containing RT_ANVIL_DOOR tiles

    // Top screen room tilemap (each 16x16 logical tile = 2x2 8x8 hardware tiles). Rooms up to 48x48 tiles are
    // supported: the 512x512 hardware maps are streamed from a logical copy as the camera scrolls.
    void clearRoomMap();
    void setRoomTile(int tx, int ty, RoomTile rt);
    void setCameraScroll(int camX, int camY);

    // Sub screen UI tilemap (32x24 8x8 tiles)
    void clearSubUi();
    void fillSubRect(int tx, int ty, int w, int h, RoomTile rt, uint8_t pal = 15);
    void setSubTile(int tx, int ty, uint16_t tile, uint8_t pal = 15);

    // OAM Sprite pools (reset each frame before drawing)
    void beginFrame();
    int oamFree() const { return 128 - oamTopIdx_; } // unused top-screen OAM entries this frame
    void drawTopSprite16(int x, int y, int atlasIdx, const uint8_t* tiles, uint32_t tilesLen, int frame, bool flipX = false, int prio = 1);
    void drawTopPlayer(int x, int y, int frame, bool flipX, bool hitFlash, bool giant = false);
    void drawTopPlayerSized(int x, int y, int frame, int scale256); // menu preview (no tint / hit flash)
    void setPlayerTint(uint16_t tintRgb15); // 0 = normal, else BGR15 multiplicative/additive tint
    void drawTopEnemy(int x, int y, int spriteIdx, int frame, bool flipX = false, bool hitFlash = false);
    void drawTopBoss(int x, int y, int spriteIdx, int frame, bool flipX);
    void drawTopItem(int x, int y, int itemIconIdx, int16_t angle = 0, bool rotate = false, int scale256 = 256);
    void drawTopProj(int x, int y, int projIdx, int16_t angle = 0, bool rotate = false, uint8_t pal = 0, bool smallScale = false);
    void drawTopEnv(int x, int y, int envIdx);
    void drawTopEnvRot(int x, int y, int envIdx, int16_t angle);
    void drawTopEnvPal(int x, int y, int envIdx, uint8_t pal);   // pal 12..15 = puzzle rune tints (0xff5d8f, 0x66ffd9, 0xffe066, 0xc084fc)
    void drawTopEnvBlend(int x, int y, int envIdx);              // 50% alpha (used shrine/altar 0.45 alpha)
    void drawTopHudIcon(int x, int y, int hudIdx);
    void drawTopWeather(int x, int y, int kind); // 0=rain, 1=acid, 2=wind
    void drawTopTremorCircle(int x, int y, int scale256); // growing purple tremor circle (256=1.0x..397=1.55x)
    void drawTopBlackhole(int x, int y, int scale256);    // void orb blackhole pool
    void drawTopSlimePuddle(int x, int y, bool fromEnemy); // Phaser organic slime splatter
    void drawTopLaserSeg(int x, int y, int16_t angle);     // Haunter's Eye solid beam segment
    void drawTopLaserFlare(int x, int y);                  // Haunter's Eye endpoint flare
    void drawTopBeamLine(int x, int y, int16_t angle, uint32_t glowTint24); // 16px puzzle-beam / lightning strip (white core + blended glow)
    void drawTopMeteor(int x, int y);                      // Meteor Whistle rocky fireball (32x32)
    void drawTopMeteorTrail(int x, int y);                 // Meteor Whistle diagonal fiery trail
    void drawTopMeteorRing(int x, int y, int scale256);    // Meteor Whistle ground warning ring
    void drawTopMeteorBlaze(int x, int y, int scale256);   // Meteor Whistle impact blaze
    void drawTopBubble(int x, int y, int scale256);        // Transparent bubble trap (360=1.4x enemy, 224=0.9x proj)
    void drawTopIceCube(int x, int y, bool boss, bool cracked); // Phaser drawEnemyIceCube (20x20, boss 30x30)
    void drawTopWardRing(int x, int y);                    // Starward status ring (r=13)
    void drawTopSlashCircle(int x, int y, int scale256, uint8_t pal = 0, bool large32 = false, uint32_t tint24 = 0); // Phaser melee slash circle (tint24 = exact circle colour)
    void drawTopReticle(int x, int y);
    // Phaser spawnParticles sprite: particle_star (5x5) / particle_spark (3x3) in an exact 0xRRGGBB colour. Colours come from a
    // 12-entry dynamic palette (ext palette row 2) that is independent of the multiplicative tint slots.
    // scale256 (256 = 1x) and depth (Phaser depth x 1000, 14000 = over actors) are only used by the boss entrances.
    void drawTopParticle(int x, int y, bool star, uint32_t rgb24, bool shrink = false, int scale256 = 256, int depth = 14000);
    // ---- Exact-tint / transform sprite API (renderer_sprites.cpp). All x,y are the sprite CENTRE in screen px. ----
    // Multiplicative tint (0xRRGGBB, Phaser setTint default mode) applied to subsequent drawTopItem/Proj/Env/Player calls
    // whose pal is 0. Up to 5 distinct tints are live at once (ext palette slots 7..11, LRU).
    void setTint(uint32_t rgb24) { tintRgb_ = (rgb24 == 0xFFFFFF) ? 0 : rgb24; }
    void clearTint() { tintRgb_ = 0; }
    void setPlayerTintRgb(uint32_t rgb24) { playerTintRgb_ = rgb24; } // used by drawTopPlayer (0 = none)
    // Enemy/skeleton sprite with Phaser-style scale (256 = 1x, max ~512), tint and white FILL hit flash.
    void drawTopEnemyFx(int x, int y, int spriteIdx, int frame, bool flipX, uint32_t tintRgb24, int scale256, bool hitFlashFill = false);
    // Boss (32x32 8bpp): white FILL flash, multiplicative tint, scale (256 = 1x, up to 512 = 2x / 64px).
    // cropRows (< 32) keeps only the top rows of the sprite, alpha16 (< 16) ordered-dithers it away (the OBJ layer has no per-sprite alpha),
    // scaleY256 (0 = same as scale256) allows a non-uniform scale. Used by the boss entrances; each shape is cached in a scratch frame.
    void drawTopBossFx(int x, int y, int spriteIdx, int frame, bool flipX, bool hitFlashFill = false, uint32_t tintRgb24 = 0, int scale256 = 256,
                       int cropRows = 32, int alpha16 = 16, int scaleY256 = 0);
    // Soft glow (Phaser glow_soft 64px at scale s -> scale256 = 512*s... clamps at ~1.0 of 64px). Blended 50% by default.
    void drawTopGlow(int x, int y, int scale256, uint32_t tintRgb24, bool blended = true);
    // Fully general item/projectile/env-cell draw: rotation (BRAD, 0..32767 clockwise), non-uniform scale (256 = 1x),
    // flipX, Phaser-style origin (0..256 of the 16x16 cell; 128 = centre) so rotated weapon swings pivot like Phaser.
    struct SpriteFx {
        int16_t angle = 0;
        int scaleX = 256, scaleY = 256;
        bool flipX = false, fill = false, blend = false;
        uint32_t tint = 0;
        int originX = 128, originY = 128;
        int depth = -1; // Phaser depth x 1000 (OAM order is sorted by it at endFrame; -1 = per-call default)
    };
    void drawTopItemEx(int x, int y, int itemIconIdx, const SpriteFx& fx);
    void drawTopProjEx(int x, int y, int projIdx, const SpriteFx& fx);
    void drawTopEnvEx(int x, int y, int envIdx, const SpriteFx& fx);
    // Nyarlathotep's baked body (tools/export_nyar_art.mjs): four 32x32 sprites drawn at 2x around the boss centre, 6 animation frames.
    void drawTopNyarBody(int x, int y, int frame, bool hitFlash);
    // Small round sprites for his tentacles and arm: kind 0 = violet-dark halo, 1 = bright violet halo, 2 = orange arm tip, 3 = plain black.
    // scaleX256/scaleY256: 256 = 16 px (scaleY256 0 = same as scaleX256). hitFlash fills them white.
    void drawTopNyarBlob(int x, int y, int kind, int scaleX256, bool hitFlash, int depth = 8900, bool blend = false, int scaleY256 = 0);
    // Dark summoning circle of the first-visit enemy spawn-in: flat 2:1 ellipse (near-black fill, violet rim, smaller inner ring) lying on the
    // floor under the actors. x,y = ellipse centre, radiusQ4 = horizontal radius in 1/16 px.
    void drawTopSpawnCircle(int x, int y, int radiusQ4);
    // Flat-coloured floor ellipse (boss entrances): the 32x32 disc cell in an exact colour (tint slot), radii in 1/16 px (16..512), blend = 50% over the floor.
    void drawTopFloorDisc(int x, int y, int rxQ4, int ryQ4, uint32_t rgb24, bool blend, int depth);
    // Start-room stone slab of floors 2-6 (levelIndex 1..5); x,y = centre of its top face, the front face and steps hang below it, with steps on the sides too
    void drawTopSpawnPlatform(int x, int y, int levelIndex);
    // Floor-themed replacement of the mushroom prop on floors 2-6 (levelIndex 1..5), same size and depth as the mushroom
    void drawTopDeco(int x, int y, int levelIndex);
    // Merchant 0..4 (Mimi, Bram, Odette, Gus, Pip): only the current room's merchant is baked, re-baked when a different one is drawn; envIdx = obj_merchant (depth)
    void drawTopMerchant(int x, int y, int envIdx, int merchantId);
    // Floor-themed healing shrine / event altar (levelIndex 0..6, clamped); dim = used (50% blend)
    void drawTopStone(int x, int y, bool altar, int levelIndex, bool dim);
    // Hazard crust: 1px edge lines of a lava/acid tile (mask bits: 1 top, 2 bottom, 4 left, 8 right = edges NOT shared
    // with another hazard tile). x,y = tile centre.
    void drawTopRim(int x, int y, int edgeMask, bool acid);
    // Sprites with prio 2 are drawn behind the wall layer (used for y-sorting actors against walls like Phaser).
    int wallPrio(int screenX, int screenY, int halfW = 8, int up = 12, int down = 12) const;

    void drawSubItemIcon(int x, int y, int itemIconIdx);
    int topOamUsed() const { return oamTopIdx_; }
    void endFrame();

private:
    int topTextBg_ = 0;
    int topRoomBg_ = 0;
    int topSplashBg_ = 0;
    int subTextBg_ = 0;
    int subUiBg_ = 0;

    uint16_t* topRoomMap_ = nullptr;
    uint16_t* subUiMap_ = nullptr;

    int oamTopIdx_ = 0;
    int oamRotIdx_ = 0;
    int oamSubIdx_ = 0;
    int oamPrevTop_ = 128, oamPrevSub_ = 128; // sprites shown by the previous endFrame() (128 = hide everything once)

    // VRAM sprite bases
    uint16_t* vramAll_ = nullptr;
    uint16_t* vramBosses_ = nullptr;
    uint16_t* subVramAll_ = nullptr;
    uint16_t lastPlayerTint_ = 0;

    // Assets loaded from NitroFS
    uint16_t spritePal_[256] = {};
    uint16_t splashPal_[16] = {};
    uint16_t roomPal_[16] = {};
    int spriteFloor_ = -1;
    uint8_t* nyarBody_ = nullptr;
    void loadSpriteSheets();

    // The sub-screen UI is composed here and copied to VRAM during VBlank (commitSubUi)
    uint16_t subUiShadow_[32 * 24] __attribute__((aligned(32))) = {};
    uint16_t* subUiVram_ = nullptr;

    // Sprite fidelity state (renderer_sprites.cpp)
    uint32_t tintRgb_ = 0;
    uint32_t playerTintRgb_ = 0;
    uint32_t tintKey_[5] = {0, 0, 0, 0, 0};
    uint32_t tintLastUse_[5] = {0, 0, 0, 0, 0};
    bool tintDirty_ = false;
    uint16_t tintPal_[5][256];
    uint32_t frameNo_ = 0;
    int camX_ = 0, camY_ = 0;
    uint32_t bossShapeKey_[2] = {0xFFFFFFFFu, 0xFFFFFFFFu}; // cell, crop rows and dither alpha of the cached scratch frame
    int32_t oamKey_[128];
    int16_t rotAng_[32], rotIx_[32], rotIy_[32];
    uint32_t rotValidMask_ = 0;
    void sortOamByDepth();
    int envDepth(int cell, int screenY) const;
    uint16_t* vramBossShape_ = nullptr;
    uint16_t* vramBig_ = nullptr;
    static constexpr int PART_SLOTS = 12;
    uint16_t* vramPart_ = nullptr;
    uint16_t* vramNyarBody_[2] = {nullptr, nullptr}; // two 4 KB slots; the current animation frame is streamed in on demand
    int nyarBodyFrame_[2] = {-1, -1};
    uint16_t* vramNyarBlob_ = nullptr;
    uint16_t* vramSpawnCircle_ = nullptr;
    int platformLevel_ = -1;
    int decoLevel_ = -1;
    int merchantBaked_ = -1;
    bool merchantPalDirty_ = false;
    int stoneLevel_[2] = { -1, -1 };
    uint32_t stonePal_[10] = {};
    bool stonePalDirty_ = false;
    uint16_t platformPal_[10] = {};
    bool platformPalDirty_ = false;
    bool decoPalDirty_ = false;
    uint32_t partKey_[PART_SLOTS] = {};
    uint32_t partLastUse_[PART_SLOTS] = {};
    bool partDirty_ = false;
    int particleSlot(uint32_t rgb24);
    // Logical room (rooms may exceed the 32x32 hardware map): streamed into the maps around the camera.
    static constexpr int ROOM_MAX = 48;
    uint8_t roomTiles_[ROOM_MAX * ROOM_MAX];
    int winTx0_ = -9999, winTy0_ = -9999;
    bool winDirty_ = true;
    int topWallBg_ = 0;
    uint16_t* topWallMap_ = nullptr;
    void writeHwTile(int tx, int ty);
    void refreshRoomWindow(bool force);
    bool isWallAt(int tx, int ty) const;
    int tintSlot(uint32_t rgb24);
    void flushTints();
    enum Shape { SH16 = 0, SHTALL = 1, SHBIG = 2 };
    void emit(int x, int y, Shape sh, const void* gfx, const SpriteFx& fx, uint8_t pal, int prio);
    const void* cellGfx(int cell, Shape& sh) const;
    void initSpriteVram();

    void buildProceduralRoomTiles(uint16_t* gfx, uint16_t* pal);
    void buildTopRoomTiles(uint16_t* gfx, uint16_t* pal);
};

extern Renderer g_renderer;

// Screen updates are composed off screen and shown during VBlank, so nothing half-drawn or half-loaded is ever visible.
void commitFrame();        // call right after a VBlank
void presentFrame();       // wait for VBlank, then commitFrame(); for drawing a message before a slow call
void blankWhileLoading();  // black screens until the next complete frame, for when something slow loads mid-frame

// Drop-in for libnds oamSet() for the cases used here (1D-mapped 256-colour or bitmap sprites, never hidden): writes the three
// attribute halfwords once. oamSet() updates ~16 bitfields with one read-modify-write each, which dominated the per-sprite cost.
inline void oamSetFast(OamState* oam, int id, int x, int y, int priority, int paletteAlpha, SpriteSize size, SpriteColorFormat format,
                       const void* gfx, int affineIndex, bool sizeDouble, bool hide, bool hflip, bool vflip, bool mosaic) {
    const bool affine = affineIndex >= 0 && affineIndex < 32;
    unsigned a0 = (unsigned)(y & 0xFF) | (SPRITE_SIZE_SHAPE(size) << 14);
    unsigned a1 = (unsigned)(x & 0x1FF) | (SPRITE_SIZE_SIZE(size) << 14);
    if (affine) {
        a0 |= 0x100 | (sizeDouble ? 0x200 : 0);
        a1 |= (unsigned)affineIndex << 9;
    } else {
        if (hide) a0 |= 0x200;
        if (hflip) a1 |= 0x1000;
        if (vflip) a1 |= 0x2000;
    }
    if (mosaic) a0 |= 0x1000;
    a0 |= (format == SpriteColorFormat_Bmp) ? (unsigned)(OBJMODE_BITMAP << 10) : (unsigned)(((int)format & 1) << 13);
    const unsigned gfxIndex = ((uint32_t)gfx & 0xFFFFF) >> oam->gfxOffsetStep;
    SpriteEntry& e = oam->oamMemory[id];
    e.attribute[0] = (uint16_t)a0;
    e.attribute[1] = (uint16_t)a1;
    e.attribute[2] = (uint16_t)(gfxIndex | ((unsigned)priority << 10) | ((unsigned)paletteAlpha << 12));
}

} // namespace Gfx
