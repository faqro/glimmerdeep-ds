// Sprite drawing primitives for the top screen: one generic OAM emitter handling shape (16x16 / 16x32 / 32x32),
// affine transforms, Phaser-style origins, exact multiplicative tints (ext palette slots 7..11) and wall y-sorting.
#include "renderer.hpp"
#include "asset_ids.hpp"
#include "sprites_all.h"
#include "sprites_bosses.h"
#include "nyar_art.hpp"
#include "spawn_platform.hpp"
#include "deco_art.hpp"
#include "themed_stone.hpp"
#include "merchant_art.hpp"
#include "../data/biomes.hpp"
#include <algorithm>
#include <cstdlib>

#define oamSet oamSetFast // renderer.hpp: three attribute stores instead of libnds' per-bitfield read-modify-writes

namespace Gfx {

namespace {
constexpr int TINT_FIRST = 7;
constexpr int TINT_SLOTS = 5;
constexpr uint32_t BOSS_FLASH_OFF = 0x1C000; // 2 white boss frames (2 x 2048 B)
// Nyarlathotep's baked body is 6 frames x 4 quadrants x 1024 B, too big to keep resident: the procedural cells (352..423, 0x16000..0x1A800)
// and the other regions below leave no room. Two 4 KB slots hold the current and previous frame; they alternate by frame parity.
constexpr uint32_t NYAR_SLOT_OFF[2] = { 0x1A800, (uint32_t)Assets::BIG_BASE * 256 }; // free tail of the procedural cells; the 16 atlas BIG cells (dead once recomposed into BIG_OFF)
constexpr uint32_t NYAR_BLOB_OFF = 0x1B800;  // 4 round blobs x 256 B (after slot 0)
constexpr uint32_t SPAWN_CIRCLE_OFF = 0x1BC00; // one 32x32 spawn-in circle cell (1024 B, between the blobs and the boss flash frames)
constexpr int SPAWN_PAL_BASE = 26;           // ext palette row 2, entries 26..28: circle fill 0x05030c, rim 0x8b5cf6, inner ring 0x6c5bb3
constexpr uint32_t BIG_OFF = 0x1D000;        // recomposed 32x32 env sprites (1024 B each)
constexpr uint32_t PART_OFF = 0x1E000;       // particle_spark / particle_star cell copies, one per dynamic colour (2 x 12 x 256 B)
constexpr int PART_PAL_BASE = 32;            // ext palette row 2, entries 32..43: the dynamic particle colours
constexpr uint32_t PLATFORM_OFF = (uint32_t)Assets::BIG_BASE * 256; // start-room slab (2.3 KB) in the dead atlas BIG cells, shared with Nyarlathotep's second body slot (never on the same floor)
constexpr uint32_t DECO_OFF = PLATFORM_OFF + 0x900; // floor decor prop of the current floor: one 16x16 cell after the platform sprites
constexpr uint32_t STONE_OFF = PLATFORM_OFF + 0xA00; // shrine and altar of the current floor: two 16x32 sprites (512 B each) after the decor cell
constexpr uint32_t MERCHANT_OFF = PLATFORM_OFF + 0xE00; // the current room's merchant: one 16x32 sprite (512 B) at the end of the same region
constexpr int MERCHANT_PAL_BASE = 90;         // ext palette row 2, entries 90..96
constexpr int STONE_PAL_BASE = 80;            // ext palette row 2, entries 80..89 (shared by the shrine and the altar of a floor)
constexpr int DECO_PAL_BASE = 54;             // ext palette row 2, entries 54..59
constexpr int PLATFORM_PAL_BASE = 44;       // ext palette row 2, entries 44..53
constexpr int RIM_CELL_BASE = 388;           // 15 procedural hazard-rim cells (edge masks 1..15), see Renderer::init

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Nyarlathotep art: pixel value v (1..PAL_COUNT) -> ext palette row 2 entry PAL_BASE + v - 1; VRAM only accepts 16-bit writes
void loadNyar(uint16_t* dst, const uint8_t* src, int n) {
    constexpr int base = NyarArt::PAL_BASE - 1;
    for (int i = 0; i < n; i += 2) {
        const unsigned lo = src[i] ? (unsigned)(src[i] + base) : 0u;
        const unsigned hi = src[i + 1] ? (unsigned)(src[i + 1] + base) : 0u;
        dst[i >> 1] = (uint16_t)(lo | (hi << 8));
    }
}
} // namespace

void Renderer::initSpriteVram() {
    vramBossFlash_ = (uint16_t*)((uint8_t*)SPRITE_GFX + BOSS_FLASH_OFF);
    vramBig_ = (uint16_t*)((uint8_t*)SPRITE_GFX + BIG_OFF);
    bossFlashKey_[0] = bossFlashKey_[1] = -1;
    // 32x32 OAM sprites read 4 tiles per row; the atlas stores four 16x16 cells (TL, TR, BL, BR) per big sprite.
    for (int i = 0; i < Assets::BIG_COUNT; i++) {
        const uint16_t* q[4];
        for (int k = 0; k < 4; k++) q[k] = vramAll_ + (Assets::BIG_BASE + i * 4 + k) * 128;
        uint16_t* dst = vramBig_ + i * 512;
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                const uint16_t* src = q[(r >> 1) * 2 + (c >> 1)] + ((r & 1) * 2 + (c & 1)) * 32;
                uint16_t* d = dst + (r * 4 + c) * 32;
                for (int w = 0; w < 32; w++) d[w] = src[w];
            }
        }
    }
    for (int i = 0; i < TINT_SLOTS; i++) { tintKey_[i] = 0; tintLastUse_[i] = 0; }
    tintDirty_ = false;

    // Particle cells: the atlas star/spark art re-indexed to palette entry 32+slot of ext palette row 2
    vramPart_ = (uint16_t*)((uint8_t*)SPRITE_GFX + PART_OFF);
    const int srcCell[2] = { Assets::findProjSprite("particle_spark"), Assets::findProjSprite("particle_star") };
    for (int shape = 0; shape < 2; shape++) {
        const uint16_t* src = vramAll_ + srcCell[shape] * 128;
        for (int s = 0; s < PART_SLOTS; s++) {
            uint16_t* dst = vramPart_ + (shape * PART_SLOTS + s) * 128;
            const unsigned idx = (unsigned)(PART_PAL_BASE + s);
            for (int w = 0; w < 128; w++) {
                const unsigned v = src[w];
                dst[w] = (uint16_t)(((v & 0x00FF) ? idx : 0) | ((v & 0xFF00) ? (idx << 8) : 0));
            }
        }
    }
    for (int i = 0; i < PART_SLOTS; i++) { partKey_[i] = 0; partLastUse_[i] = 0; }
    partDirty_ = false;

    // Nyarlathotep's baked art: pixel value v (1..PAL_COUNT) -> ext palette row 2 entry PAL_BASE + v - 1 (written in Renderer::init). VRAM only
    // accepts 16-bit writes, so two pixels are packed per store.
    for (int i = 0; i < 2; i++) {
        vramNyarBody_[i] = (uint16_t*)((uint8_t*)SPRITE_GFX + NYAR_SLOT_OFF[i]);
        nyarBodyFrame_[i] = -1;
    }
    vramNyarBlob_ = (uint16_t*)((uint8_t*)SPRITE_GFX + NYAR_BLOB_OFF);
    loadNyar(vramNyarBlob_, NyarArt::BLOB, (int)sizeof(NyarArt::BLOB));

    // Spawn-in summoning circle: 32x32 disc (outer r 14..16 = rim, inside = fill) with an inner ring at ~60% radius (r 8.5..10.5). Squared
    // distances are measured in half pixels from the cell centre; pixel value v -> ext palette row 2 entry SPAWN_PAL_BASE + v - 1.
    vramSpawnCircle_ = (uint16_t*)((uint8_t*)SPRITE_GFX + SPAWN_CIRCLE_OFF);
    for (int i = 0; i < 512; i++) {
        uint16_t pair = 0;
        for (int k = 0; k < 2; k++) {
            const int o = i * 2 + k;
            const int px = (((o >> 6) & 3) << 3) + (o & 7);
            const int py = ((o >> 8) << 3) + ((o >> 3) & 7);
            const int dx = 2 * px - 31, dy = 2 * py - 31;
            const int d2 = dx * dx + dy * dy;
            unsigned v = 0;
            if (d2 <= 32 * 32) {
                v = d2 > 28 * 28 ? 2u : ((d2 >= 17 * 17 && d2 <= 21 * 21) ? 3u : 1u);
            }
            if (v) v += (unsigned)SPAWN_PAL_BASE - 1u;
            pair = (uint16_t)(pair | (v << (8 * k)));
        }
        vramSpawnCircle_[i] = pair;
    }
    // Hazard crust rim cells: 1px edge lines drawn in the palette's pure white so the tint cache can colour them
    int white = 1;
    for (int i = 1; i < 256; i++) {
        if ((sprites_allPal[i] & 0x7FFF) == 0x7FFF) { white = i; break; }
    }
    for (int mask = 1; mask < 16; mask++) {
        uint16_t* cell = vramAll_ + (RIM_CELL_BASE + mask - 1) * 128;
        for (int i = 0; i < 128; i++) cell[i] = 0;
        auto put = [&](int px, int py) {
            int off = ((py >> 3) * 2 + (px >> 3)) * 32 + (py & 7) * 4 + ((px & 7) >> 1);
            cell[off] = (uint16_t)(cell[off] | ((px & 1) ? (white << 8) : white));
        };
        for (int k = 0; k < 16; k++) {
            if (mask & 1) put(k, 0);
            if (mask & 2) put(k, 15);
            if (mask & 4) put(0, k);
            if (mask & 8) put(15, k);
        }
    }
}

ITCM_CODE const void* Renderer::cellGfx(int cell, Shape& sh) const {
    sh = SH16;
    if (cell < Assets::ENEMY_BASE) {
        sh = SHTALL;
        return vramAll_ + cell * 128;
    }
    if (cell >= Assets::TALL_BASE && cell < Assets::TALL_BASE + Assets::TALL_COUNT * 2) {
        sh = SHTALL;
    } else if (cell >= Assets::BIG_BASE && cell < Assets::BIG_BASE + Assets::BIG_COUNT * 4) {
        sh = SHBIG;
        return vramBig_ + ((cell - Assets::BIG_BASE) >> 2) * 512;
    }
    return vramAll_ + cell * 128;
}

ITCM_CODE int Renderer::tintSlot(uint32_t rgb24) {
    if (rgb24 == 0 || rgb24 == 0xFFFFFF) return 0;
    for (int i = 0; i < TINT_SLOTS; i++) {
        if (tintKey_[i] == rgb24) {
            tintLastUse_[i] = frameNo_;
            return TINT_FIRST + i;
        }
    }
    int best = 0;
    for (int i = 1; i < TINT_SLOTS; i++) {
        if (tintLastUse_[i] < tintLastUse_[best]) best = i;
    }
    if (tintLastUse_[best] == frameNo_) return 0; // all slots already used this frame: draw untinted
    uint32_t tr = (rgb24 >> 16) & 255, tg = (rgb24 >> 8) & 255, tb = rgb24 & 255;
    tintPal_[best][0] = 0;
    if (rgb24 & 0x2000000u) {
        // Soft-glow rings: the colour is the *added* light (Phaser ADD blend); because the OBJ is blended 50% over what is
        // behind, each ring becomes (assumed floor colour + 2 * light * profile) so the net result is floor + light.
        static constexpr int kProfile[3] = { 40, 110, 180 };
        static constexpr int kBg[3] = { 4, 4, 8 };
        const uint32_t ch[3] = { tr, tg, tb };
        for (int k = 0; k < 3; k++) {
            uint32_t v[3];
            for (int c = 0; c < 3; c++) v[c] = std::min<uint32_t>(31u, kBg[c] + (2u * ch[c] * kProfile[k]) / (255u * 8u));
            tintPal_[best][1 + k] = (uint16_t)RGB15(v[0], v[1], v[2]);
        }
        for (int i = 4; i < 256; i++) tintPal_[best][i] = 0;
    } else {
        for (int i = 1; i < 256; i++) {
            uint16_t c = sprites_allPal[i];
            uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
            tintPal_[best][i] = (uint16_t)RGB15((r * tr + 127) / 255, (g * tg + 127) / 255, (b * tb + 127) / 255);
        }
    }
    // Bit 24 requests a flat colour in palette entry 13 (the white core index of the procedural slash circles)
    if (rgb24 & 0x1000000u) tintPal_[best][13] = (uint16_t)RGB15((tr * 31 + 127) / 255, (tg * 31 + 127) / 255, (tb * 31 + 127) / 255);
    tintKey_[best] = rgb24;
    tintLastUse_[best] = frameNo_;
    tintDirty_ = true;
    return TINT_FIRST + best;
}

void Renderer::flushTints() {
    if (!tintDirty_ && !partDirty_ && !platformPalDirty_ && !decoPalDirty_ && !stonePalDirty_ && !merchantPalDirty_) return;
    tintDirty_ = false;
    partDirty_ = false;
    platformPalDirty_ = false;
    decoPalDirty_ = false;
    stonePalDirty_ = false;
    merchantPalDirty_ = false;
    vramSetBankF(VRAM_F_LCD);
    for (int i = 0; i < TINT_SLOTS; i++) {
        if (tintKey_[i] == 0) continue;
        uint16_t* dst = VRAM_F_EXT_SPR_PALETTE[TINT_FIRST + i];
        for (int k = 0; k < 256; k++) dst[k] = tintPal_[i][k];
    }
    for (int i = 0; i < PART_SLOTS; i++) {
        if (partKey_[i] == 0) continue;
        const uint32_t c = partKey_[i];
        VRAM_F_EXT_SPR_PALETTE[2][PART_PAL_BASE + i] =
            (uint16_t)RGB15((((c >> 16) & 255) * 31 + 127) / 255, (((c >> 8) & 255) * 31 + 127) / 255, ((c & 255) * 31 + 127) / 255);
    }
    for (int i = 0; i < SPAWN_PLATFORM_COLORS; i++) VRAM_F_EXT_SPR_PALETTE[2][PLATFORM_PAL_BASE + i] = platformPal_[i];
    if (decoLevel_ > 0) {
        const DecoArt& a = DECO_ART[decoLevel_ - 1];
        for (int i = 0; i < DECO_MAX_COLORS; i++) {
            const uint32_t c = a.colors[i];
            VRAM_F_EXT_SPR_PALETTE[2][DECO_PAL_BASE + i] =
                (uint16_t)RGB15((((c >> 16) & 255) * 31 + 127) / 255, (((c >> 8) & 255) * 31 + 127) / 255, ((c & 255) * 31 + 127) / 255);
        }
    }
    if (stoneLevel_[0] >= 0 || stoneLevel_[1] >= 0) {
        for (int i = 0; i < STONE_COLORS; i++) {
            const uint32_t c = stonePal_[i];
            VRAM_F_EXT_SPR_PALETTE[2][STONE_PAL_BASE + i] =
                (uint16_t)RGB15((((c >> 16) & 255) * 31 + 127) / 255, (((c >> 8) & 255) * 31 + 127) / 255, ((c & 255) * 31 + 127) / 255);
        }
    }
    if (merchantBaked_ >= 0) {
        for (int i = 0; i < MERCHANT_COLORS; i++) {
            const uint32_t c = MERCHANT_ART[merchantBaked_].colors[i];
            VRAM_F_EXT_SPR_PALETTE[2][MERCHANT_PAL_BASE + i] =
                (uint16_t)RGB15((((c >> 16) & 255) * 31 + 127) / 255, (((c >> 8) & 255) * 31 + 127) / 255, ((c & 255) * 31 + 127) / 255);
        }
    }
    vramSetBankF(VRAM_F_SPRITE_EXT_PALETTE);
}

ITCM_CODE int Renderer::particleSlot(uint32_t rgb24) {
    const uint32_t key = rgb24 | 0x1000000u;
    for (int i = 0; i < PART_SLOTS; i++) {
        if (partKey_[i] == key) { partLastUse_[i] = frameNo_; return i; }
    }
    int best = 0;
    for (int i = 1; i < PART_SLOTS; i++) {
        if (partLastUse_[i] < partLastUse_[best]) best = i;
    }
    if (partLastUse_[best] == frameNo_) {
        // Every slot is already in use this frame: borrow the closest colour instead of recolouring queued sprites
        int bestD = 0x7FFFFFFF;
        for (int i = 0; i < PART_SLOTS; i++) {
            const int dr = (int)((partKey_[i] >> 16) & 255) - (int)((rgb24 >> 16) & 255);
            const int dg = (int)((partKey_[i] >> 8) & 255) - (int)((rgb24 >> 8) & 255);
            const int db = (int)(partKey_[i] & 255) - (int)(rgb24 & 255);
            const int d = dr * dr + dg * dg + db * db;
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }
    partKey_[best] = key;
    partLastUse_[best] = frameNo_;
    partDirty_ = true;
    return best;
}

ITCM_CODE void Renderer::drawTopParticle(int x, int y, bool star, uint32_t rgb24, bool shrink, int scale256, int depth) {
    if (oamTopIdx_ >= 128) return;
    SpriteFx fx;
    fx.depth = depth; // Phaser depth 14 by default
    if (shrink) fx.scaleX = fx.scaleY = 166;
    else if (scale256 != 256) fx.scaleX = fx.scaleY = scale256;
    const int s = particleSlot(rgb24);
    emit(x, y, SH16, vramPart_ + ((star ? PART_SLOTS : 0) + s) * 128, fx, 2, 1);
}

bool Renderer::isWallAt(int tx, int ty) const {
    if (tx < 0 || ty < 0 || tx >= ROOM_MAX || ty >= ROOM_MAX) return false;
    uint8_t t = roomTiles_[ty * ROOM_MAX + tx];
    return t == RT_WALL_DARK || t == RT_WALL_TOP || t == RT_PILLAR || t == RT_SECRET_CRACK || t == RT_PILLAR_TALL ||
           t == RT_SECRET_CRACK_TALL || t == RT_OBSTACLE || t == RT_OBSTACLE_TALL || t == RT_BOSS_GATE || t == RT_BOSS_GATE_TALL ||
           t == RT_ANVIL_DOOR || t == RT_DOOR_LOCKED_H || t == RT_DOOR_LOCKED_V;
}

// Phaser draws wall rows at depth 6 + (ty*16+12)/1000 and the player at 6 + (y+6)/1000: an actor whose y is above
// (ty*16+6) of an overlapping wall tile walks behind that wall.
int Renderer::wallPrio(int screenX, int screenY, int halfW, int up, int down) const {
    int wx = screenX + camX_, wy = screenY + camY_;
    int tx0 = (wx - halfW) >> 4, tx1 = (wx + halfW - 1) >> 4;
    int ty0 = (wy - up) >> 4, ty1 = (wy + down - 1) >> 4;
    for (int ty = ty0; ty <= ty1; ty++) {
        if (wy >= ty * 16 + 6) continue;
        for (int tx = tx0; tx <= tx1; tx++) {
            if (isWallAt(tx, ty)) return 2;
        }
    }
    return 1;
}

ITCM_CODE void Renderer::emit(int x, int y, Shape sh, const void* gfx, const SpriteFx& fx, uint8_t pal, int prio) {
    if (oamTopIdx_ >= 128) return;
    // The player drops to hardware priority 2 to walk behind wall tiles; hardware priority beats OAM order, so floor-level
    // sprites (spikes, lava, plates: depth < 6000) must share that priority or they would draw over the player.
    if (prio == 1 && fx.depth >= 0 && fx.depth < 6000) prio = 2;
    const int bw = (sh == SHBIG) ? 32 : 16;
    const int bh = (sh == SH16) ? 16 : 32;
    int cx = x, cy = y;
    if (fx.originX != 128 || fx.originY != 128) {
        // Phaser positions the sprite by its origin point; shift to the sprite centre (rotated by the sprite angle)
        int ox = ((128 - fx.originX) * fx.scaleX * bw) >> 16;
        int oy = ((128 - fx.originY) * fx.scaleY * bh) >> 16;
        int c = cosLerp(fx.angle), s = sinLerp(fx.angle);
        cx += (ox * c - oy * s) >> 12;
        cy += (ox * s + oy * c) >> 12;
    }
    const bool affine = fx.angle != 0 || fx.scaleX != 256 || fx.scaleY != 256;
    const int reach = affine ? bw * 2 : bw;
    if (cx < -reach || cx > 256 + reach || cy < -reach || cy > 192 + reach) return;

    SpriteSize size = (sh == SHBIG) ? SpriteSize_32x32 : (sh == SHTALL ? SpriteSize_16x32 : SpriteSize_16x16);
    int idx = oamTopIdx_;
    int id = -1;
    int invx = 0, invy = 0;
    if (affine) {
        int sx = std::abs(fx.scaleX), sy = std::abs(fx.scaleY);
        invx = clampi(sx > 0 ? div32(256 * 256, sx) : 4096, 128, 4096);
        invy = clampi(sy > 0 ? div32(256 * 256, sy) : 4096, 128, 4096);
        if (fx.flipX != (fx.scaleX < 0)) invx = -invx;
        // identical transforms share one of the 32 hardware matrices
        for (int m = 0; m < oamRotIdx_ && m < 32; m++) {
            if ((rotValidMask_ >> m) & 1 && rotAng_[m] == (int16_t)-fx.angle && rotIx_[m] == invx && rotIy_[m] == invy) { id = m; break; }
        }
        if (id < 0 && oamRotIdx_ < 32) {
            id = oamRotIdx_++;
            oamRotateScale(&oamMain, id, -fx.angle, invx, invy);
            rotAng_[id] = (int16_t)-fx.angle;
            rotIx_[id] = (int16_t)invx;
            rotIy_[id] = (int16_t)invy;
            rotValidMask_ |= (1u << id);
        }
    }
    if (id >= 0) {
        oamSet(&oamMain, idx, cx - bw, cy - bh, prio, pal, size, SpriteColorFormat_256Color, gfx, id, true, false, false, false, false);
    } else {
        oamSet(&oamMain, idx, cx - bw / 2, cy - bh / 2, prio, pal, size, SpriteColorFormat_256Color, gfx, -1, false, false, fx.flipX, false, false);
    }
    if (fx.blend) oamMain.oamMemory[idx].blendMode = OBJMODE_BLENDED;
    oamKey_[idx] = fx.depth >= 0 ? fx.depth : 4000;
    oamTopIdx_++;
}

ITCM_CODE int Renderer::envDepth(int cell, int screenY) const {
    static int sSpike[3], sLava[6], sPlate[5], sProp[2], sPuzzle[6], sShield, sCrate, sPush, sPillar[2], sInit = 0;
    if (!sInit) {
        sInit = 1;
        const char* spikes[3] = {"obj_spike_idle", "obj_spike_mid", "obj_spike_active"};
        const char* lava[6] = {"tile_lava_0", "tile_lava_1", "tile_lava_2", "tile_acid_0", "tile_acid_1", "tile_acid_2"};
        const char* plates[5] = {"obj_plate", "obj_plate_lit", "obj_block_goal", "obj_block_goal_lit", "obj_reset_rune"};
        const char* props[2] = {"prop_lantern", "prop_mushroom"};
        const char* puz[6] = {"obj_emitter", "obj_beam_target", "obj_beam_target_lit", "obj_mirror_slash", "obj_mirror_backslash", "obj_portal"};
        for (int i = 0; i < 3; i++) sSpike[i] = Assets::findEnvSprite(spikes[i]);
        for (int i = 0; i < 6; i++) sLava[i] = Assets::findEnvSprite(lava[i]);
        for (int i = 0; i < 5; i++) sPlate[i] = Assets::findEnvSprite(plates[i]);
        for (int i = 0; i < 2; i++) sProp[i] = Assets::findEnvSprite(props[i]);
        for (int i = 0; i < 6; i++) sPuzzle[i] = Assets::findEnvSprite(puz[i]);
        sShield = Assets::findEnvSprite("obj_crystal_shield");
        sCrate = Assets::findEnvSprite("obj_crate");
        sPush = Assets::findEnvSprite("obj_push_block");
        sPillar[0] = Assets::findEnvSprite("prop_pillar");
        sPillar[1] = Assets::findEnvSprite("prop_pillar_broken");
    }
    for (int i = 0; i < 3; i++) if (cell == sSpike[i]) return 2000;
    for (int i = 0; i < 6; i++) if (cell == sLava[i]) return 2000;
    for (int i = 0; i < 5; i++) if (cell == sPlate[i]) return 3000;
    for (int i = 0; i < 2; i++) if (cell == sProp[i]) return 4000;
    for (int i = 0; i < 6; i++) if (cell == sPuzzle[i]) return 5000;
    if (cell == sShield) return 10000;
    // y-sorted against the player (Phaser: 6 + (y + 4) / 1000)
    if (cell == sCrate || cell == sPush || cell == sPillar[0] || cell == sPillar[1]) return 6000 + screenY + camY_ + 4;
    return 6000; // chests, NPCs, shrine, altar
}

ITCM_CODE void Renderer::sortOamByDepth() {
    // Highest depth first (lower OAM index = in front), equal depths keep their emit order. Entries are ordered through
    // packed (inverted depth, index) words and only attributes 0..2 are moved: the 4th halfword of every entry holds the
    // affine matrices.
    const int n = oamTopIdx_;
    if (n < 2) return;
    uint32_t order[128];
    bool sorted = true;
    for (int i = 0; i < n; i++) {
        const int32_t k = oamKey_[i] < 0 ? 0 : (oamKey_[i] > 0x7FFFFF ? 0x7FFFFF : oamKey_[i]);
        order[i] = ((uint32_t)(0x7FFFFF - k) << 8) | (uint32_t)i;
        if (i > 0 && order[i] < order[i - 1]) sorted = false;
    }
    if (sorted) return;
    std::sort(order, order + n);
    uint16_t attr[128][3];
    for (int i = 0; i < n; i++) {
        attr[i][0] = oamMain.oamMemory[i].attribute[0];
        attr[i][1] = oamMain.oamMemory[i].attribute[1];
        attr[i][2] = oamMain.oamMemory[i].attribute[2];
    }
    for (int i = 0; i < n; i++) {
        const uint16_t* a = attr[order[i] & 0xFF];
        oamMain.oamMemory[i].attribute[0] = a[0];
        oamMain.oamMemory[i].attribute[1] = a[1];
        oamMain.oamMemory[i].attribute[2] = a[2];
    }
}

ITCM_CODE void Renderer::drawTopItemEx(int x, int y, int itemIconIdx, const SpriteFx& fxIn) {
    SpriteFx fx = fxIn;
    // weapon swings/effects are depth 12, dropped loot depth 6
    if (fx.depth < 0) fx.depth = (fx.angle != 0 || fx.scaleX != 256 || fx.scaleY != 256) ? 12000 : 6000;
    Shape sh;
    const void* g = cellGfx(itemIconIdx, sh);
    emit(x, y, sh, g, fx, fx.fill ? 1 : (uint8_t)tintSlot(fx.tint ? fx.tint : tintRgb_), 1);
}

ITCM_CODE void Renderer::drawTopProjEx(int x, int y, int projIdx, const SpriteFx& fxIn) {
    SpriteFx fx = fxIn;
    if (fx.depth < 0) fx.depth = 11000;
    Shape sh;
    const void* g = cellGfx(Assets::PROJ_BASE + projIdx, sh);
    emit(x, y, sh, g, fx, fx.fill ? 1 : (uint8_t)tintSlot(fx.tint ? fx.tint : tintRgb_), 1);
}

ITCM_CODE void Renderer::drawTopEnvEx(int x, int y, int envIdx, const SpriteFx& fxIn) {
    SpriteFx fx = fxIn;
    if (fx.depth < 0) fx.depth = envDepth(envIdx, y);
    Shape sh;
    const void* g = cellGfx(envIdx, sh);
    emit(x, y, sh, g, fx, fx.fill ? 1 : (uint8_t)tintSlot(fx.tint ? fx.tint : tintRgb_), 1);
}

void Renderer::drawTopPlayer(int x, int y, int frame, bool flipX, bool hitFlash, bool giant) {
    SpriteFx fx;
    fx.flipX = flipX;
    fx.depth = 6000 + y + camY_ + 6;
    if (giant) fx.scaleX = fx.scaleY = 474; // Phaser setScale(1.85)
    uint8_t pal = hitFlash ? 1 : (uint8_t)tintSlot(playerTintRgb_);
    int f = frame % 6;
    emit(x, y, SHTALL, vramAll_ + (Assets::PLAYER_BASE + f * 2) * 128, fx, pal, wallPrio(x, y));
}

void Renderer::drawTopPlayerSized(int x, int y, int frame, int scale256) {
    SpriteFx fx;
    fx.scaleX = fx.scaleY = scale256;
    fx.depth = 6000;
    emit(x, y, SHTALL, vramAll_ + (Assets::PLAYER_BASE + (frame % 6) * 2) * 128, fx, 0, 1);
}

void Renderer::setPlayerTint(uint16_t tintRgb15) {
    lastPlayerTint_ = tintRgb15;
    if (tintRgb15 == 0) { playerTintRgb_ = 0; return; }
    playerTintRgb_ = ((uint32_t)(tintRgb15 & 31) << 19) | ((uint32_t)((tintRgb15 >> 5) & 31) << 11) | ((uint32_t)((tintRgb15 >> 10) & 31) << 3);
}

void Renderer::drawTopEnemy(int x, int y, int spriteIdx, int frame, bool flipX, bool hitFlash) {
    drawTopEnemyFx(x, y, spriteIdx, frame, flipX, tintRgb_, 256, hitFlash);
}

ITCM_CODE void Renderer::drawTopEnemyFx(int x, int y, int spriteIdx, int frame, bool flipX, uint32_t tintRgb24, int scale256, bool hitFlashFill) {
    SpriteFx fx;
    fx.flipX = flipX;
    fx.scaleX = fx.scaleY = scale256;
    fx.depth = 9000;
    uint8_t pal = hitFlashFill ? 1 : (uint8_t)tintSlot(tintRgb24);
    emit(x, y, SH16, vramAll_ + (spriteIdx + (frame & 1)) * 128, fx, pal, 1);
}

void Renderer::drawTopBoss(int x, int y, int spriteIdx, int frame, bool flipX) {
    drawTopBossFx(x, y, spriteIdx, frame, flipX, false);
}

void Renderer::drawTopBossFx(int x, int y, int spriteIdx, int frame, bool flipX, bool hitFlashFill, uint32_t tintRgb24, int scale256,
                             int cropRows, int alpha16, int scaleY256) {
    if (oamTopIdx_ >= 128 || cropRows <= 0 || alpha16 <= 0) return;
    if (tintRgb24 == 0xFFFFFF) tintRgb24 = 0;
    cropRows = std::min(cropRows, 32);
    alpha16 = std::min(alpha16, 16);
    const bool shaped = cropRows < 32 || alpha16 < 16;
    int cell = spriteIdx + (frame & 1);
    uint16_t* gfx = vramBosses_ + cell * 1024;
    if (hitFlashFill || tintRgb24 || shaped) {
        // Bitmap sprites have no palette: build the white/tinted/cropped/dithered 15-bit copy in a 2-frame scratch area
        static constexpr uint8_t kBayer4[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
        int slot = frame & 1;
        uint32_t key = (uint32_t)cell | (hitFlashFill ? 0x80000000u : (tintRgb24 << 5));
        const uint32_t shape = (uint32_t)cropRows | ((uint32_t)alpha16 << 6);
        if (bossFlashKey_[slot] != key || bossFlashShape_[slot] != shape) {
            uint16_t* dst = vramBossFlash_ + slot * 1024;
            uint32_t tr = (tintRgb24 >> 16) & 255, tg = (tintRgb24 >> 8) & 255, tb = tintRgb24 & 255;
            for (int i = 0; i < 1024; i++) {
                uint16_t c = gfx[i];
                const int row = i >> 5; // one halfword per pixel, 32 per row
                if (!(c & 0x8000) || row >= cropRows || (alpha16 < 16 && kBayer4[((row & 3) << 2) | (i & 3)] >= alpha16)) { dst[i] = 0; continue; }
                if (hitFlashFill) { dst[i] = 0xFFFF; continue; }
                if (!tintRgb24) { dst[i] = c; continue; }
                dst[i] = (uint16_t)(0x8000 | (((c & 31) * tr + 127) / 255) | ((((c >> 5) & 31) * tg + 127) / 255 << 5) | ((((c >> 10) & 31) * tb + 127) / 255 << 10));
            }
            bossFlashKey_[slot] = key;
            bossFlashShape_[slot] = shape;
        }
        gfx = vramBossFlash_ + slot * 1024;
    }
    const int scaleY = scaleY256 ? scaleY256 : scale256;
    const bool affine = scale256 != 256 || scaleY != 256;
    const int reach = affine ? 64 : 32;
    if (x < -reach || x > 256 + reach || y < -reach || y > 192 + reach) return;
    int idx = oamTopIdx_;
    if (affine && oamRotIdx_ < 32) {
        int id = oamRotIdx_++;
        int invX = clampi((256 * 256) / std::max(scale256, 1), 128, 4096);
        int invY = clampi((256 * 256) / std::max(scaleY, 1), 128, 4096);
        oamRotateScale(&oamMain, id, 0, flipX ? -invX : invX, invY);
        oamSet(&oamMain, idx, x - 32, y - 32, 1, 15, SpriteSize_32x32, SpriteColorFormat_Bmp, gfx, id, true, false, false, false, false);
    } else {
        oamSet(&oamMain, idx, x - 16, y - 16, 1, 15, SpriteSize_32x32, SpriteColorFormat_Bmp, gfx, -1, false, false, flipX, false, false);
    }
    oamKey_[idx] = 9000;
    oamTopIdx_++;
}

void Renderer::drawTopNyarBody(int x, int y, int frame, bool hitFlash) {
    if (oamTopIdx_ > 124) return;
    // Each frame is 4 quadrants of 1024 B (512 halfwords); a quadrant covers 64x64 world px at 2x, centred 32 px from the boss centre
    const int f = frame % NyarArt::FRAMES;
    const int slot = f & 1;
    if (nyarBodyFrame_[slot] != f) {
        loadNyar(vramNyarBody_[slot], NyarArt::BODY + f * 4096, 4096);
        if (slot == 1) merchantBaked_ = -1;
        nyarBodyFrame_[slot] = f;
    }
    const uint16_t* base = vramNyarBody_[slot];
    SpriteFx fx;
    fx.scaleX = fx.scaleY = 512;
    fx.depth = 9000;
    const uint8_t pal = hitFlash ? 1 : 2;
    for (int q = 0; q < 4; q++) {
        emit(x + ((q & 1) ? 32 : -32), y + ((q & 2) ? 32 : -32), SHBIG, base + q * 512, fx, pal, 1);
    }
}

void Renderer::drawTopNyarBlob(int x, int y, int kind, int scaleX256, bool hitFlash, int depth, bool blend, int scaleY256) {
    SpriteFx fx;
    fx.scaleX = scaleX256;
    fx.scaleY = scaleY256 ? scaleY256 : scaleX256;
    fx.depth = depth;
    fx.blend = blend;
    emit(x, y, SH16, vramNyarBlob_ + (kind & 3) * 128, fx, hitFlash ? 1 : 2, 1);
}

void Renderer::drawTopSpawnCircle(int x, int y, int radiusQ4) {
    if (radiusQ4 < 16) return;
    SpriteFx fx;
    fx.scaleX = radiusQ4; // 32 px cell: radius R px = diameter 2R = 32 * (R * 16) / 256
    fx.scaleY = radiusQ4 / 2;
    fx.depth = 5500; // floor level: under every actor, over plates / spikes / lava
    emit(x, y, SHBIG, vramSpawnCircle_, fx, 2, 1);
}

void Renderer::drawTopFloorDisc(int x, int y, int rxQ4, int ryQ4, uint32_t rgb24, bool blend, int depth) {
    if (rxQ4 < 16 || ryQ4 < 8) return;
    SpriteFx fx;
    fx.scaleX = std::min(rxQ4, 512); // same convention as drawTopSpawnCircle
    fx.scaleY = std::min(ryQ4, 512);
    fx.blend = blend;
    fx.depth = depth;
    // Cell 368 is the 32x32 flat disc (palette entry 13); the 0x1000000 tint flag makes entry 13 the exact colour
    const int pal = tintSlot(0x1000000u | (rgb24 & 0xFFFFFFu));
    if (!pal) return;
    emit(x, y, SHBIG, vramAll_ + 368 * 128, fx, (uint8_t)pal, 1);
}

void Renderer::drawTopGlow(int x, int y, int scale256, uint32_t tintRgb24, bool blended) {
    SpriteFx fx;
    fx.scaleX = fx.scaleY = clampi(scale256, 32, 512);
    fx.blend = blended;
    fx.depth = 15000;
    emit(x, y, SHBIG, vramBig_ + ((Assets::GLOW_SOFT - Assets::BIG_BASE) >> 2) * 512, fx, (uint8_t)tintSlot(tintRgb24), 1);
}

void Renderer::drawTopItem(int x, int y, int itemIconIdx, int16_t angle, bool rotate, int scale256) {
    SpriteFx fx;
    fx.angle = rotate ? angle : 0;
    fx.scaleX = fx.scaleY = scale256;
    drawTopItemEx(x, y, itemIconIdx, fx);
}

ITCM_CODE void Renderer::drawTopProj(int x, int y, int projIdx, int16_t angle, bool rotate, uint8_t pal, bool smallScale) {
    SpriteFx fx;
    fx.angle = rotate ? angle : 0;
    fx.depth = 11000;
    if (smallScale) fx.scaleX = fx.scaleY = 166; // Phaser setScale(0.65)
    Shape sh;
    const void* g = cellGfx(Assets::PROJ_BASE + projIdx, sh);
    emit(x, y, sh, g, fx, pal ? pal : (uint8_t)tintSlot(tintRgb_), 1);
}

void Renderer::drawTopEnv(int x, int y, int envIdx) {
    drawTopEnvEx(x, y, envIdx, SpriteFx());
}

void Renderer::drawTopEnvRot(int x, int y, int envIdx, int16_t angle) {
    SpriteFx fx;
    fx.angle = angle;
    drawTopEnvEx(x, y, envIdx, fx);
}

void Renderer::drawTopEnvPal(int x, int y, int envIdx, uint8_t pal) {
    Shape sh;
    const void* g = cellGfx(envIdx, sh);
    SpriteFx fx;
    fx.depth = envDepth(envIdx, y);
    emit(x, y, sh, g, fx, pal, 1);
}

void Renderer::drawTopEnvBlend(int x, int y, int envIdx) {
    SpriteFx fx;
    fx.blend = true;
    drawTopEnvEx(x, y, envIdx, fx);
}

void Renderer::drawTopRim(int x, int y, int edgeMask, bool acid) {
    if (edgeMask <= 0 || edgeMask > 15) return;
    SpriteFx fx;
    fx.tint = acid ? 0x0b2b14 : 0x2b1008; // Phaser crust colour (alpha 0.85)
    fx.depth = 3000;
    emit(x, y, SH16, vramAll_ + (RIM_CELL_BASE + edgeMask - 1) * 128, fx, (uint8_t)tintSlot(fx.tint), 1);
}

// Bakes the shrine or altar of the current floor (16x20 art centred in a 16x32 sprite) and its colours into ext palette row 2 entries
// STONE_PAL_BASE.. (written by flushTints). Both kinds share a floor's palette, so a floor change re-bakes whichever kind is drawn.
void Renderer::drawTopStone(int x, int y, bool altar, int levelIndex, bool dim) {
    if (oamTopIdx_ >= 128) return;
    const int lvl = std::max(0, std::min(levelIndex, 6));
    const int k = altar ? 1 : 0;
    if (stoneLevel_[k] != lvl) {
        stoneLevel_[k] = lvl;
        ThemedStone st;
        const Data::BiomeDef& b = Data::BIOMES[lvl];
        paintThemedStone(st, altar, b.floorDark15, b.floorLight15, b.wallTop15, b.accent15);
        auto pix = [&](int px, int py) -> unsigned {
            const int v = (px < STONE_W && py >= 6 && py < 6 + STONE_H) ? st.px[(py - 6) * STONE_W + px] : 0;
            return v ? (unsigned)(STONE_PAL_BASE + v - 1) : 0u;
        };
        uint16_t* dst = (uint16_t*)((uint8_t*)SPRITE_GFX + STONE_OFF + k * 512);
        for (int py = 0; py < 32; py++)
            for (int px = 0; px < 16; px += 2)
                dst[((py >> 3) * 2 + (px >> 3)) * 32 + (py & 7) * 4 + ((px & 7) >> 1)] = (uint16_t)(pix(px, py) | (pix(px + 1, py) << 8));
        for (int i = 0; i < STONE_COLORS; i++) stonePal_[i] = st.pal[i];
        stonePalDirty_ = true;
    }
    SpriteFx fx;
    fx.blend = dim;
    fx.depth = 6000;
    emit(x, y, SHTALL, (const uint8_t*)SPRITE_GFX + STONE_OFF + k * 512, fx, 2, 1);
}

// Bakes the current floor's decor prop into one 16x16 cell (the 12x14 art centred in it like the other small sprites) and its colours into
// ext palette row 2 entries DECO_PAL_BASE.. (written by flushTints).
void Renderer::drawTopDeco(int x, int y, int levelIndex) {
    if (levelIndex < 1 || levelIndex > 5) return;
    if (decoLevel_ != levelIndex) {
        decoLevel_ = levelIndex;
        uint16_t* dst = (uint16_t*)((uint8_t*)SPRITE_GFX + DECO_OFF);
        auto pix = [&](int px, int py) -> unsigned {
            const int v = decoPixel(levelIndex, px - 2, py - 1);
            return v ? (unsigned)(DECO_PAL_BASE + v - 1) : 0u;
        };
        for (int py = 0; py < 16; py++)
            for (int px = 0; px < 16; px += 2)
                dst[((py >> 3) * 2 + (px >> 3)) * 32 + (py & 7) * 4 + ((px & 7) >> 1)] = (uint16_t)(pix(px, py) | (pix(px + 1, py) << 8));
        decoPalDirty_ = true;
    }
    SpriteFx fx;
    fx.depth = 4000;
    emit(x, y, SH16, (const uint8_t*)SPRITE_GFX + DECO_OFF, fx, 2, 1);
}

// Bakes the current room's merchant (the 16x15 art sits 5 px down in the 16x32 box, like the atlas' centred tall objects) and its colours
// into ext palette row 2 entries MERCHANT_PAL_BASE.. (written by flushTints). The sprite shares the VRAM region with Nyarlathotep's second
// body slot, so each invalidates the other's cache when it writes.
void Renderer::drawTopMerchant(int x, int y, int envIdx, int merchantId) {
    if (oamTopIdx_ >= 128) return;
    const int id = clampi(merchantId, 0, MERCHANT_COUNT - 1);
    if (merchantBaked_ != id) {
        merchantBaked_ = id;
        nyarBodyFrame_[1] = -1;
        uint16_t* dst = (uint16_t*)((uint8_t*)SPRITE_GFX + MERCHANT_OFF);
        auto pix = [&](int px, int py) -> unsigned {
            const int v = merchantPixel(id, px, py - 5);
            return v ? (unsigned)(MERCHANT_PAL_BASE + v - 1) : 0u;
        };
        for (int py = 0; py < 32; py++)
            for (int px = 0; px < 16; px += 2)
                dst[((py >> 3) * 2 + (px >> 3)) * 32 + (py & 7) * 4 + ((px & 7) >> 1)] = (uint16_t)(pix(px, py) | (pix(px + 1, py) << 8));
        merchantPalDirty_ = true;
    }
    SpriteFx fx;
    fx.depth = envDepth(envIdx, y);
    emit(x, y, SHTALL, (const uint8_t*)SPRITE_GFX + MERCHANT_OFF, fx, 2, 1);
}

// Bakes the slab of a floor into the dead atlas BIG cells of sprite VRAM and its 10 colours into ext palette row 2 entries
// PLATFORM_PAL_BASE.. (written by flushTints). The 58x38 art is split into five sprites: a 32x32 (columns 12..43, rows 0..31), a 16x32
// strip (columns 44..59), a 16x16 for the left stairs (columns 0..15, rows 24..39) and two 16x16 under the slab (columns 18..49, rows 32..47)
// for the bottom front step.
void Renderer::drawTopSpawnPlatform(int x, int y, int levelIndex) {
    if (levelIndex < 1 || levelIndex > 6 || oamTopIdx_ + 5 > 128) return;
    if (platformLevel_ != levelIndex) {
        platformLevel_ = levelIndex;
        static SpawnPlatformArt art;
        const Data::BiomeDef& b = Data::BIOMES[levelIndex];
        paintSpawnPlatform(art, levelIndex, b.floorDark15, b.floorLight15, b.wallTop15, b.accent15);
        auto pix = [&](int px, int py) -> unsigned {
            const unsigned v = (px < SPAWN_PLATFORM_W && py < SPAWN_PLATFORM_H) ? art.px[py * SPAWN_PLATFORM_W + px] : 0u;
            return v ? PLATFORM_PAL_BASE + v - 1 : 0u;
        };
        // 8bpp sprite of wTiles x hTiles 8x8 tiles in 1D mapping (row-major), from art position (x0, y0)
        auto bake = [&](uint32_t off, int wTiles, int hTiles, int x0, int y0) {
            uint16_t* dst = (uint16_t*)((uint8_t*)SPRITE_GFX + off);
            for (int py = 0; py < hTiles * 8; py++)
                for (int px = 0; px < wTiles * 8; px += 2)
                    dst[((py >> 3) * wTiles + (px >> 3)) * 32 + (py & 7) * 4 + ((px & 7) >> 1)] =
                        (uint16_t)(pix(x0 + px, y0 + py) | (pix(x0 + px + 1, y0 + py) << 8));
        };
        bake(PLATFORM_OFF, 4, 4, 12, 0);
        bake(PLATFORM_OFF + 0x400, 2, 4, 44, 0);
        bake(PLATFORM_OFF + 0x600, 2, 2, 0, 24);
        bake(PLATFORM_OFF + 0x700, 2, 2, 18, 32);
        bake(PLATFORM_OFF + 0x800, 2, 2, 34, 32);
        for (int i = 0; i < SPAWN_PLATFORM_COLORS; i++) platformPal_[i] = art.pal[i];
        platformPalDirty_ = true;
    }
    SpriteFx fx;
    fx.depth = 1000; // Phaser depth 1: right above the floor tiles, under every other object
    // x, y = centre of the top face; the 58x38 art starts 29 px left of it and 11 px above it
    const uint8_t* base = (const uint8_t*)SPRITE_GFX + PLATFORM_OFF;
    emit(x - 1, y + 5, SHBIG, base, fx, 2, 1);
    emit(x + 23, y + 5, SHTALL, base + 0x400, fx, 2, 1);
    emit(x - 21, y + 21, SH16, base + 0x600, fx, 2, 1);
    emit(x - 3, y + 29, SH16, base + 0x700, fx, 2, 1);
    emit(x + 13, y + 29, SH16, base + 0x800, fx, 2, 1);
}
ITCM_CODE void Renderer::drawTopHudIcon(int x, int y, int hudIdx) {
    Shape sh;
    const void* g = cellGfx(Assets::HUD_BASE + hudIdx, sh);
    SpriteFx fx;
    fx.depth = 20000;
    emit(x + 8, y + 8, sh, g, fx, 0, 0);
}

void Renderer::drawTopReticle(int x, int y) {
    // Phaser: small gold circle (0xffe066, r=2) with a dark outline
    Shape sh;
    const void* g = cellGfx(Assets::PROJ_BASE + 1, sh);
    SpriteFx fx;
    fx.tint = 0xffe066;
    fx.depth = 15000;
    emit(x, y, sh, g, fx, (uint8_t)tintSlot(0xffe066), 0);
}

} // namespace Gfx
