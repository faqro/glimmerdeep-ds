// Weapon firing, player projectiles, beams/flames and weapon FX (Phaser GameScene.spawnWeaponAttack & co).
// #included by game_scene.cpp right before firePlayerAttack(); shares that file's statics.

#define wRand wpRand
#define wRandRange wpRandRange

#define W_DT frameDtMs()
namespace {
using WStyle = Data::WeaponStyle;

uint32_t s_wRng = 0x2f6e2b1u;
uint32_t wRand() {
    s_wRng ^= s_wRng << 13;
    s_wRng ^= s_wRng >> 17;
    s_wRng ^= s_wRng << 5;
    return s_wRng;
}
int wRandRange(int lo, int hi) { return lo + (int)(wRand() % (uint32_t)(hi - lo + 1)); }

int16_t wProjSpr(const char* key) { return (int16_t)(Assets::findProjSprite(key) - Assets::PROJ_BASE); }

uint32_t wColor24(uint16_t c15) {
    uint32_t r = c15 & 31, g = (c15 >> 5) & 31, b = (c15 >> 10) & 31;
    return (((r * 255 + 15) / 31) << 16) | (((g * 255 + 15) / 31) << 8) | ((b * 255 + 15) / 31);
}

// --- weapon FX state ---------------------------------------------------------------------------
struct WBolt {
    bool active = false;
    int16_t ms = 0;
    int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    uint32_t seed = 0;
};
constexpr int W_MAX_BOLTS = 14;
WBolt s_wBolts[W_MAX_BOLTS];

struct WhipPull {
    bool active = false;
    bool started = false;
    int16_t delayMs = 0;
    int16_t elapsedMs = 0;
    int16_t sx = 0, sy = 0, tx = 0, ty = 0;
};
WhipPull s_whipPulls[MAX_ROOM_ENEMIES];

struct PrismBeam {
    bool active = false;
    int16_t chargeMs = 0;
    int16_t activeMs = 0;
    int16_t angle = 0;
    int16_t range = 0;
    int16_t dmgQ4 = 0;
    int16_t fxAccumMs = 0;
    uint16_t hitMask = 0;
};
constexpr int W_MAX_PRISMS = 3;
PrismBeam s_prisms[W_MAX_PRISMS];

struct FlameP {
    bool active = false;
    int16_t life = 0, maxLife = 1;
    int16_t x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    uint8_t kind = 0;
    uint32_t color = 0xff9f1c;
};
constexpr int W_MAX_FLAMES = 24;
FlameP s_flames[W_MAX_FLAMES];
int s_flameFxAccumMs = 0;
int s_flameDmgTickMs = 0;
int s_flameDrainMs = 0;
int s_burnFxAccumMs = 0;

int s_shockRingMs = 0;
int s_shockRingX = 0, s_shockRingY = 0;

int s_axeImpactMs = 0;
int s_axeImpactX = 0, s_axeImpactY = 0;
bool s_cbConsumed = false;
int s_cbStepSeq = 0;

// --- geometry helpers --------------------------------------------------------------------------
bool wSolidAt(const RoomData& r, int x, int y) {
    int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
    if (x < 17 || x > W - 17 || y < 17 || y > H - 17) return true;
    return isTileSolid(r, x / TILE_SIZE, y / TILE_SIZE);
}

// Wall rectangle test with a 1px margin (Phaser: |dx| < 9 against 16px walls).
bool wSolidMargin(const RoomData& r, int x, int y, int m) {
    return isTileSolid(r, (x - m) / TILE_SIZE, (y - m) / TILE_SIZE) || isTileSolid(r, (x + m) / TILE_SIZE, (y - m) / TILE_SIZE) ||
           isTileSolid(r, (x - m) / TILE_SIZE, (y + m) / TILE_SIZE) || isTileSolid(r, (x + m) / TILE_SIZE, (y + m) / TILE_SIZE);
}

// Distance of the first blocked sample along a ray (Phaser step scans), or maxD when clear.
int wRayReach(const RoomData& r, int px, int py, fx32 c, fx32 s, int maxD, int step) {
    for (int d = 8; d <= maxD; d += step) {
        if (wSolidAt(r, px + toInt(c * d), py + toInt(s * d))) return d;
    }
    return maxD;
}

template <class F>
void wForEachCrate(RoomData& r, F f) {
    forEachRoomCrate(r, [&](int i, int tx, int ty) {
        if (r.brokenCratesMask & (1u << i)) return false;
        return f(i, tx * TILE_SIZE + 8, ty * TILE_SIZE + 8);
    });
}

// GameScene.smashCrate: particles + 40% shard (25% heart with Moth Crown).
void wSmashCrate(RoomData& r, int idx, int cx, int cy) {
    smashCrateAt(r, idx, cx, cy);
}

bool wSmashCrateAtTile(RoomData& r, int tx, int ty) {
    bool hit = false;
    wForEachCrate(r, [&](int i, int cx, int cy) {
        if (cx / TILE_SIZE == tx && cy / TILE_SIZE == ty) {
            wSmashCrate(r, i, cx, cy);
            hit = true;
            return true;
        }
        return false;
    });
    return hit;
}

void wSmashCratesInRadius(RoomData& r, int x, int y, int range) {
    wForEachCrate(r, [&](int i, int cx, int cy) {
        if (iDistSq(cx - x, cy - y) <= range * range) wSmashCrate(r, i, cx, cy);
        return false;
    });
}

// Crates along a beam segment (Phaser prism: along in [0, len+9], perp <= 9)
void wSmashCratesOnLine(RoomData& r, int x, int y, fx32 c, fx32 s, int len) {
    wForEachCrate(r, [&](int i, int cx, int cy) {
        int dx = cx - x, dy = cy - y;
        int along = (dx * c + dy * s) >> FX_SHIFT;
        if (along < 0 || along > len + 9) return false;
        int perp = (-s * dx + c * dy) >> FX_SHIFT;
        if (perp < 0) perp = -perp;
        if (perp <= 9) wSmashCrate(r, i, cx, cy);
        return false;
    });
}

void wDamage(RoomData& r, EnemySpawn& e, int dmgQ4, int knockAng = -1, bool melee = false) {
    damageEnemy(r, e, dmgQ4, (int16_t)knockAng, melee);
}

// InventorySystem.consumeUse + "<name> broke!" toast
bool wConsumeUse(int slotIdx) {
    auto& sl = s_player.inventory[slotIdx];
    if (sl.empty()) return false;
    const char* nm = sl.name ? sl.name : "WEAPON";
    bool broke = consumeUse(s_player, slotIdx, 1);
    if (broke) {
        g_audio.playSfx(SfxId::break_item);
        char tb[40];
        std::snprintf(tb, sizeof(tb), "%s BROKE!", nm);
        for (char* ch = tb; *ch; ch++) {
            if (*ch >= 'a' && *ch <= 'z') *ch = (char)(*ch - 32);
        }
        showToast(tb);
    }
    redrawSubScreen();
    return broke;
}

void wSpawnBolt(int x1, int y1, int x2, int y2) {
    WBolt* slot = &s_wBolts[0];
    for (auto& b : s_wBolts) {
        if (!b.active) { slot = &b; break; }
        if (b.ms < slot->ms) slot = &b;
    }
    *slot = { true, 240, (int16_t)x1, (int16_t)y1, (int16_t)x2, (int16_t)y2, wRand() };
}

// Wall/room-bounds reach for a straight shot (Phaser walls use |d| < 8.5)
Projectile* wNewProj(fx32 x, fx32 y, int16_t ang, int speedPx, int dmgQ4, int16_t life, int16_t spr, uint32_t tint = 0, int scale256 = 256) {
    fx32 spdFx = (FX_ONE * speedPx) / 60;
    if (spdFx < 256) spdFx = 256;
    for (auto& pr : s_projs) {
        if (pr.active) continue;
        pr = Projectile{};
        pr.active = true;
        pr.fromPlayer = true;
        pr.visualOnly = s_netVisualProj;
        pr.netOwner = s_netVisualProj ? s_netReplayOwner : 0;
        pr.xFx = x;
        pr.yFx = y;
        pr.vxFx = fxMul(fxCos(ang), spdFx);
        pr.vyFx = fxMul(fxSin(ang), spdFx);
        pr.damage = (int16_t)dmgQ4;
        pr.lifeMs = life;
        pr.startX = (int16_t)toInt(x);
        pr.startY = (int16_t)toInt(y);
        pr.angle = ang;
        pr.projSpriteIdx = spr;
        pr.tint24 = tint;
        pr.scale256 = (int16_t)scale256;
        return &pr;
    }
    return nullptr;
}

void wSpawnSpores(int x, int y, int16_t bounceAng, int excludeIdx, uint32_t color) {
    spawnBurst(x, y, color, 5);
    static constexpr int16_t kOff[3] = { -1460, 0, 1460 }; // +/-0.28 rad
    for (int k = 0; k < 3; k++) {
        Projectile* p = wNewProj(toFx(x), toFx(y), (int16_t)(bounceAng + kOff[k]), 175, 4, 900, wProjSpr("proj_orb"), 0xf472b6, 166);
        if (!p) continue;
        p->bounces = 1;
        if (excludeIdx >= 0) p->hitMask |= (uint16_t)(1u << excludeIdx);
    }
}

void wSpawnStarShards(int x, int y, int excludeIdx) {
    spawnStarShatterParticles(x, y);
    int16_t base = (int16_t)(wRand() & 0x7FFF);
    for (int k = 0; k < 6; k++) {
        int jitter = wRandRange(-782, 782); // +/-0.15 rad
        int16_t a = (int16_t)(base + (BRAD_FULL * k) / 6 + jitter);
        Projectile* p = wNewProj(toFx(x), toFx(y), a, 175, 4, 340, wProjSpr("proj_shard"), (k & 1) ? 0xffd275 : 0xffe066, 192);
        if (!p) continue;
        p->rotToVel = true;
        if (excludeIdx >= 0) p->hitMask |= (uint16_t)(1u << excludeIdx);
    }
}

void wSpawnShockExplosion(RoomData& r, int x, int y, int directIdx) {
    s_shockRingMs = 210;
    s_shockRingX = x;
    s_shockRingY = y;
    spawnBurst(x, y, 0x6ef3ff, 7);
    for (int i = 0; i < r.enemyCount; i++) {
        auto& o = r.enemies[i];
        if (!o.alive || i == directIdx) continue;
        if (iDistSq(o.x - x, o.y - y) <= 38 * 38) {
            spawnBurst(o.x, o.y, 0x6ef3ff, 3);
            wDamage(r, o, 4);
        }
    }
}

constexpr uint32_t kFireColors[4] = { 0xff4500, 0xff6b35, 0xff9f1c, 0xffe066 };

void wSpawnFlame(int x0, int y0, int x1, int y1, int durMs, uint8_t kind, uint32_t color) {
    for (auto& f : s_flames) {
        if (f.active) continue;
        f = { true, (int16_t)durMs, (int16_t)durMs, (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1, kind, color };
        return;
    }
}

// Phaser spawnFireParticles (reduced quality: half the count, min 1): embers rise 10..18px over 240..360ms.
void spawnFireParticles(int x, int y, int count) {
    const int n = std::max(1, count / 2);
    for (int i = 0; i < n; i++) {
        int sx = x + wRandRange(-5, 5), sy = y + wRandRange(-4, 4);
        wSpawnFlame(sx, sy, sx + wRandRange(-4, 4), sy - wRandRange(10, 18), wRandRange(240, 360), (uint8_t)(i & 1), kFireColors[wRand() & 3]);
    }
}

// Whip: pulls non-boss foes toward the player after 75ms over 125ms (Quad.Out)
void wQueueWhipPull(RoomData& r, int idx, int px, int py) {
    auto& e = r.enemies[idx];
    int dx = px - e.x, dy = py - e.y;
    int dist = iSqrt32(dx * dx + dy * dy);
    int pullDist = std::min(20, std::max(0, dist - 18));
    if (pullDist <= 0) return;
    int16_t a = fxAtan2(dy, dx);
    int minX = r.isTestRoom ? 21 * 16 + 8 : 22;
    int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
    int tx = clampInt(e.x + toInt(fxCos(a) * pullDist), minX, std::max(minX, W - 22));
    int ty = clampInt(e.y + toInt(fxSin(a) * pullDist), 22, std::max(22, H - 22));
    s_whipPulls[idx] = { true, false, 75, 0, 0, 0, (int16_t)tx, (int16_t)ty };
    netEnemyMove(r, e, tx, ty);
}

// Enemy shield orbs (Crystal Guardian) reflect player projectiles
bool wShieldReflect(Projectile& pr, RoomData& r) {
    if (pr.boomerang) return false;
    return bossTryReflect(r, pr);
}

// Returns true when the projectile was consumed/reflected this frame.
bool wProjHitsWall(Projectile& pr, RoomData& r, fx32 prevX, fx32 prevY, bool& hitX, bool& hitY) {
    int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
    int m = pr.boomerang ? 18 : 16;
    int x = toInt(pr.xFx), y = toInt(pr.yFx);
    if (x < m || x > W - m || y < m || y > H - m) {
        hitX = (x < m || x > W - m);
        hitY = (y < m || y > H - m);
        return true;
    }
    int tx = x / TILE_SIZE, ty = y / TILE_SIZE;
    if (!isTileSolid(r, tx, ty)) return false;
    int ptx = toInt(prevX) / TILE_SIZE, pty = toInt(prevY) / TILE_SIZE;
    hitX = (ptx != tx) && isTileSolid(r, tx, pty);
    hitY = (pty != ty) && isTileSolid(r, ptx, ty);
    if (!hitX && !hitY) { hitX = true; hitY = true; }
    if (pr.fromPlayer && !pr.slimeSplatter) wSmashCrateAtTile(r, tx, ty);
    return true;
}

// Phaser burst colour for a projectile (p.color): exact tint when it has one, else the closest colour of its palette row.
uint32_t wProjColor(const Projectile& pr) {
    if (pr.tint24) return pr.tint24;
    switch (pr.pal) {
        case 3: return 0xffe066;
        case 4: return 0x6ef3ff;
        case 5: return 0x66ffd9;
        case 6: return 0xff75c3;
        default: return 0xffffff;
    }
}

void wProjSolidEffects(Projectile& pr, RoomData& r, fx32 prevX, fx32 prevY) {
    int x = toInt(pr.xFx), y = toInt(pr.yFx);
    if (pr.isBomb) {
        detonateBombAt(r, x, y);
    } else {
        if (pr.slimeSplatter) spawnSlimeSplatter(toInt(prevX), toInt(prevY), false);
        spawnBurst(x, y, wProjColor(pr), 3);
    }
    if (pr.healAmount) spawnPersistentFloorItem("syringe", toInt(prevX), toInt(prevY), 1); // missed: keep it
    if (pr.arrow) g_audio.playSfx(SfxId::arrow_hit);
    pr.active = false;
}

ITCM_CODE void updatePlayerProjectile(Projectile& pr, RoomData& r) {
    // Steering / spin
    if (pr.homing) {
        int bestD = 0x7FFFFFFF, bi = -1;
        int px0 = toInt(pr.xFx), py0 = toInt(pr.yFx);
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive) continue;
            int d = iDistSq(r.enemies[i].x - px0, r.enemies[i].y - py0);
            if (d < bestD) { bestD = d; bi = i; }
        }
        if (bi >= 0) {
            int16_t a = fxAtan2(r.enemies[bi].y - py0, r.enemies[bi].x - px0);
            fx32 spdFx = (FX_ONE * (pr.shockBlast ? 240 : 145)) / 60;
            pr.vxFx += fxMul(fxMul(fxCos(a), spdFx) - pr.vxFx, 328); // lerp 0.08
            pr.vyFx += fxMul(fxMul(fxSin(a), spdFx) - pr.vyFx, 328);
            if (!pr.isMusicNote) pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
        }
    }
    if (pr.boomerang) pr.angle += 1668; // 1.1 deg/ms
    else if (pr.starShatter || pr.isBomb) pr.angle += 910; // 0.6 deg/ms
    if (pr.lunarDisc) {
        pr.lunarSliceMs += W_DT;
        if (pr.lunarSliceMs >= 200) {
            pr.lunarSliceMs = 0;
            pr.hitMask = 0;
        }
    }
    if (pr.boomerang && !pr.returning && pr.lifeMs < 600) {
        pr.returning = true;
        pr.hitMask = 0;
    }
    if (pr.boomerang && pr.returning) {
        int dx = toInt(s_player.xFx) - toInt(pr.xFx), dy = toInt(s_player.yFx) - toInt(pr.yFx);
        if (iDistSq(dx, dy) < 14 * 14) { pr.active = false; return; }
        int16_t ra = fxAtan2(dy, dx);
        fx32 spdFx = (FX_ONE * 300) / 60;
        pr.vxFx = fxMul(fxCos(ra), spdFx);
        pr.vyFx = fxMul(fxSin(ra), spdFx);
    }

    fx32 prevX = pr.xFx, prevY = pr.yFx;
    pr.xFx += warpVel(pr.vxFx);
    pr.yFx += warpVel(pr.vyFx);
    if (pr.isMusicNote) {
        pr.floatPhase += 1218;
        pr.yFx += fxMul(fxCos(pr.floatPhase), 1843);
    }

    // Walls, crates and room bounds
    if (!(pr.boomerang && pr.returning)) {
        bool hitX = false, hitY = false;
        if (wProjHitsWall(pr, r, prevX, prevY, hitX, hitY)) {
            if (pr.splitSpore) {
                fx32 rvx = hitX ? -pr.vxFx : pr.vxFx;
                fx32 rvy = hitY ? -pr.vyFx : pr.vyFx;
                pr.active = false;
                wSpawnSpores(toInt(prevX), toInt(prevY), fxAtan2(rvy, rvx), -1, pr.tint24 ? pr.tint24 : 0xf472b6);
                return;
            }
            if (pr.bounces > 0) {
                pr.bounces--;
                if (hitX) pr.vxFx = -pr.vxFx;
                if (hitY) pr.vyFx = -pr.vyFx;
                pr.xFx = prevX;
                pr.yFx = prevY;
                pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
                if (pr.boomerang && pr.bounces <= 0) { pr.returning = true; pr.hitMask = 0; }
            } else if (pr.boomerang) {
                pr.xFx = prevX;
                pr.yFx = prevY;
                pr.returning = true;
                pr.hitMask = 0;
            } else {
                if (pr.starShatter) {
                    int sp = std::max(1, iSqrt32((pr.vxFx >> 6) * (pr.vxFx >> 6) + (pr.vyFx >> 6) * (pr.vyFx >> 6)));
                    int bx = toInt(pr.xFx) - (((pr.vxFx >> 6) * 4) / sp);
                    int by = toInt(pr.yFx) - (((pr.vyFx >> 6) * 4) / sp);
                    pr.active = false;
                    wSpawnStarShards(bx, by, -1);
                    tryOpenAdjacentSecretWall(bx, by);
                    return;
                }
                wProjSolidEffects(pr, r, prevX, prevY);
                return;
            }
        }
    }

    int px = toInt(pr.xFx), py = toInt(pr.yFx);
    if (pr.healAmount) { // co-op syringe: passes over enemies and heals the first teammate
        if (netSyringeHit(pr, pr.healAmount)) pr.active = false;
        return;
    }
    if (wShieldReflect(pr, r)) return;

    // Bubble shots trap enemy bullets
    if (pr.isBubble) {
        for (auto& ep : s_projs) {
            if (!ep.active || ep.fromPlayer || ep.bubbled) continue;
            if (iDistSq(toInt(ep.xFx) - px, toInt(ep.yFx) - py) < 12 * 12) {
                ep.bubbled = true;
                ep.vxFx = 0;
                ep.vyFx = 0;
                ep.lifeMs = 2000;
                spawnBurst(toInt(ep.xFx), toInt(ep.yFx), 0x6ef3ff, 4);
                pr.active = false;
                return;
            }
        }
    }

    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive || (pr.hitMask & (1u << i))) continue;
        int rad = e.isBoss ? 18 : 11;
        if (iDistSq(e.x - px, e.y - py) >= rad * rad) continue;
        pr.hitMask |= (uint16_t)(1u << i);
        if (pr.isBomb) {
            pr.active = false;
            detonateBombAt(r, px, py);
            return;
        }
        if (pr.arrow) g_audio.playSfx(SfxId::arrow_hit);
        if (pr.slows) e.slowMs = 3000;
        if (pr.freezes) {
            if (e.isBoss) {
                e.slowMs = 2500;
            } else {
                e.frozenMs = 1000;
                e.iceHits = 0;
            }
        }
        if (pr.isBubble && !e.isBoss) {
            e.bubbledMs = 1500;
            int16_t pa = fxAtan2(pr.vyFx, pr.vxFx);
            fx32 driftFx = (FX_ONE * 14) / 60;
            e.bubbleDriftVxFx = fxMul(fxCos(pa), driftFx);
            e.bubbleDriftVyFx = fxMul(fxSin(pa), driftFx);
        }
        if (pr.burns) {
            e.burnMs = 3000;
            e.burnTickMs = 0;
            spawnBurst(e.x, e.y, 0xff6b35, 5);
        }
        if (pr.slimeSplatter) spawnSlimeSplatter(e.x, e.y, false);
        int finalDmg = pr.damage;
        if (pr.cometBoost) {
            int traveled = iSqrt32(iDistSq(px - pr.startX, py - pr.startY));
            finalDmg += (traveled / 45) * 4;
        }
        int ex = e.x, ey = e.y;
        bool eBoss = e.isBoss;
        wDamage(r, e, finalDmg);
        if (pr.starShatter) wSpawnStarShards(px, py, i);
        if (pr.voidRift) {
            s_voidRiftMs = 430;
            s_voidRiftX = ex;
            s_voidRiftY = ey + 3;
            s_voidRiftRadius = eBoss ? 22 : 15;
            spawnBurst(ex, ey + 3, 0xff47b6, 6);
        }
        if (pr.shockBlast) wSpawnShockExplosion(r, px, py, i);
        if (pr.splitSpore) {
            int nx = px - ex, ny = py - ey;
            int16_t bounceAng;
            int len = iSqrt32(nx * nx + ny * ny);
            if (len == 0) {
                bounceAng = fxAtan2(-pr.vyFx, -pr.vxFx);
            } else {
                int64_t dot = ((int64_t)pr.vxFx * nx + (int64_t)pr.vyFx * ny) / len;
                if (dot < 0) {
                    fx32 rvx = pr.vxFx - (fx32)((2 * dot * nx) / len);
                    fx32 rvy = pr.vyFx - (fx32)((2 * dot * ny) / len);
                    bounceAng = fxAtan2(rvy, rvx);
                } else {
                    bounceAng = fxAtan2(-pr.vyFx, -pr.vxFx);
                }
            }
            wSpawnSpores(px, py, bounceAng, i, pr.tint24 ? pr.tint24 : 0xf472b6);
        }
        if (!pr.boomerang) {
            pr.active = false;
            return;
        }
    }
    if (pr.active && bossHitNyarArm(r, px, py, 10, pr.damage) && !pr.boomerang) pr.active = false;
}

// --- melee ---------------------------------------------------------------------------------------
void wCloudbreakerLayout(const RoomData& r, int px, int py, int16_t ang, CloudbreakerStep* out, int maxSteps) {
    fx32 c = fxCos(ang), s = fxSin(ang);
    int slot = 0;
    for (int step = 1; step <= 9 && slot < maxSteps; step++) {
        int sx = px + toInt(c * (step * 16));
        int sy = py + toInt(s * (step * 16));
        int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
        if (sx < 17 || sx > W - 17 || sy < 17 || sy > H - 17) break;
        if (wSolidMargin(r, sx, sy, 1)) break;
        out[slot++] = { true, (int16_t)((step - 1) * 28), 0, (int16_t)sx, (int16_t)sy };
    }
}

void wCloudbreakerStart(RoomData& r, int px, int py, int16_t ang, bool alreadyConsumed) {
    g_audio.playSfx(SfxId::floor_slam);
    triggerShake(110, 2);
    s_cbHitMask = 0;
    s_cbConsumed = alreadyConsumed;
    for (auto& cb : s_cbSteps) cb.active = false;
    wCloudbreakerLayout(r, px, py, ang, s_cbSteps, MAX_CB_STEPS);
}

// Called when a tremor step triggers: 2 dmg to foes in reach, first hit consumes a use
void wCloudbreakerStepHit(RoomData& r, int x, int y) {
    spawnBurst(x, y, (s_cbStepSeq++ & 1) ? 0x94a3b8 : 0xb8a1ff, 2);
    bool hit = false;
    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive || (s_cbHitMask & (1u << i))) continue;
        int rad = e.isBoss ? 18 : 15;
        if (iDistSq(e.x - x, e.y - y) <= rad * rad) {
            s_cbHitMask |= (1u << i);
            wDamage(r, e, 8);
            hit = true;
        }
    }
    if (bossHitNyarArm(r, x, y, 15, 8)) hit = true;
    if (hit && !s_cbConsumed) {
        const auto& sl = s_player.inventory[s_player.activeSlot];
        if (!sl.empty() && sl.id && std::string_view(sl.id) == "cloudbreaker") {
            s_cbConsumed = true;
            wConsumeUse(s_player.activeSlot);
        }
    }
}

void wHornChain(RoomData& r, int firstHit, int px, int py, int16_t ang, int dmgQ4, bool& hitAny) {
    bool meleeFirst = firstHit >= 0;
    if (firstHit < 0) {
        int bestD = 0x7FFFFFFF;
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive) continue;
            int d = iDistSq(r.enemies[i].x - px, r.enemies[i].y - py);
            if (d < bestD) { bestD = d; firstHit = i; }
        }
        if (firstHit >= 0) {
            hitAny = true;
            wSpawnBolt(px, py, r.enemies[firstHit].x, r.enemies[firstHit].y);
        }
    }
    if (firstHit < 0) return;
    uint32_t chained = 0;
    int cur = firstHit;
    while (cur >= 0) {
        chained |= (1u << cur);
        int cx = r.enemies[cur].x, cy = r.enemies[cur].y;
        spawnBurst(cx, cy, 0x6ef3ff, 6);
        bool isMeleeHit = (cur == firstHit) && meleeFirst;
        wDamage(r, r.enemies[cur], isMeleeHit ? dmgQ4 : 20, isMeleeHit ? ang : -1);
        int next = -1, bestD = 0x7FFFFFFF;
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive || (chained & (1u << i))) continue;
            int d = iDistSq(r.enemies[i].x - cx, r.enemies[i].y - cy);
            if (d < bestD) { bestD = d; next = i; }
        }
        if (next >= 0) wSpawnBolt(cx, cy, r.enemies[next].x, r.enemies[next].y);
        cur = next;
    }
    triggerShake(100, 3);
}

// Melee / unarmed attack (spawnWeaponAttack isMeleeStyle branch). w == nullptr is the bare-fist punch.
void wMeleeAttack(const Data::WeaponDef* w, int slotIdx, RoomData& r) {
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int16_t ang = attackAimAngle(r);
    std::string_view wid = w ? std::string_view(w->id) : std::string_view("unarmed");
    WStyle st = w ? w->style : WStyle::melee_arc;
    int dmgQ4 = w ? w->damageQ4 : 4;
    int range = w ? w->range : 26;
    bool isHeavy = w && (st == WStyle::heavy_slam || st == WStyle::heavy_sword);
    bool cuts = w && st == WStyle::heavy_sword;
    bool isSpin = w && st == WStyle::spin_flail;
    bool isFork = wid == "shadow_fork";
    bool isRapier = wid == "sun_rapier";
    bool isGlaive = wid == "crystal_glaive";
    bool isPierce = isFork || isRapier || isGlaive;
    bool isWhip = w && st == WStyle::whip_pull;
    bool isSwipe = wid == "crescent_katana" || wid == "vine_scythe" || wid == "frost_fang" || wid == "astral_greatsword";
    bool isAxe = wid == "obsidian_axe";
    bool isAstral = wid == "astral_greatsword";
    bool isHorn = w && st == WStyle::lightning_horn;
    bool isEcho = w && st == WStyle::echo_blade;

    if (isWhip) g_audio.playSfx(SfxId::whip);
    else if (isPierce || isEcho) g_audio.playSfx(SfxId::stab);
    else if (isHorn) g_audio.playSfx(SfxId::lightning);
    else if (st == WStyle::heavy_slam || st == WStyle::honey_slam) g_audio.playSfx(SfxId::heavy_slam);
    else g_audio.playSfx(SfxId::slash);

    fx32 c = fxCos(ang), s = fxSin(ang);
    int sx = isSpin ? px : px + toInt(c * 16);
    int sy = isSpin ? py : py + toInt(s * 16);

    int reach = range;
    if (isPierce) reach = wRayReach(r, px, py, c, s, range, 4);

    s_slashTimerMs = isAxe ? 220 : (isSwipe ? (isAstral ? 145 : 105) : ((isWhip || isPierce) ? 180 : (cuts ? 220 : 150)));
    s_slashAngle = ang;
    s_slashRange = isPierce ? reach : range;
    s_slash360 = isSpin;
    s_slashWhip = isWhip;
    s_slashThrust = isPierce;
    s_slashAxeSlam = isAxe;
    s_slashWeaponIcon = (isSwipe || isPierce || isAxe) ? w->iconKey : nullptr;
    {
        uint32_t c15 = w ? w->color15 : 0x7fff;
        s_slashColor24 = ((((c15 & 31) * 255) / 31) << 16) | (((((c15 >> 5) & 31) * 255) / 31) << 8) | (((c15 >> 10) & 31) * 255) / 31;
    }
    if (isPierce) {
        const char* tk = isFork ? "proj_void_bolt" : (isGlaive ? "proj_shard" : "particle_spark");
        s_thrustSpr = wProjSpr(tk);
    }
    if (isAxe) {
        s_axeImpactMs = 110;
        s_axeImpactX = px + toInt(c * 24);
        s_axeImpactY = py + toInt(s * 24);
    }

    if (cuts) {
        for (auto& pr : s_projs) {
            if (!pr.active || pr.fromPlayer) continue;
            int pxp = toInt(pr.xFx), pyp = toInt(pr.yFx);
            if (iDistSq(pxp - sx, pyp - sy) > range * range) continue;
            if (isAstral) {
                int sp = std::abs(pr.vxFx >> 6) + std::abs(pr.vyFx >> 6);
                if (sp > 1) {
                    pr.vxFx = (pr.vxFx * -12) / 10;
                    pr.vyFx = (pr.vyFx * -12) / 10;
                } else {
                    fx32 spd = (FX_ONE * 160) / 60;
                    pr.vxFx = fxMul(c, spd);
                    pr.vyFx = fxMul(s, spd);
                }
                pr.lifeMs = std::max<int16_t>(pr.lifeMs, 1400);
                pr.hitMask = 0;
                pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
                spawnBurst(pxp, pyp, 0x6ef3ff, 4);
            } else {
                spawnBurst(pxp, pyp, 0xffd275, 4);
                pr.active = false;
            }
        }
    }

    bool hitAny = false;
    int firstHit = -1;
    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive) continue;
        bool hit;
        if (isPierce) {
            int dx = e.x - px, dy = e.y - py;
            int along = (dx * c + dy * s) >> FX_SHIFT;
            int perp = (-s * dx + c * dy) >> FX_SHIFT;
            if (perp < 0) perp = -perp;
            int pad = e.isBoss ? 14 : 9;
            hit = along >= -4 && along <= reach + pad && perp <= (e.isBoss ? 16 : 11);
        } else {
            hit = iDistSq(e.x - sx, e.y - sy) <= range * range;
        }
        if (!hit) continue;
        if (isHorn) {
            if (firstHit < 0) firstHit = i;
            hitAny = true;
            continue;
        }
        if (w && (st == WStyle::frost_blade || st == WStyle::honey_slam)) e.slowMs = 3000;
        if (w && st == WStyle::venom_blade) {
            e.burnMs = 3000;
            e.burnTickMs = 0;
        }
        if (isWhip && !e.isBoss) {
            spawnBurst(e.x, e.y, 0x34d399, 4);
            wQueueWhipPull(r, i, px, py);
        }
        if (isPierce) spawnBurst(e.x, e.y, isRapier ? 0xffe066 : (isGlaive ? 0x70f8ff : 0x8b5cf6), 4);
        wDamage(r, e, dmgQ4, (isHeavy || isFork) ? (((int)ang) & 0x7FFF) : -1, true);
        hitAny = true;
    }
    if (bossHitNyarArm(r, sx, sy, range, dmgQ4)) hitAny = true;
    if (isHorn) wHornChain(r, firstHit, px, py, ang, dmgQ4, hitAny);
    if (hitAny && w) wConsumeUse(slotIdx);

    if (wid == "cloudbreaker") wCloudbreakerStart(r, px, py, ang, hitAny);

    if (isEcho) {
        s_echoWaveTimerMs = 660;
        s_echoSlashDelayMs = 220;
        s_echoOriginX = px;
        s_echoOriginY = py;
        s_echoAngle = ang;
        s_echoRange = range;
        s_echoDmgQ4 = dmgQ4;
        int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
        int minX = r.isTestRoom ? 21 * 16 + 8 : 22;
        for (int i = 0; i < r.enemyCount; i++) {
            auto& e = r.enemies[i];
            if (!e.alive || e.isBoss) continue;
            int dx = e.x - px, dy = e.y - py;
            int dSq = iDistSq(dx, dy);
            if (dSq > 88 * 88) continue;
            int16_t eAng = (dSq < 16) ? ang : fxAtan2(dy, dx);
            int16_t diff = (int16_t)(eAng - ang);
            if (diff > BRAD_HALF) diff -= BRAD_FULL;
            if (diff < -BRAD_HALF) diff += BRAD_FULL;
            if (std::abs(diff) <= 2048) {
                int nx = clampInt(e.x + toInt(fxCos(eAng) * 11), minX, std::max(minX, W - 22));
                int ny = clampInt(e.y + toInt(fxSin(eAng) * 11), 22, std::max(22, H - 22));
                enemyShove(r, e, nx, ny);
                spawnBurst(e.x, e.y, 0xc084fc, 3);
            }
        }
    }

    wSmashCratesInRadius(r, sx, sy, range);
}

// --- ranged --------------------------------------------------------------------------------------
void wFrostNeedle(const Data::WeaponDef& w, RoomData& r, int speed) {
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int16_t ang = attackAimAngle(r);
    fx32 c = fxCos(ang), s = fxSin(ang);
    int needleReach = wRayReach(r, px, py, c, s, 32, 4);
    g_audio.playSfx(SfxId::stab);
    int thrustDist = std::min(needleReach, 20);
    s_slashTimerMs = 180;
    s_slashAngle = ang;
    s_slashRange = needleReach;
    s_slash360 = false;
    s_slashWhip = false;
    s_slashThrust = true;
    s_slashAxeSlam = false;
    s_slashWeaponIcon = w.iconKey;
    s_thrustSpr = wProjSpr("proj_needle");
    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive) continue;
        int dx = e.x - px, dy = e.y - py;
        int along = (dx * c + dy * s) >> FX_SHIFT;
        int perp = (-s * dx + c * dy) >> FX_SHIFT;
        if (perp < 0) perp = -perp;
        int pad = e.isBoss ? 14 : 9;
        if (along >= -4 && along <= needleReach + pad && perp <= (e.isBoss ? 15 : 10)) {
            spawnBurst(e.x, e.y, 0x9bf6ff, 4);
            wDamage(r, e, w.damageQ4, -1, true);
        }
    }
    bossHitNyarArm(r, px + toInt(c * std::min(needleReach, 22)), py + toInt(s * std::min(needleReach, 22)), 22, w.damageQ4);
    s_frostShotDelayMs = 55;
    int tipDist = std::max(8, thrustDist - 2);
    s_frostTipX = px + toInt(c * tipDist);
    s_frostTipY = py + toInt(s * tipDist);
    s_frostAngle = ang;
    s_frostSpeed = speed;
    s_frostDmgQ4 = w.damageQ4;
}

void wThunderRod(const Data::WeaponDef& w, RoomData& r) {
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int16_t ang = attackAimAngle(r);
    fx32 c = fxCos(ang), s = fxSin(ang);
    int boltLen = wRayReach(r, px, py, c, s, w.range, 4);
    int endX = px + toInt(c * boltLen), endY = py + toInt(s * boltLen);
    wSpawnBolt(px, py, endX, endY);
    spawnBurst(endX, endY, 0x6ef3ff, 5);
    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive) continue;
        int dx = e.x - px, dy = e.y - py;
        int along = (dx * c + dy * s) >> FX_SHIFT;
        int pad = e.isBoss ? 14 : 9;
        if (along < 0 || along > boltLen + pad) continue;
        int perp = (-s * dx + c * dy) >> FX_SHIFT;
        if (perp < 0) perp = -perp;
        if (perp <= (e.isBoss ? 22 : 16)) {
            spawnBurst(e.x, e.y, 0x6ef3ff, 5);
            wDamage(r, e, w.damageQ4);
        }
    }
}

void wNecromancy(const Data::WeaponDef& w, int slotIdx, RoomData& r) {
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    static constexpr int8_t kSpawnOff[4][2] = { {-16, -12}, {16, -12}, {-16, 12}, {16, 12} };
    int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;
    int raised = 0;
    for (int idx = 0; idx < MAX_SKELETONS; idx++) {
        if (s_skeletons[idx].active) continue;
        int sx = clampInt(px + kSpawnOff[idx][0], 24, std::max(24, W - 24));
        int sy = clampInt(py + kSpawnOff[idx][1], 24, std::max(24, H - 24));
        s_skeletons[idx] = { true, toFx(sx), toFx(sy), 10, 0, 0, (int8_t)idx, false };
        spawnBurst(sx, sy, 0xc084fc, 5);
        raised++;
    }
    if (raised == 0) {
        showToast("ALL 4 SKELETONS ACTIVE!");
        return;
    }
    g_audio.playSfx(SfxId::heal);
    showToast(raised == 4 ? "RAISED 4 SKELETONS!" : (raised == 1 ? "RAISED 1 SKELETON!" : (raised == 2 ? "RAISED 2 SKELETONS!" : "RAISED 3 SKELETONS!")));
    wConsumeUse(slotIdx);
}

void wFireRanged(const Data::WeaponDef& w, int slotIdx, RoomData& r) {
    std::string_view id(w.id);
    int16_t ang = attackAimAngle(r);

    if (id == "starstring_bow" || id == "eclipse_bow" || w.style == WStyle::comet_shot) g_audio.playSfx(SfxId::bow_draw);
    else if (id == "thunder_rod" || id == "spark_wand") g_audio.playSfx(SfxId::lightning);
    else if (w.style == WStyle::necromancy_staff) g_audio.playSfx(SfxId::necromancy);
    else if (id == "slime_launcher") g_audio.playSfx(SfxId::slime_jump);
    else if (w.style == WStyle::bounce_spore) g_audio.playSfx(SfxId::spore_poof);
    else g_audio.playSfx(SfxId::magic_shoot);

    int spd = w.projectileSpeed ? w.projectileSpeed : 200;
    if (s_floor.modifier == Data::LevelModifierId::wild_magic) spd = (spd * 12) / 10;
    spd = applyProjectileSpeed(s_player, spd);

    if (id == "thunder_rod") { wThunderRod(w, r); return; }
    if (w.style == WStyle::necromancy_staff) { wNecromancy(w, slotIdx, r); return; }

    if (w.style == WStyle::prism_bounce) {
        for (auto& b : s_prisms) {
            if (b.active) continue;
            b = { true, 500, 250, ang, (int16_t)w.range, (int16_t)w.damageQ4, 0, 0 };
            break;
        }
        g_audio.playSfx(SfxId::laser_powerup);
        return;
    }

    fx32 ox = s_player.xFx, oy = s_player.yFx;
    uint32_t wTint = wColor24(w.color15);
    if (w.style == WStyle::fan_spread) {
        bool spark = id == "spark_wand";
        static constexpr int16_t kSpark[5] = { -2388, -1194, 0, 1194, 2388 }; // +/-15, +/-7.5 deg
        static constexpr int16_t kFan[3] = { -1252, 0, 1252 };                 // +/-0.24 rad
        int n = spark ? 5 : 3;
        bool arrow = id == "eclipse_bow";
        int16_t spr = spark ? wProjSpr("particle_spark") : (arrow ? wProjSpr("proj_arrow") : wProjSpr("proj_orb"));
        for (int k = 0; k < n; k++) {
            int16_t a = (int16_t)(ang + (spark ? kSpark[k] : kFan[k]));
            Projectile* p = wNewProj(ox, oy, a, spd, w.damageQ4, 1600, spr, wTint, spark ? 294 : 256);
            if (p) { p->arrow = arrow; p->rotToVel = arrow; }
        }
        return;
    }

    bool boom = w.style == WStyle::boomerang;
    int16_t spr = wProjSpr("proj_orb");
    uint32_t tint = wTint;
    int scale = 256;
    int noteIdx = 0;
    if (boom) {
        spr = (id == "lunar_chakram") ? wProjSpr("proj_lunar_chakram") : (int16_t)(Assets::findItemIcon("item_dream_reaper") - Assets::PROJ_BASE);
        tint = 0;
    } else if (id == "starstring_bow") {
        spr = wProjSpr("proj_arrow");
    } else if (id == "star_cannon") {
        spr = wProjSpr("proj_star");
        tint = 0;
        scale = 294;
    } else if (id == "aurora_harp") {
        static constexpr const char* kNotes[4] = { "proj_note_0", "proj_note_1", "proj_note_2", "proj_note_3" };
        static constexpr uint32_t kNoteTint[4] = { 0x66ffd9, 0x6ef3ff, 0xc084fc, 0xf49ac1 };
        noteIdx = (int)(wRand() & 3);
        spr = wProjSpr(kNotes[noteIdx]);
        tint = kNoteTint[noteIdx];
    }

    Projectile* p = wNewProj(ox, oy, ang, spd, w.damageQ4, boom ? 1200 : 1600, spr, tint, scale);
    if (!p) return;
    p->homing = w.style == WStyle::homing_staff;
    p->boomerang = boom;
    p->bounces = (w.style == WStyle::bounce_spore && id != "mushroom_staff") ? 2 : (id == "lunar_chakram" ? 2 : (boom ? 4 : 0));
    p->slows = w.style == WStyle::frost_needle;
    p->isBubble = w.style == WStyle::bubble;
    p->burns = w.style == WStyle::fireball;
    p->cometBoost = w.style == WStyle::comet_shot;
    p->slimeSplatter = id == "slime_launcher";
    p->splitSpore = id == "mushroom_staff";
    p->starShatter = id == "star_cannon";
    p->isMusicNote = id == "aurora_harp";
    if (p->isMusicNote) {
        p->floatPhase = (int16_t)(wRand() & 0x7FFF);
        p->angle = 0;
    }
    p->voidRift = id == "void_orb";
    p->lunarDisc = id == "lunar_chakram";
    p->shockBlast = id == "celestial_scepter";
    p->arrow = id == "starstring_bow";
    p->rotToVel = p->arrow;
}

// handlePrimaryAttack's weapon branch (stamina, cooldown, spawnWeaponAttack, use consumption)
void fireEquippedWeapon(int slotIdx, const Data::WeaponDef& w, RoomData& r) {
    if (w.style == WStyle::beam_prism || w.style == WStyle::flamethrower) return; // hold-to-fire, see wUpdateHeldWeapons
    if (w.staminaCost > 0) {
        if (s_player.stamina < w.staminaCost * 100) {
            showToast("NOT ENOUGH STAMINA!");
            return;
        }
        s_player.stamina -= (int16_t)(w.staminaCost * 100);
    }
    s_player.attackCooldownMs = (int16_t)w.cooldownMs;
    std::string_view id(w.id);
    bool isMelee = w.style == WStyle::melee_arc || w.style == WStyle::heavy_slam || w.style == WStyle::heavy_sword ||
                   w.style == WStyle::echo_blade || w.style == WStyle::whip_pull || w.style == WStyle::spin_flail ||
                   w.style == WStyle::honey_slam || w.style == WStyle::frost_blade || w.style == WStyle::venom_blade ||
                   w.style == WStyle::lightning_horn;
    if (id == "frost_needle") {
        int spd = w.projectileSpeed ? w.projectileSpeed : 220;
        if (s_floor.modifier == Data::LevelModifierId::wild_magic) spd = (spd * 12) / 10;
        spd = applyProjectileSpeed(s_player, spd);
        wFrostNeedle(w, r, spd);
    } else if (isMelee) {
        wMeleeAttack(&w, slotIdx, r);
        return;
    } else {
        wFireRanged(w, slotIdx, r);
    }
    if (w.style == WStyle::necromancy_staff) return;
    bool tutorialBow = r.isTutorial && id == "starstring_bow" && r.tutorialStep <= 3;
    if (!tutorialBow) wConsumeUse(slotIdx);
}

// --- per-frame updates ----------------------------------------------------------------------------
void wUpdateTimers(RoomData& r) {
    if (s_shockRingMs > 0) s_shockRingMs -= W_DT;
    if (s_axeImpactMs > 0) {
        s_axeImpactMs -= W_DT;
        if (s_axeImpactMs <= 0) {
            triggerShake(95, 2);
            spawnBurst(s_axeImpactX, s_axeImpactY, 0xa855f7, 6);
        }
    }
    for (auto& b : s_wBolts) {
        if (!b.active) continue;
        b.ms -= W_DT;
        if (b.ms <= 0) b.active = false;
    }
    for (int i = 0; i < r.enemyCount && i < MAX_ROOM_ENEMIES; i++) {
        auto& wp = s_whipPulls[i];
        if (!wp.active) continue;
        auto& e = r.enemies[i];
        if (!e.alive) { wp.active = false; continue; }
        if (wp.delayMs > 0) {
            wp.delayMs -= W_DT;
            continue;
        }
        if (!wp.started) {
            wp.started = true;
            wp.sx = e.x;
            wp.sy = e.y;
        }
        wp.elapsedMs += W_DT;
        int u = std::min(256, (wp.elapsedMs * 256) / 125);
        int inv = 256 - u;
        int ease = 256 - (inv * inv) / 256; // Quad.Out
        e.x = (int16_t)(wp.sx + ((wp.tx - wp.sx) * ease) / 256);
        e.y = (int16_t)(wp.sy + ((wp.ty - wp.sy) * ease) / 256);
        e.xFx = toFx(e.x);
        e.yFx = toFx(e.y);
        if (wp.elapsedMs >= 125) wp.active = false;
    }
    for (auto& f : s_flames) {
        if (!f.active) continue;
        f.life -= W_DT;
        if (f.life <= 0) f.active = false;
    }
    // Burning foes shed fire particles (spawnFireParticles every 85ms)
    s_burnFxAccumMs += W_DT;
    if (s_burnFxAccumMs >= 85) {
        s_burnFxAccumMs = 0;
        for (int i = 0; i < r.enemyCount; i++) {
            auto& e = r.enemies[i];
            if (!e.alive || e.burnMs <= 0) continue;
            spawnFireParticles(e.x, e.y, 2);
        }
    }
    // Prism wand beams: 500ms charge then 250ms piercing white laser, anchored to the player
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    for (auto& b : s_prisms) {
        if (!b.active) continue;
        if (b.chargeMs > 0) {
            b.chargeMs -= W_DT;
            continue;
        }
        b.activeMs -= W_DT;
        if (b.activeMs <= 0) { b.active = false; continue; }
        fx32 c = fxCos(b.angle), s = fxSin(b.angle);
        int len = wRayReach(r, px, py, c, s, b.range, 3);
        b.fxAccumMs += W_DT;
        if (b.fxAccumMs >= 95) {
            b.fxAccumMs = 0;
            spawnBurst(px + toInt(c * len), py + toInt(s * len), 0xffffff, 2);
        }
        for (int i = 0; i < r.enemyCount; i++) {
            auto& e = r.enemies[i];
            if (!e.alive || (b.hitMask & (1u << i))) continue;
            int dx = e.x - px, dy = e.y - py;
            int along = (dx * c + dy * s) >> FX_SHIFT;
            int pad = e.isBoss ? 14 : 9;
            if (along < 0 || along > len + pad) continue;
            int perp = (-s * dx + c * dy) >> FX_SHIFT;
            if (perp < 0) perp = -perp;
            if (perp <= pad) {
                b.hitMask |= (uint16_t)(1u << i);
                wDamage(r, e, b.dmgQ4);
            }
        }
        wSmashCratesOnLine(r, px, py, c, s, len);
    }
}

void wUpdateHeldWeapons(RoomData& r) {
    s_beamActive = false;
    bool flameOn = false;
    auto& sl = s_player.inventory[s_player.activeSlot];
    const Data::WeaponDef* w = (!sl.empty() && sl.category == ItemCategory::weapon) ? Data::findWeapon(sl.id) : nullptr;
    bool holding = g_input.attackHeld() && s_player.dodgeMs <= 0;
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int W = r.widthTiles * TILE_SIZE, H = r.heightTiles * TILE_SIZE;

    if (w && holding && w->style == WStyle::beam_prism) {
        s_beamActive = true;
        netBroadcastHeldAttack(W_DT);
        if (s_beamDamageTickMs == 0) g_audio.playSfx(SfxId::laser_powerup);
        fx32 c = fxCos(s_player.aimAngle), s = fxSin(s_player.aimAngle);
        s_beamEndX = px + toInt(c * w->range);
        s_beamEndY = py + toInt(s * w->range);
        int hitIdx = -1;
        for (int d = 8; d <= w->range; d += 3) {
            int bx = px + toInt(c * d), by = py + toInt(s * d);
            if (wSolidAt(r, bx, by)) {
                s_beamEndX = bx;
                s_beamEndY = by;
                if (wSmashCrateAtTile(r, bx / TILE_SIZE, by / TILE_SIZE)) triggerShake(100, 3);
                break;
            }
            for (int i = 0; i < r.enemyCount; i++) {
                if (!r.enemies[i].alive) continue;
                int rad = r.enemies[i].isBoss ? 14 : 9;
                if (iDistSq(r.enemies[i].x - bx, r.enemies[i].y - by) < rad * rad) {
                    hitIdx = i;
                    s_beamEndX = bx;
                    s_beamEndY = by;
                    break;
                }
            }
            if (hitIdx >= 0) break;
        }
        s_beamFxAccumMs += W_DT;
        if (s_beamFxAccumMs >= 95) {
            s_beamFxAccumMs = 0;
            spawnFireParticles(s_beamEndX, s_beamEndY, 1);
        }
        if (hitIdx >= 0) {
            auto& he = r.enemies[hitIdx];
            he.burnMs = 3000;
            s_beamDamageTickMs += W_DT;
            if (s_beamDamageTickMs >= 180) {
                s_beamDamageTickMs -= 180;
                wDamage(r, he, w->damageQ4);
                if (!he.alive) triggerShake(100, 3);
            }
        } else {
            s_beamDamageTickMs = 120;
            if (!r.secretRevealed && !r.anvilWall) {
                int midX = W / 2, midY = H / 2;
                int ex = s_beamEndX, ey = s_beamEndY;
                bool hitSecret = (r.secretN && std::abs(ex - midX) <= 12 && ey <= 20 && ey < 44) ||
                                 (r.secretS && std::abs(ex - midX) <= 12 && ey >= H - 20 && ey > 132) ||
                                 (r.secretW && std::abs(ey - midY) <= 12 && ex <= 20 && ex < 44) ||
                                 (r.secretE && std::abs(ey - midY) <= 12 && ex >= W - 20 && ex > 132);
                if (hitSecret && tryOpenAdjacentSecretWall(ex, ey)) triggerShake(100, 3);
            }
        }
        s_beamDrainAccumMs += W_DT;
        while (s_beamDrainAccumMs >= 100) {
            s_beamDrainAccumMs -= 100;
            if (wConsumeUse(s_player.activeSlot)) {
                s_beamActive = false;
                break;
            }
        }
    } else if (w && holding && w->style == WStyle::flamethrower) {
        flameOn = true;
        netBroadcastHeldAttack(W_DT);
        fx32 c = fxCos(s_player.aimAngle), s = fxSin(s_player.aimAngle);
        int maxReach = wRayReach(r, px, py, c, s, w->range, 4);
        s_flameFxAccumMs += W_DT;
        if (s_flameFxAccumMs >= 38) {
            s_flameFxAccumMs = 0;
            for (int i = 0; i < 2; i++) {
                int16_t a = (int16_t)(s_player.aimAngle + wRandRange(-1830, 1830)); // +/-0.2 rad
                int travel = std::max(12, (maxReach * wRandRange(75, 100)) / 100);
                int x0 = px + toInt(fxCos(a) * 8), y0 = py + toInt(fxSin(a) * 8);
                wSpawnFlame(x0, y0, px + toInt(fxCos(a) * travel), py + toInt(fxSin(a) * travel), wRandRange(200, 310), (uint8_t)i, kFireColors[wRand() & 3]);
            }
        }
        int hits[MAX_ROOM_ENEMIES];
        int hitN = 0;
        for (int i = 0; i < r.enemyCount; i++) {
            auto& e = r.enemies[i];
            if (!e.alive) continue;
            int dx = e.x - px, dy = e.y - py;
            int along = (dx * c + dy * s) >> FX_SHIFT;
            int pad = e.isBoss ? 14 : 9;
            if (along < 0 || along > maxReach + pad) continue;
            int perp = (-s * dx + c * dy) >> FX_SHIFT;
            if (perp < 0) perp = -perp;
            int halfWidth = (e.isBoss ? 18 : 13) + (along * 8) / w->range;
            if (perp <= halfWidth) {
                e.burnMs = 3000;
                hits[hitN++] = i;
            }
        }
        if (hitN > 0) {
            s_flameDmgTickMs += W_DT;
            if (s_flameDmgTickMs >= 250) {
                s_flameDmgTickMs -= 250;
                for (int k = 0; k < hitN; k++) {
                    if (r.enemies[hits[k]].alive) wDamage(r, r.enemies[hits[k]], w->damageQ4);
                }
            }
        } else {
            s_flameDmgTickMs = 150;
        }
        s_flameDrainMs += W_DT;
        while (s_flameDrainMs >= 100) {
            s_flameDrainMs -= 100;
            if (wConsumeUse(s_player.activeSlot)) break;
        }
    }
    if (!s_beamActive) {
        s_beamDamageTickMs = 0;
        s_beamDrainAccumMs = 0;
    }
    if (!flameOn) {
        s_flameDmgTickMs = 0;
        s_flameFxAccumMs = 0;
    }
    g_audio.setFlamethrowerActive(flameOn);
}

// --- rendering ------------------------------------------------------------------------------------
void wRenderBolt(const WBolt& b, int camX, int camY, int& budget) {
    if (b.ms < 100 && (s_frame & 1)) return;
    int dx = b.x2 - b.x1, dy = b.y2 - b.y1;
    int16_t boltAng = fxAtan2(dy, dx);
    fx32 nx = fxCos((int16_t)(boltAng + BRAD_FULL / 4)), ny = fxSin((int16_t)(boltAng + BRAD_FULL / 4));
    int ptsX[6], ptsY[6];
    ptsX[0] = b.x1; ptsY[0] = b.y1;
    ptsX[5] = b.x2; ptsY[5] = b.y2;
    for (int i = 1; i < 5; i++) {
        uint32_t h = (b.seed ^ (uint32_t)(i * 2654435761u)) * 2246822519u;
        int jitter = (int)((h >> 8) % 11u) - 5;
        ptsX[i] = b.x1 + (dx * i) / 5 + toInt(nx * jitter);
        ptsY[i] = b.y1 + (dy * i) / 5 + toInt(ny * jitter);
    }
    for (int seg = 0; seg < 5; seg++) {
        int x0 = ptsX[seg], y0 = ptsY[seg], x1 = ptsX[seg + 1], y1 = ptsY[seg + 1];
        int16_t sa = fxAtan2(y1 - y0, x1 - x0);
        int segLen = iSqrt32((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
        int n = std::max(1, (segLen + 15) / 16);
        for (int sub = 0; sub < n && budget > 1; sub++, budget -= 2) {
            int bx = x0 + ((x1 - x0) * (sub * 2 + 1)) / (n * 2);
            int by = y0 + ((y1 - y0) * (sub * 2 + 1)) / (n * 2);
            Gfx::g_renderer.drawTopBeamLine(bx - camX, by - camY, sa, 0x6ef3ff);
        }
    }
}

// Haunter's Eye laser between two screen points
void wDrawLaser(int x0, int y0, int x1, int y1) {
    const int dx = x1 - x0, dy = y1 - y0;
    const int16_t ang = fxAtan2(toFx(dy), toFx(dx));
    const int steps = std::max(1, (iSqrt32(dx * dx + dy * dy) + 9) / 10);
    for (int s = 1; s <= steps; s++) Gfx::g_renderer.drawTopLaserSeg(x0 + (dx * s) / steps, y0 + (dy * s) / steps, ang);
    Gfx::g_renderer.drawTopLaserFlare(x1, y1);
}

// Echo Dagger: 3 staggered 45-deg sonic wave ripple arcs expanding 14px -> 88px over 480ms (Cubic.Out)
void wDrawEchoWaves(int ox, int oy, int16_t angle, int elapsedAll) {
    const int sparkSpr = wProjSpr("particle_spark");
    const int shardSpr = wProjSpr("proj_shard");
    for (int ring = 0; ring < 3; ring++) {
        int rt = elapsedAll - ring * 90;
        if (rt < 0 || rt >= 480) continue;
        int u = (rt * 256) / 480;
        int inv = 256 - u;
        int ease = 256 - (((inv * inv) >> 8) * inv) / 256; // Cubic.Out
        int rad = 14 + (74 * ease) / 256;
        for (int k = -4; k <= 4; k++) {
            int16_t a = (int16_t)(angle + k * 512); // +/- 22.5 deg (45 deg total arc)
            int rx0 = ox + toInt(fxCos(a) * rad);
            int ry0 = oy + toInt(fxSin(a) * rad);
            Gfx::g_renderer.drawTopProj(rx0, ry0, (k & 1) ? sparkSpr : shardSpr, (int16_t)(a + BRAD_FULL / 4), true);
        }
    }
}

// Cloudbreaker growing tremor circle (drawn beneath entities)
void wDrawTremorStep(const CloudbreakerStep& cb, int camX, int camY) {
    if (!cb.active || cb.lifeMs <= 0) return;
    int t = 280 - cb.lifeMs;
    int u = (t * 256) / 280;
    int inv = 256 - u;
    int ease = 256 - (inv * inv) / 256; // Quad.easeOut
    int scale256 = 256 + (141 * ease) / 256; // 1.0x -> 1.55x
    Gfx::g_renderer.drawTopTremorCircle(cb.x - camX, cb.y - camY, scale256);
}

// Prism wand beam from (px, py): a faint aim line while charging, then the laser
void wDrawPrism(const PrismBeam& b, int px, int py, int camX, int camY) {
    RoomData& rm = curRoom();
    fx32 c = fxCos(b.angle), s = fxSin(b.angle);
    int len = wRayReach(rm, px, py, c, s, b.range, 3);
    bool charging = b.chargeMs > 0;
    int step = charging ? 24 : 12;
    int spr = wProjSpr(charging ? "particle_spark" : "proj_shard");
    for (int d = 8; d <= len; d += step) {
        Gfx::g_renderer.drawTopProj(px + toInt(c * d) - camX, py + toInt(s * d) - camY, spr, b.angle, !charging, 1);
    }
    if (charging) Gfx::g_renderer.drawTopProj(px + toInt(c * 8) - camX, py + toInt(s * 8) - camY, wProjSpr("particle_star"), 0, false, 1, (b.chargeMs > 250));
}

void renderWeaponFx(int camX, int camY, int px, int py) {
    int budget = 60;
    for (const auto& b : s_wBolts) {
        if (b.active) wRenderBolt(b, camX, camY, budget);
    }
    for (const auto& f : s_flames) {
        if (!f.active) continue;
        int t = ((f.maxLife - f.life) * 256) / f.maxLife;
        int inv = 256 - t;
        int ease = 256 - (inv * inv) / 256; // Quad.Out
        int x = f.x0 + ((f.x1 - f.x0) * ease) / 256;
        int y = f.y0 + ((f.y1 - f.y0) * ease) / 256;
        if (!particleVisible(f.life, f.maxLife, (int)(&f - s_flames))) continue;
        Gfx::g_renderer.drawTopParticle(x - camX, y - camY, f.kind != 0, f.color, t > 128);
    }
    if (s_shockRingMs > 0) {
        int elapsed = 210 - s_shockRingMs;
        int u = (elapsed * 256) / 210;
        int inv = 256 - u;
        int ease = 256 - (((inv * inv) >> 8) * inv) / 256; // Cubic.Out
        int rad = 8 + (30 * ease) / 256;
        for (int k = 0; k < 8; k++) {
            int16_t a = (int16_t)((k * BRAD_FULL) / 8);
            Gfx::g_renderer.drawTopProj(s_shockRingX - camX + toInt(fxCos(a) * rad), s_shockRingY - camY + toInt(fxSin(a) * rad), wProjSpr("particle_spark"), 0, false, 0);
        }
    }
    for (const auto& b : s_prisms) {
        if (b.active) wDrawPrism(b, px, py, camX, camY);
    }
}
} // namespace

static void weaponsResetState() {
    for (auto& b : s_wBolts) b.active = false;
    for (auto& w : s_whipPulls) w.active = false;
    for (auto& p : s_prisms) p.active = false;
    for (auto& f : s_flames) f.active = false;
    s_flameFxAccumMs = s_flameDmgTickMs = s_flameDrainMs = s_burnFxAccumMs = 0;
    s_shockRingMs = 0;
    s_axeImpactMs = 0;
    s_cbConsumed = false;
    s_cbStepSeq = 0;
}

#undef wRand
#undef wRandRange
