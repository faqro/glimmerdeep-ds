// Regular enemy AI, enemy projectiles, damageEnemy/killEnemy and room spawn init.
// Textually included by game_scene.cpp (shares its file-local statics). Port of Phaser GameScene:
// updateEnemies, createEnemyProjectile, damageEnemy, killEnemy, spawnEnemySporeBurst, enemy side of updateProjectiles.
// Bosses are handled by bossUpdate(); everything else (status ticks, contact damage, AI, drops) lives here.

static constexpr bool eStreq(const char* a, const char* b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static constexpr int EI(const char* s) {
    for (int i = 0; i < (int)Data::ENEMIES.size(); i++) if (eStreq(Data::ENEMIES[i].id, s)) return i;
    return -1;
}
static constexpr int16_t RB(double rad) {
    double v = rad * 5215.18917;
    return (int16_t)(int)(v < 0 ? v - 0.5 : v + 0.5);
}
static constexpr int32_t PHK(double radPerMs) { return (int32_t)(radPerMs * 5215.18917 * 256.0); }

static constexpr int EN_BODY = 6; // collision half-extent (px) used against solid tiles
static uint32_t s_eTimeMs = 0;
static int s_eDt = 17;
static uint32_t s_eRng = 0x2545F491u;
static bool s_hasBuzzingEnemy = false;
static int s_testWaveCount = 4;
static int s_testSpawnCooldownMs = 0;

static uint32_t eRand() {
    s_eRng ^= s_eRng << 13;
    s_eRng ^= s_eRng >> 17;
    s_eRng ^= s_eRng << 5;
    return s_eRng;
}
static int eRandRange(int a, int b) { return a + (int)(eRand() % (uint32_t)(b - a + 1)); }
static int16_t eRandAngle() { return (int16_t)(eRand() & 0x7FFF); }
static int16_t ePhase(int32_t k, int32_t offsetBrad = 0) {
    return (int16_t)(((int64_t)s_eTimeMs * k >> 8) + offsetBrad);
}

static int enemyIndexOf(const EnemySpawn& e) {
    const auto* d = Data::findEnemy(e.defId);
    return d ? (int)(d - &Data::ENEMIES[0]) : -1;
}
static int enemyDamageOf(const Data::EnemyDef& d) {
    return d.damage + (s_floor.modifier == Data::LevelModifierId::greedy_shadows ? 1 : 0);
}
static int32_t enemySpeedQ(const Data::EnemyDef& d) {
    int32_t q = d.speed * FX_ONE;
    if (s_floor.modifier == Data::LevelModifierId::mischievous_spirits) q = (q * 115) / 100;
    else if (s_floor.modifier == Data::LevelModifierId::sleepy_night) q = (q * 85) / 100;
    return q;
}
static uint32_t enemyProjColor(int di) {
    switch (di) {
        case EI("tiny_moth"): case EI("velvet_moth"): return 0xf49ac1;
        case EI("glimmer_eye"): return 0xb8a1ff;
        case EI("wisp_bat"): case EI("echo_wisp"): return 0x6ef3ff;
        case EI("puffcap"): case EI("rot_moth"): return 0x9ef01a;
        case EI("spore_spirit"): case EI("glow_toadstool"): return 0x66ffd9;
        case EI("acid_blob"): case EI("brine_wraith"): return 0xa6ff4d;
        case EI("corrupted_flower"): return 0xff75c3;
        case EI("voidling"): case EI("shadow_mote"): return 0xff47b6;
        case EI("spore_eye"): return 0x34d399;
        case EI("porcelain_mask"): return 0xffd275;
        case EI("abyss_watcher"): return 0xc084fc;
        default: return 0xffffff;
    }
}

static int16_t projSpr(const char* key) {
    return (int16_t)(Assets::findProjSprite(key) - Assets::PROJ_BASE);
}

struct EProj {
    const char* tex = "proj_orb";
    int scalePct = 100;
    int life = 2600;
    int bounces = 0;
    bool homing = false;
    int spin = 0;        // Phaser spinSpeed * 1000
    bool rot = false;
    int wobAmp10 = 0;    // wobbleAmp * 10
    int wobFreq = 0;     // wobbleFreq (rad/ms) * 10000
    int accel = 0;
    int curve1000 = 0;
    bool spore = false;
    bool slime = false;
    int fx = -1;         // StatusEffectId
    int fxMs = 0;
};

static void spawnEnemyProj(int shooterIdx, int x, int y, int16_t ang, int speed, int dmg, uint32_t color, bool burns, const EProj& o) {
    g_audio.playSfx(SfxId::enemy_shoot);
    for (auto& pr : s_projs) {
        if (pr.active) continue;
        pr = Projectile{};
        pr.active = true;
        pr.fromPlayer = false;
        pr.xFx = toFx(x);
        pr.yFx = toFx(y);
        fx32 stepFx = (FX_ONE * speed) / 60;
        pr.vxFx = fxMul(fxCos(ang), stepFx);
        pr.vyFx = fxMul(fxSin(ang), stepFx);
        pr.damage = (int16_t)dmg;
        pr.lifeMs = (int16_t)((o.life * 96) / 100); // DS frame is 16ms vs 16.67ms real
        pr.bounces = (int16_t)o.bounces;
        pr.homing = o.homing;
        pr.shooterIdx = (int8_t)shooterIdx;
        pr.burns = burns;
        pr.sporeBurst = o.spore;
        pr.slimeSplatter = o.slime;
        pr.rotToVel = o.rot;
        pr.spinQ = (int16_t)o.spin;
        pr.wobbleAmpQ = (int16_t)o.wobAmp10;
        pr.wobbleFreq16 = (int16_t)((o.wobFreq * 8344) / 1000);
        pr.accel = (int16_t)o.accel;
        pr.curveQ = (int16_t)o.curve1000;
        pr.inflictFx = (uint8_t)(o.fx >= 0 ? o.fx + 1 : 0);
        pr.inflictMs = (int16_t)o.fxMs;
        pr.scale256 = (int16_t)((256 * o.scalePct) / 100);
        pr.tint24 = color;
        pr.projSpriteIdx = projSpr(o.tex);
        pr.angle = o.rot ? ang : 0;
        pr.startX = (int16_t)x;
        pr.startY = (int16_t)y;
        return;
    }
}

static void spawnEnemySporeBurst(int x, int y, int damage, uint32_t color) {
    spawnBurst(x, y, color, 5);
    int16_t base = eRandAngle();
    for (int k = 0; k < 3; k++) {
        EProj o; o.tex = "proj_spore"; o.scalePct = 78; o.life = 650; o.spin = 250;
        spawnEnemyProj(-1, x, y, (int16_t)(base + (BRAD_FULL * k) / 3), 95, damage, color, false, o);
    }
}

static void enemyAddPlayerStatus(Data::StatusEffectId id, int ms) {
    Game::addStatus(s_player, id, ms);
}

ITCM_CODE static bool enemyBoxFree(const RoomData& r, fx32 cx, fx32 cy) {
    int x = toInt(cx), y = toInt(cy);
    return !isTileSolid(r, (x - EN_BODY) / TILE_SIZE, (y - EN_BODY) / TILE_SIZE) &&
           !isTileSolid(r, (x + EN_BODY) / TILE_SIZE, (y - EN_BODY) / TILE_SIZE) &&
           !isTileSolid(r, (x - EN_BODY) / TILE_SIZE, (y + EN_BODY) / TILE_SIZE) &&
           !isTileSolid(r, (x + EN_BODY) / TILE_SIZE, (y + EN_BODY) / TILE_SIZE);
}

// Instant displacement (knockback / sonic wave): each axis only moves if the enemy's whole body still fits. Enemies already overlapping a
// wall are treated as "stuck" by enemyIntegrate and walk freely, so shoving one into the wall rim lets it escape out of the map.
static void enemyShove(const RoomData& r, EnemySpawn& e, int nx, int ny) {
    if (enemyBoxFree(r, toFx(nx), e.yFx)) { e.xFx = toFx(nx); e.x = (int16_t)nx; }
    if (enemyBoxFree(r, e.xFx, toFx(ny))) { e.yFx = toFx(ny); e.y = (int16_t)ny; }
}

ITCM_CODE static void enemyIntegrate(RoomData& r, EnemySpawn& e, int dt) {
    e.blockedMove = false;
    if (e.velXQ == 0 && e.velYQ == 0) return;
    fx32 nx = e.xFx + (fx32)((e.velXQ * dt) / 1000); // |velQ| stays far below 2^27, so the product fits 32 bits
    fx32 ny = e.yFx + (fx32)((e.velYQ * dt) / 1000);
    bool stuck = !enemyBoxFree(r, e.xFx, e.yFx);
    if (r.isTestRoom && nx < toFx(21 * TILE_SIZE + 8)) nx = toFx(21 * TILE_SIZE + 8);
    if (nx != e.xFx) {
        if (stuck || enemyBoxFree(r, nx, e.yFx)) e.xFx = nx; else e.blockedMove = true;
    }
    if (ny != e.yFx) {
        if (stuck || enemyBoxFree(r, e.xFx, ny)) e.yFx = ny; else e.blockedMove = true;
    }
    int maxX = r.widthTiles * TILE_SIZE - 8, maxY = r.heightTiles * TILE_SIZE - 8;
    if (e.xFx < toFx(8)) e.xFx = toFx(8);
    if (e.xFx > toFx(maxX)) e.xFx = toFx(maxX);
    if (e.yFx < toFx(8)) e.yFx = toFx(8);
    if (e.yFx > toFx(maxY)) e.yFx = toFx(maxY);
    e.x = (int16_t)toInt(e.xFx);
    e.y = (int16_t)toInt(e.yFx);
}

static void enemySetVel(EnemySpawn& e, int16_t ang, int32_t spdQ) {
    e.velXQ = fxMul(fxCos(ang), spdQ);
    e.velYQ = fxMul(fxSin(ang), spdQ);
}
// v * pm / 1000 (truncating) without a 64-bit division: split v = 1000 q + r, exact for every sign/range that fits 32 bits
static int32_t pmul(int32_t v, int pm) { return (v / 1000) * pm + ((v % 1000) * pm) / 1000; }

static void enemyInitRuntime(EnemySpawn& e, int idx) {
    s_eRng ^= (uint32_t)(s_frame * 2654435761u) | 1u;
    e.aiCdMs = (int16_t)eRandRange(300, 900);
    e.windupMs = e.dashingMs = e.telegraphMs = e.repositionMs = 0;
    e.frostSlowMs = e.slowFxMs = e.burnFxMs = e.oozeTrailMs = e.burstTimerMs = 0;
    e.dashVxQ = e.dashVyQ = e.velXQ = e.velYQ = 0;
    e.repositionDir = 0;
    e.blockedShots = e.burstLeft = e.attackPhase = 0;
    e.dashRingOnEnd = false;
    e.blockedMove = false;
    e.uidCh = (uint8_t)('0' + (idx % 10));
    e.hitFlashMs = 0;
    e.slowMs = e.windSlowMs = 0;
    e.burnMs = e.burnTickMs = 0;
    e.bubbledMs = 0;
    e.timeFrozenMs = 0;
    e.bubbleDriftVxFx = e.bubbleDriftVyFx = 0;
    e.frozenMs = 0;
    e.iceHits = 0;
    e.flipX = false;
}

static void enemyPopBubble(EnemySpawn& e) {
    e.bubbledMs = 0;
    e.bubbleDriftVxFx = 0;
    e.bubbleDriftVyFx = 0;
    g_audio.playSfx(SfxId::bubble_pop);
    spawnBurst(e.x, e.y, 0x6ef3ff, 6);
}

static void enemyShatterIce(EnemySpawn& e) {
    e.frozenMs = 0;
    e.iceHits = 0;
    spawnBurst(e.x, e.y, 0xbae6fd, 8);
}

static void enemyAddLoot(RoomData& r, LootKind kind, int x, int y, const char* itemId, int amount) {
    LootSpawn ls = { kind, (int16_t)x, (int16_t)y, itemId, (int16_t)amount, false };
    for (int i = 0; i < r.lootCount; i++) {
        if (r.loot[i].collected && r.loot[i].kind != LootKind::chest) { r.loot[i] = ls; netTagLoot(r, i); return; }
    }
    if (r.lootCount < MAX_ROOM_LOOT) {
        int slot = r.lootCount++;
        r.loot[slot] = ls;
        netTagLoot(r, slot);
    }
}

static const char* enemyRollItem() {
    SeededRandom rng(s_eRng ^ (uint32_t)(s_frame * 2246822519u) ^ (uint32_t)s_eTimeMs);
    return rollRandomItemId(rng, true);
}

static void killEnemy(RoomData& r, EnemySpawn& e) {
    int ex = e.x, ey = e.y;
    e.alive = false;
    e.hp = 0;
    s_player.kills++;
    Ach::unlock(Ach::FIRST_BLOOD);
    if (e.isBoss) Ach::unlock(Ach::BOSS_SLAYER);
    spawnBurst(ex, ey, 0xffe066, 10);

    if (e.isBoss) {
        bossOnDeath(r, e);
        return;
    }

    const auto* def = Data::findEnemy(e.defId);
    int di = def ? (int)(def - &Data::ENEMIES[0]) : -1;
    if (di == EI("ooze_ling")) {
        spawnSlimeSplatter(ex, ey, true);
        for (int k = 0; k < 2; k++) {
            EProj o; o.tex = "proj_glob"; o.scalePct = 80; o.life = 650; o.spin = 400;
            spawnEnemyProj(-1, ex, ey, eRandAngle(), 85, enemyDamageOf(*def), 0xa6ff4d, false, o);
        }
    } else if (di == EI("clockwork_tick")) {
        for (int k = 0; k < 4; k++) {
            EProj o; o.tex = "proj_gear"; o.scalePct = 85; o.life = 900; o.spin = 650;
            spawnEnemyProj(-1, ex, ey, (int16_t)(RB(0.785398) + (BRAD_FULL * k) / 4), 115, enemyDamageOf(*def), 0xffd275, false, o);
        }
    }

    int baseShard = def ? def->shardDrop : 2;
    int bonus = (s_floor.modifier == Data::LevelModifierId::greedy_shadows) ? 1 : 0;
    int shardAmount = (baseShard > 0) ? scaleShardAmount(baseShard + bonus) : 0;
    if (shardAmount > 0) enemyAddLoot(r, LootKind::shard, ex, ey, nullptr, shardAmount);
    if ((eRand() % 100) < (def ? Data::heartDropPercent(def->id) : 18)) enemyAddLoot(r, LootKind::heart, ex + 8, ey, nullptr, 1);
    if (e.isElite) {
        triggerArtifacts(Data::ArtifactTrigger::elite_kill);
        enemyAddLoot(r, LootKind::item, ex - 10, ey, enemyRollItem(), 1);
    }
}

// Boss fights on floors 1-6: every 7 s a common item drops if (items on the floor + items held) < 4 (Phaser updateBossSupplyDrops).
static void updateBossSupplyDrops(RoomData& r, int dt) {
    bool bossAlive = false;
    for (int i = 0; i < r.enemyCount; i++) {
        if (r.enemies[i].alive && r.enemies[i].isBoss) bossAlive = true;
    }
    if (r.type != RoomType::boss || s_floor.levelIndex > 5 || r.bossDefeated || !bossAlive || s_isTutorial) {
        s_bossSupplyMs = 0;
        return;
    }
    s_bossSupplyMs += dt;
    if (s_bossSupplyMs < 7000) return;
    s_bossSupplyMs -= 7000;
    int total = 0;
    for (int i = 0; i < r.lootCount; i++) {
        if (!r.loot[i].collected && r.loot[i].kind == LootKind::item) total++;
    }
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        if (!s_player.inventory[i].empty()) total++;
    }
    total += netCountRemoteHeldItems();
    if (total >= 4) return;
    SeededRandom rng(s_eRng ^ (uint32_t)(s_frame * 2246822519u) ^ (uint32_t)s_eTimeMs);
    const int x = 40 + (int)(eRand() % 97u);
    const int y = 40 + (int)(eRand() % 97u);
    enemyAddLoot(r, LootKind::item, x, y, rollBossSupplyItemId(rng), 1);
    g_audio.playSfx(SfxId::pickup);
}

static void damageEnemy(RoomData& r, EnemySpawn& e, int dmgQ4, int16_t knockAng, bool melee) {
    if (!e.alive) return;
    if (e.spawnInMs > 0) return;
    if (netRedirectEnemyDamage(r, e, dmgQ4, knockAng)) return;
    if (melee) {
        if (e.bubbledMs > 0) enemyPopBubble(e);
        if (e.frozenMs > 0) {
            e.iceHits++;
            if (e.iceHits >= 2) enemyShatterIce(e);
            else spawnBurst(e.x, e.y, 0xbae6fd, 5);
        }
    }
    e.hitFlashMs = 120;
    g_audio.playSfx(SfxId::hit);
    spawnBurst(e.x, e.y, 0xf49ac1, 4);
    e.hp -= (int16_t)dmgQ4;
    if (knockAng >= 0 && !e.isBoss) {
        int minX = r.isTestRoom ? (21 * TILE_SIZE + 8) : 22;
        int maxX = r.widthTiles * TILE_SIZE - 22, maxY = r.heightTiles * TILE_SIZE - 22;
        enemyShove(r, e, clampInt(e.x + toInt(fxCos(knockAng) * 14), minX, maxX < minX ? minX : maxX),
                   clampInt(e.y + toInt(fxSin(knockAng) * 14), 22, maxY < 22 ? 22 : maxY));
    }
    if (e.hp <= 0) killEnemy(r, e);
}

// ---------------------------------------------------------------------------------------------
// Enemy projectiles (enemy side of Phaser updateProjectiles / tryEnemyProjectileHitLocal)
// ---------------------------------------------------------------------------------------------

static void enemyProjExpire(Projectile& pr) {
    int x = toInt(pr.xFx), y = toInt(pr.yFx);
    if (pr.sporeBurst) spawnEnemySporeBurst(x, y, pr.damage, pr.tint24);
    else if (pr.slimeSplatter) spawnSlimeSplatter(x, y, true);
}

static void enemyProjBlockedByWall(RoomData& r, const Projectile& pr, int tx, int ty) {
    if (pr.shooterIdx < 0 || pr.shooterIdx >= r.enemyCount) return;
    if (tx <= 0 || ty <= 0 || tx >= r.widthTiles - 1 || ty >= r.heightTiles - 1) return;
    auto& sh = r.enemies[pr.shooterIdx];
    if (!sh.alive || sh.isBoss) return;
    sh.blockedShots++;
    if (sh.blockedShots >= 2) {
        sh.blockedShots = 0;
        sh.repositionMs = 1600;
        if (sh.repositionDir == 0) sh.repositionDir = (eRand() & 1) ? 1 : -1;
    }
}

static void enemyProjContact(Projectile& pr, RoomData& r, int px, int py);

ITCM_CODE static void updateEnemyProjectile(Projectile& pr, RoomData& r) {
    int dt = s_eDt;
    if (pr.bubbled) return;

    if (pr.homing) {
        int dx = toInt(s_player.xFx) - toInt(pr.xFx), dy = toInt(s_player.yFx) - toInt(pr.yFx);
        int32_t spd = iSqrt32((pr.vxFx >> 4) * (pr.vxFx >> 4) + (pr.vyFx >> 4) * (pr.vyFx >> 4)) << 4;
        if (spd == 0) spd = (FX_ONE * 95) / 60;
        int16_t ta = fxAtan2(dy, dx);
        pr.vxFx += ((fxMul(fxCos(ta), spd) - pr.vxFx) * 35) / 1000;
        pr.vyFx += ((fxMul(fxSin(ta), spd) - pr.vyFx) * 35) / 1000;
    }
    if (pr.accel != 0) {
        int32_t spd = iSqrt32((pr.vxFx >> 4) * (pr.vxFx >> 4) + (pr.vyFx >> 4) * (pr.vyFx >> 4)) << 4;
        if (spd > 0 && spd < (FX_ONE * 175) / 60) {
            int32_t add = (FX_ONE * pr.accel * dt) / 60000;
            pr.vxFx = div32(pr.vxFx * (spd + add), spd);
            pr.vyFx = div32(pr.vyFx * (spd + add), spd);
        }
    }
    if (pr.curveQ != 0) {
        int16_t rot = (int16_t)(((int32_t)pr.curveQ * dt * 5215) / 1000000);
        fx32 c = fxCos(rot), s = fxSin(rot);
        fx32 nvx = fxMul(pr.vxFx, c) - fxMul(pr.vyFx, s);
        fx32 nvy = fxMul(pr.vxFx, s) + fxMul(pr.vyFx, c);
        pr.vxFx = nvx;
        pr.vyFx = nvy;
    }
    if (pr.wobbleAmpQ != 0) {
        pr.wobblePhase16 += (int32_t)pr.wobbleFreq16 * dt;
        int16_t ph = (int16_t)(pr.wobblePhase16 >> 4);
        int32_t spd = iSqrt32((pr.vxFx >> 4) * (pr.vxFx >> 4) + (pr.vyFx >> 4) * (pr.vyFx >> 4)) << 4;
        if (spd == 0) spd = 1;
        fx32 perpX = div32(-pr.vyFx * FX_ONE, spd);
        fx32 perpY = div32(pr.vxFx * FX_ONE, spd);
        fx32 off = (fx32)((fxCos(ph) * pr.wobbleAmpQ * dt) / (10 * 1667 / 100));
        pr.xFx += fxMul(perpX, off);
        pr.yFx += fxMul(perpY, off);
    }
    if (pr.spinQ != 0) {
        pr.angle = (int16_t)(pr.angle + (int16_t)(((int32_t)pr.spinQ * dt * 91) / 1000));
    } else if (pr.rotToVel && (pr.vxFx != 0 || pr.vyFx != 0)) {
        pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
    }

    fx32 prevX = pr.xFx, prevY = pr.yFx;
    pr.xFx += warpVel(pr.vxFx);
    pr.yFx += warpVel(pr.vyFx);
    int px = toInt(pr.xFx), py = toInt(pr.yFx);
    int tx = px / TILE_SIZE, ty = py / TILE_SIZE;
    if (px < 0 || py < 0 || isTileSolid(r, tx, ty)) {
        int prevTx = toInt(prevX) / TILE_SIZE, prevTy = toInt(prevY) / TILE_SIZE;
        if (pr.bounces > 0) {
            bool hitX = (prevTx != tx) && isTileSolid(r, tx, prevTy);
            bool hitY = (prevTy != ty) && isTileSolid(r, prevTx, ty);
            if (!hitX && !hitY) { hitX = true; hitY = true; }
            if (hitX) { pr.vxFx = -pr.vxFx; pr.xFx = prevX; }
            if (hitY) { pr.vyFx = -pr.vyFx; pr.yFx = prevY; }
            pr.bounces--;
            if (pr.rotToVel) pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
            return;
        }
        enemyProjBlockedByWall(r, pr, tx, ty);
        int hx = toInt(prevX), hy = toInt(prevY);
        pr.active = false;
        if (pr.sporeBurst) {
            spawnEnemySporeBurst(hx, hy, pr.damage, pr.tint24);
        } else {
            if (pr.slimeSplatter) spawnSlimeSplatter(hx, hy, true);
            spawnBurst(hx, hy, pr.tint24 ? pr.tint24 : 0xffffff, 3);
        }
        return;
    }

    enemyProjContact(pr, r, px, py);
}

// Player / skeleton contact for an enemy projectile at (px, py); also used while the projectile hangs time-frozen
static void enemyProjContact(Projectile& pr, RoomData& r, int px, int py) {
    int plx = toInt(s_player.xFx), ply = toInt(s_player.yFx);
    int distSq = iDistSq(plx - px, ply - py);
    if (s_player.statuses[(int)Data::StatusEffectId::starward].remainingMs > 0 && distSq < 15 * 15) {
        pr.fromPlayer = true;
        pr.vxFx = (pr.vxFx * -145) / 100;
        pr.vyFx = (pr.vyFx * -145) / 100;
        pr.lifeMs = (int16_t)((1400 * 96) / 100);
        pr.damage = (int16_t)(pr.damage * 4);
        pr.tint24 = 0x6ef3ff;
        pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
        spawnBurst(px, py, 0x6ef3ff, 4);
        g_audio.playSfx(SfxId::swing);
        return;
    }
    if (distSq < 10 * 10) {
        if (pr.shooterIdx >= 0 && pr.shooterIdx < r.enemyCount) r.enemies[pr.shooterIdx].blockedShots = 0;
        if (pr.inflictFx) enemyAddPlayerStatus((Data::StatusEffectId)(pr.inflictFx - 1), pr.inflictMs > 0 ? pr.inflictMs : 2500);
        if (pr.slimeSplatter) spawnSlimeSplatter(px, py, true);
        if (pr.sporeBurst) spawnEnemySporeBurst(px, py, pr.damage, pr.tint24);
        pr.active = false;
        damagePlayer(pr.damage, false, true);
        return;
    }
    for (auto& sk : s_skeletons) {
        if (!sk.active) continue;
        if (iDistSq(toInt(sk.xFx) - px, toInt(sk.yFx) - py) < 9 * 9) {
            pr.active = false;
            damageSkeleton(sk, pr.damage);
            return;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Enemy AI
// ---------------------------------------------------------------------------------------------

static void enemyFire(RoomData& r, int idx, const Data::EnemyDef& def, int di, int16_t ang, int dmg) {
    EnemySpawn& e = r.enemies[idx];
    uint32_t col = enemyProjColor(di);
    auto shoot = [&](int16_t a, int speed, const EProj& o, bool burns = false) {
        spawnEnemyProj(idx, e.x, e.y, a, speed, dmg, col, burns, o);
    };
    switch (di) {
        case EI("tiny_moth"): case EI("glimmer_eye"): case EI("puffcap"): {
            if (di == EI("puffcap")) g_audio.playSfx(SfxId::spore_poof);
            EProj o;
            shoot(ang, 115, o);
        } break;
        case EI("wisp_bat"): {
            EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1800;
            shoot(ang, 145, o);
            e.burstLeft = 1;
            e.burstTimerMs = 160;
        } break;
        case EI("echo_wisp"): {
            for (double off : { -0.22, 0.22 }) {
                EProj o; o.tex = "proj_shard"; o.rot = true; o.bounces = 1; o.life = 2200;
                shoot((int16_t)(ang + RB(off)), 120, o);
            }
        } break;
        case EI("spore_spirit"): {
            g_audio.playSfx(SfxId::spore_poof);
            EProj o; o.tex = "proj_spore"; o.wobAmp10 = 14; o.wobFreq = 120; o.spin = 200;
            o.fx = (int)Data::StatusEffectId::sluggish; o.fxMs = 2000;
            shoot(ang, 105, o);
        } break;
        case EI("glow_toadstool"): {
            g_audio.playSfx(SfxId::spore_poof);
            EProj o; o.tex = "proj_spore"; o.scalePct = 125; o.life = 1100; o.spin = 180; o.spore = true;
            shoot(ang, 75, o);
        } break;
        case EI("rot_moth"): {
            g_audio.playSfx(SfxId::spore_poof);
            for (double off : { -0.28, 0.0, 0.28 }) {
                EProj o; o.tex = "proj_spore"; o.spin = 250; o.life = 1800;
                o.fx = (int)Data::StatusEffectId::poisoned; o.fxMs = 3000;
                shoot((int16_t)(ang + RB(off)), 100, o);
            }
        } break;
        case EI("spore_eye"):
            e.telegraphMs = 280;
            break;
        case EI("corrupted_flower"): {
            e.attackPhase++;
            if (e.attackPhase % 2 == 1) {
                for (int k = 0; k < 5; k++) {
                    EProj o; o.tex = "proj_glob"; o.spin = 300; o.life = 2000;
                    shoot((int16_t)(ang + (BRAD_FULL * k) / 5), 100, o);
                }
            } else {
                for (double off : { -0.25, 0.0, 0.25 }) {
                    EProj o; o.tex = "proj_glob"; o.spin = 350; o.life = 2000;
                    shoot((int16_t)(ang + RB(off)), 120, o);
                }
            }
        } break;
        case EI("acid_blob"): {
            EProj o; o.tex = "proj_glob"; o.scalePct = 115; o.spin = 300; o.slime = true; o.life = 1700;
            shoot(ang, 105, o);
        } break;
        case EI("brine_wraith"): {
            EProj o; o.tex = "proj_glob"; o.homing = true; o.spin = 350; o.life = 2400;
            o.fx = (int)Data::StatusEffectId::fragile; o.fxMs = 3000;
            shoot(ang, 95, o);
        } break;
        case EI("porcelain_mask"): {
            for (double off : { -0.22, 0.22 }) {
                EProj o; o.tex = "proj_gear"; o.bounces = 1; o.spin = 500; o.life = 2100;
                shoot((int16_t)(ang + RB(off)), 125, o);
            }
        } break;
        case EI("velvet_moth"): {
            EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1800;
            shoot(ang, 135, o);
            e.burstLeft = 2;
            e.burstTimerMs = 130;
        } break;
        case EI("voidling"): {
            for (double off : { -0.24, 0.0, 0.24 }) {
                EProj o; o.tex = "proj_void_bolt"; o.rot = true; o.life = 2000;
                shoot((int16_t)(ang + RB(off)), 125, o, true);
            }
        } break;
        case EI("shadow_mote"): {
            EProj o; o.tex = "proj_shadow_wisp"; o.curve1000 = 550; o.spin = 450; o.life = 2200;
            o.fx = (int)Data::StatusEffectId::blinded; o.fxMs = 2000;
            shoot((int16_t)(ang - RB(0.3)), 115, o);
        } break;
        case EI("abyss_watcher"):
            e.telegraphMs = 350;
            break;
        default: {
            EProj o;
            shoot(ang, 115, o);
        } break;
    }
}

static void enemyStep(RoomData& r, int idx, int dt) {
    EnemySpawn& e = r.enemies[idx];
    const Data::EnemyDef* def = e.isBoss ? nullptr : Data::findEnemy(e.defId);
    int di = def ? (int)(def - &Data::ENEMIES[0]) : -1;
    bool wasMoving = (std::abs(e.velXQ) > 4 * FX_ONE || std::abs(e.velYQ) > 4 * FX_ONE);
    e.velXQ = 0;
    e.velYQ = 0;

    if (r.isTestRoom && e.xFx < toFx(21 * TILE_SIZE + 8)) { e.xFx = toFx(21 * TILE_SIZE + 8); e.x = (int16_t)toInt(e.xFx); }
    int plx = toInt(s_player.xFx), ply = toInt(s_player.yFx);

    if (e.hitFlashMs > 0) e.hitFlashMs -= dt;

    if (di == EI("tutorial_dummy")) return;

    if (e.burnMs > 0) {
        e.burnMs -= dt;
        e.burnTickMs += dt;
        if (e.burnTickMs >= 1000) {
            e.burnTickMs = 0;
            spawnBurst(e.x, e.y, 0xff6b35, 3);
            damageEnemy(r, e, 4);
            if (!e.alive) return;
        }
    } else {
        e.burnFxMs = 0;
        e.burnTickMs = 0;
    }

    if (e.isBoss) {
        bossUpdate(r, e, idx, dt, plx, ply);
        return;
    }
    if (!def) return;

    if (e.frozenMs > 0) {
        e.frozenMs -= dt;
        if (e.frozenMs <= 0) enemyShatterIce(e);
        else return;
    }

    if (e.bubbledMs > 0) {
        e.bubbledMs -= dt;
        if (e.bubbledMs <= 0) {
            enemyPopBubble(e);
        } else {
            e.velXQ = e.bubbleDriftVxFx * 60;
            e.velYQ = e.bubbleDriftVyFx * 60;
            return;
        }
    }

    if (e.timeFrozenMs > 0) {
        e.timeFrozenMs = (int16_t)std::max(0, e.timeFrozenMs - dt);
        return;
    }

    int pm = e.slowMs > 0 ? 500 : 1000;
    if (e.windSlowMs > 0) {
        e.windSlowMs -= dt;
        if (e.windSlowMs <= 0) e.windSlowMs = 0;
        else pm = (pm * 350) / 1000;
    }
    if (e.frostSlowMs > 0) {
        e.frostSlowMs -= dt;
        if (e.frostSlowMs <= 0) e.frostSlowMs = 0;
        else pm = (pm * 500) / 1000;
    }
    if (e.slowMs > 0) {
        e.slowMs -= dt;
        if (e.slowMs <= 0) {
            e.slowMs = 0;
            e.slowFxMs = 0;
        } else if (e.dashingMs > 0 || wasMoving) {
            e.slowFxMs += dt;
            if (e.slowFxMs >= 140) {
                e.slowFxMs = 0;
                spawnSlimeDropParticle(e.x, e.y);
            }
        }
    }

    int dx = plx - e.x, dy = ply - e.y;
    int dist = iSqrt32(iDistSq(dx, dy));
    int16_t angle = fxAtan2(dy, dx);
    int dmg = enemyDamageOf(*def);

    // Contact damage against the player
    if (iDistSq(dx, dy) < 12 * 12 && s_player.statuses[(int)Data::StatusEffectId::giant].remainingMs <= 0) {
        if (di == EI("mycelium_mite") && s_player.invulnMs <= 0 && s_player.dodgeMs <= 0) {
            enemyAddPlayerStatus(Data::StatusEffectId::poisoned, 2500);
            spawnBurst(plx, ply, 0x9ef01a, 4);
        }
        damagePlayer(dmg);
    }
    for (auto& sk : s_skeletons) {
        if (!sk.active || sk.hitFlashMs > 0) continue;
        if (iDistSq(e.x - toInt(sk.xFx), e.y - toInt(sk.yFx)) < 11 * 11) damageSkeleton(sk, dmg);
    }

    int32_t baseQ = enemySpeedQ(*def);

    // Windup / charge telegraph
    if (e.windupMs > 0) {
        e.windupMs -= dt;
        if (e.windupMs <= 0) {
            int dashMs = 340, dashSpd = 165;
            switch (di) {
                case EI("cave_crawler"): dashMs = 260; dashSpd = 195; break;
                case EI("haunted_armour"): dashMs = 340; dashSpd = 190; e.dashRingOnEnd = true; break;
                case EI("moss_hulk"): dashMs = 360; dashSpd = 150; e.dashRingOnEnd = true; break;
                case EI("pendulum_knight"): {
                    dashMs = 380; dashSpd = 185;
                    for (double off : { -0.35, 0.35 }) {
                        EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1400;
                        spawnEnemyProj(idx, e.x, e.y, (int16_t)(angle + RB(off)), 125, dmg, 0xffd275, false, o);
                    }
                } break;
                case EI("dread_knight"): {
                    dashMs = 360; dashSpd = 195;
                    int ranged = dmg - 2 > 1 ? dmg - 2 : 1;
                    for (double off : { -0.28, 0.0, 0.28 }) {
                        EProj o; o.tex = "proj_void_bolt"; o.rot = true; o.life = 1500;
                        spawnEnemyProj(idx, e.x, e.y, (int16_t)(angle + RB(off)), 145, ranged, 0xc084fc, false, o);
                    }
                } break;
                default: break;
            }
            e.dashingMs = (int16_t)dashMs;
            e.dashVxQ = pmul(fxMul(fxCos(angle), dashSpd * FX_ONE), pm);
            e.dashVyQ = pmul(fxMul(fxSin(angle), dashSpd * FX_ONE), pm);
        }
        return;
    }

    if (e.dashingMs > 0) {
        e.dashingMs -= dt;
        e.velXQ = e.dashVxQ;
        e.velYQ = e.dashVyQ;
        if (e.dashingMs <= 0 && e.dashRingOnEnd) {
            e.dashRingOnEnd = false;
            if (di == EI("haunted_armour")) {
                int16_t dashA = fxAtan2(e.dashVyQ, e.dashVxQ);
                for (int s = -1; s <= 1; s += 2) {
                    EProj o; o.tex = "proj_shard"; o.rot = true; o.life = 1300;
                    spawnEnemyProj(idx, e.x, e.y, (int16_t)(dashA + s * BRAD_QUARTER), 120, dmg, 0xfbbf24, false, o);
                }
                spawnBurst(e.x, e.y, 0xfbbf24, 6);
            } else if (di == EI("moss_hulk")) {
                spawnBurst(e.x, e.y, 0x66ffd9, 8);
                for (int k = 0; k < 6; k++) {
                    EProj o; o.tex = "proj_spore"; o.life = 900; o.spin = 200;
                    spawnEnemyProj(idx, e.x, e.y, (int16_t)((BRAD_FULL * k) / 6), 95, dmg, 0x66ffd9, false, o);
                }
            }
        }
        return;
    }

    // Ranged telegraph windup (spore_eye, abyss_watcher)
    if (e.telegraphMs > 0) {
        e.telegraphMs -= dt;
        if (e.telegraphMs <= 0) {
            if (di == EI("spore_eye")) {
                EProj o; o.tex = "proj_spore"; o.accel = 120; o.spin = 300; o.life = 2200;
                spawnEnemyProj(idx, e.x, e.y, angle, 65, dmg, 0x34d399, false, o);
            } else if (di == EI("abyss_watcher")) {
                EProj o; o.tex = "proj_void_bolt"; o.rot = true; o.life = 2200;
                spawnEnemyProj(idx, e.x, e.y, angle, 185, dmg, 0xc084fc, false, o);
            }
        }
        return;
    }

    e.aiCdMs -= dt;

    int32_t spd = pmul(baseQ, pm);
    if (e.repositionMs > 0) {
        e.repositionMs -= dt;
        if (e.blockedMove) e.repositionDir = (int8_t)-(e.repositionDir == 0 ? 1 : e.repositionDir);
        int16_t flank = (int16_t)(angle + (e.repositionDir == 0 ? 1 : e.repositionDir) * RB(0.55));
        enemySetVel(e, flank, pmul(spd, 1150));
    } else if (di == EI("prism_mite")) {
        int16_t moveA = (int16_t)(angle + (fxSin(ePhase(PHK(0.011), e.x * 261)) * RB(0.75)) / FX_ONE);
        enemySetVel(e, moveA, dist < 48 ? pmul(spd, 1350) : spd);
    } else if (di == EI("copper_scarab")) {
        int cyc = (int)((s_eTimeMs + (uint32_t)e.uidCh * 90u) % 900u);
        enemySetVel(e, angle, pmul(spd, cyc < 550 ? 1400 : 150));
    } else if (di == EI("clockwork_tick")) {
        enemySetVel(e, angle, pmul(spd, (s_eTimeMs % 400u) < 180u ? 1550 : 250));
    } else if (di == EI("pendulum_knight")) {
        int16_t moveA = (int16_t)(angle + (fxSin(ePhase(PHK(0.005))) * RB(0.85)) / FX_ONE);
        enemySetVel(e, moveA, pmul(spd, 800));
        if (e.aiCdMs <= 0 && dist < 135) {
            e.aiCdMs = (int16_t)def->attackCooldownMs;
            e.windupMs = 450;
        }
    } else if (di == EI("ooze_ling")) {
        enemySetVel(e, angle, spd);
        e.oozeTrailMs += dt;
        if (e.oozeTrailMs >= 1600) {
            e.oozeTrailMs = 0;
            spawnSlimeSplatter(e.x, e.y, true);
        }
    } else if (di == EI("cave_crawler")) {
        if (dist < 115) {
            enemySetVel(e, angle, pmul(spd, 750));
            if (e.aiCdMs <= 0) {
                e.aiCdMs = (int16_t)def->attackCooldownMs;
                e.windupMs = 280;
            }
        }
    } else if (di == EI("button_doll")) {
        if (dist < 115) {
            enemySetVel(e, angle, pmul(spd, 1100));
            if (e.aiCdMs <= 0 && dist > 38) {
                e.aiCdMs = (int16_t)def->attackCooldownMs;
                spawnBurst(e.x, e.y, 0xc084fc, 5);
                int16_t flankA = (int16_t)(angle + ((eRand() & 1) ? RB(0.9) : -RB(0.9)));
                int bx = clampInt(e.x + toInt(fxCos(flankA) * 32), 22, std::max(22, r.widthTiles * TILE_SIZE - 22));
                int by = clampInt(e.y + toInt(fxSin(flankA) * 32), 22, std::max(22, r.heightTiles * TILE_SIZE - 22));
                e.xFx = toFx(bx); e.yFx = toFx(by);
                e.x = (int16_t)bx; e.y = (int16_t)by;
                spawnBurst(bx, by, 0xffd275, 5);
            }
        }
    } else if (di == EI("night_weaver")) {
        if (dist < 130) {
            int16_t strafeA = dist < 60 ? (int16_t)(angle + BRAD_HALF)
                                        : (int16_t)(angle + (fxSin(ePhase(PHK(0.004))) > 0 ? RB(1.15) : -RB(1.15)));
            enemySetVel(e, strafeA, spd);
            if (e.aiCdMs <= 0) {
                e.aiCdMs = (int16_t)def->attackCooldownMs;
                e.attackPhase = (uint8_t)(eRand() % 2);
                e.burstLeft = 2; e.burstTimerMs = 110;
                {
                    EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1700;
                    o.fx = (int)Data::StatusEffectId::sluggish; o.fxMs = 2500;
                    spawnEnemyProj(idx, e.x, e.y, (int16_t)(angle + RB(e.attackPhase ? 0.26 : -0.26)), 90, 1, 0xc084fc, false, o);
                }
            }
        }
    } else {
        switch (def->behavior) {
            case Data::EnemyBehavior::chase:
            case Data::EnemyBehavior::shielded:
            case Data::EnemyBehavior::zone:
                enemySetVel(e, angle, spd);
                break;
            case Data::EnemyBehavior::orbit:
                enemySetVel(e, (int16_t)(angle + (dist > 85 ? RB(0.4) : RB(1.35))), spd);
                break;
            case Data::EnemyBehavior::strafe: {
                int16_t moveA = dist < 70 ? (int16_t)(angle + BRAD_HALF) : dist > 120 ? angle : (int16_t)(angle + BRAD_QUARTER);
                enemySetVel(e, moveA, spd);
            } break;
            case Data::EnemyBehavior::charge:
                enemySetVel(e, angle, pmul(spd, 600));
                if (e.aiCdMs <= 0 && dist < 130) {
                    e.aiCdMs = (int16_t)def->attackCooldownMs;
                    e.windupMs = di == EI("moss_hulk") ? 500 : (di == EI("haunted_armour") || di == EI("dread_knight")) ? 450 : 420;
                }
                break;
            case Data::EnemyBehavior::ambush:
                if (dist < 110) enemySetVel(e, angle, pmul(spd, 1150));
                break;
        }
    }

    // Multi-shot burst follow-ups (wisp_bat, velvet_moth)
    if (e.burstLeft > 0) {
        e.burstTimerMs -= dt;
        if (e.burstTimerMs <= 0) {
            e.burstLeft--;
            if (di == EI("night_weaver")) {
                e.burstTimerMs = 110;
                static const double offs[3] = { -0.26, 0.0, 0.26 };
                int k = 2 - e.burstLeft;
                double off = e.attackPhase ? offs[2 - k] : offs[k];
                EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1700;
                o.fx = (int)Data::StatusEffectId::sluggish; o.fxMs = 2500;
                spawnEnemyProj(idx, e.x, e.y, (int16_t)(angle + RB(off)), 90, 1, 0xc084fc, false, o);
            } else {
                bool velvet = (di == EI("velvet_moth"));
                e.burstTimerMs = velvet ? 130 : 160;
                int16_t spread = velvet ? (int16_t)(((e.burstLeft * 2 - 1) * RB(0.14)) / 2) : 0;
                EProj o; o.tex = "proj_needle"; o.rot = true; o.life = 1800;
                spawnEnemyProj(idx, e.x, e.y, (int16_t)(angle + spread), velvet ? 135 : 145, dmg, velvet ? 0xf49ac1 : 0x6ef3ff, false, o);
            }
        }
    }

    // Shielded heavy special attacks
    if (e.aiCdMs <= 0 && (di == EI("shard_golem") || di == EI("brass_sentinel") || di == EI("gear_golem"))) {
        e.aiCdMs = (int16_t)def->attackCooldownMs;
        e.attackPhase++;
        if (di == EI("shard_golem")) {
            int16_t baseA = (int16_t)((e.attackPhase % 2) * (BRAD_FULL / 8));
            spawnBurst(e.x, e.y, 0x7dd3fc, 5);
            for (int k = 0; k < 4; k++) {
                EProj o; o.tex = "proj_shard"; o.scalePct = 120; o.rot = true; o.life = 1900;
                spawnEnemyProj(idx, e.x, e.y, (int16_t)(baseA + (BRAD_FULL * k) / 4), 95, dmg, 0x7dd3fc, false, o);
            }
        } else if (di == EI("brass_sentinel")) {
            int16_t perp = (int16_t)(angle + BRAD_QUARTER);
            for (int off : { -5, 5 }) {
                EProj o; o.tex = "proj_gear"; o.spin = 500; o.life = 2000;
                spawnEnemyProj(idx, e.x + toInt(fxCos(perp) * off), e.y + toInt(fxSin(perp) * off), angle, 125, dmg, 0xffd275, false, o);
            }
        } else {
            int16_t baseA = (int16_t)(e.attackPhase * (BRAD_FULL / 8));
            for (int k = 0; k < 4; k++) {
                EProj o; o.tex = "proj_gear"; o.scalePct = 120; o.spin = 550; o.life = 2000;
                spawnEnemyProj(idx, e.x, e.y, (int16_t)(baseA + (BRAD_FULL * k) / 4), 105, dmg, 0xffd275, false, o);
            }
        }
    }

    // Ranged / spore attacks
    if (def->hasProjectileColor && e.aiCdMs <= 0) {
        e.aiCdMs = (int16_t)def->attackCooldownMs;
        if (di == EI("slimelet") || di == EI("acid_blob") || di == EI("ooze_ling")) g_audio.playSfx(SfxId::slime_jump);
        enemyFire(r, idx, *def, di, angle, dmg);
    }
}

// Total first-visit spawn-in of an enemy: bosses of floors 1-6 play their own 1600 ms entrance, Nyarlathotep (own summon sequence) never
// spawns in at all, everything else keeps the 500 ms circle.
static int enemySpawnInTotalMs(const EnemySpawn& e) {
    if (!e.isBoss) return ENEMY_SPAWN_IN_MS;
    return (e.defId && eStreq(e.defId, "nyarlathotep")) ? 0 : BOSS_SPAWN_IN_MS;
}

// Advances the first-visit spawn-in of an enemy (circle/grow-in/flicker drawn from spawnInMs); true while it is still inert.
static bool enemyTickSpawnIn(EnemySpawn& e, int dt) {
    if (e.spawnInMs <= 0) return false;
    if (enemySpawnInTotalMs(e) == 0) { // Nyarlathotep: never inert, whatever set the timer
        e.spawnInMs = 0;
        return false;
    }
    e.velXQ = 0;
    e.velYQ = 0;
    e.spawnInMs = (int16_t)std::max(0, (int)e.spawnInMs - dt);
    return true;
}

ITCM_CODE static void enemySeparation(RoomData& r) {
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& a = r.enemies[i];
        if (!a.alive || a.bubbledMs > 0 || a.spawnInMs > 0) continue;
        int sepX = 0, sepY = 0; // Q12 px/s
        for (int j = 0; j < r.enemyCount; j++) {
            if (i == j) continue;
            const EnemySpawn& b = r.enemies[j];
            if (!b.alive) continue;
            int minDist = (a.isBoss || b.isBoss) ? 22 : (a.isElite || b.isElite) ? 17 : 14;
            int dx = a.x - b.x, dy = a.y - b.y;
            int dSq = dx * dx + dy * dy;
            if (dSq >= minDist * minDist) continue;
            int d = iSqrt32(dSq);
            int strength = div32((minDist - d) * 58 * FX_ONE, minDist);
            if (d < 1) {
                int16_t fb = (int16_t)(i * 12516);
                sepX += fxMul(fxCos(fb), strength);
                sepY += fxMul(fxSin(fb), strength);
            } else {
                sepX += div32(dx * strength, d);
                sepY += div32(dy * strength, d);
            }
        }
        a.velXQ += sepX;
        a.velYQ += sepY;
    }
}

// Updates every enemy in the room; returns the number still alive.
static int updateRoomEnemies(RoomData& r) {
    s_eDt = warpDt((s_frame % 3 == 2) ? 16 : 17);
    s_eTimeMs += s_eDt;
    int dt = s_eDt;
    bool buzz = false;
    for (int i = 0; i < r.enemyCount; i++) {
        if (!r.enemies[i].alive) continue;
        int di = enemyIndexOf(r.enemies[i]);
        if (di == EI("tiny_moth") || di == EI("wisp_bat") || di == EI("rot_moth") || di == EI("velvet_moth") || di == EI("echo_wisp")) buzz = true;
    }
    s_hasBuzzingEnemy = buzz;

    for (int i = 0; i < r.enemyCount; i++) {
        if (!r.enemies[i].alive) continue;
        if (enemyTickSpawnIn(r.enemies[i], dt)) continue;
        enemyStep(r, i, dt);
    }
    enemySeparation(r);
    int alive = 0;
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive) continue;
        alive++;
        if (e.isBoss || e.spawnInMs > 0) continue;
        if (enemyIndexOf(e) == EI("tutorial_dummy")) continue;
        enemyIntegrate(r, e, dt);
    }
    return alive;
}

// ---------------------------------------------------------------------------------------------
// Drawing helpers
// ---------------------------------------------------------------------------------------------

static uint32_t enemyTintFor(const EnemySpawn& e, int di) {
    if (di == EI("tutorial_dummy")) return 0xd4a373;
    if (e.timeFrozenMs > 0) return 0x9bdcff;
    if (e.windupMs > 0) {
        switch (di) {
            case EI("cave_crawler"): return 0x6ef3ff;
            case EI("pendulum_knight"): return 0xffd275;
            case EI("dread_knight"): return 0xc084fc;
            case EI("moss_hulk"): return 0x66ffd9;
            default: return 0xffe066;
        }
    }
    if (e.slowMs > 0) return 0x55ff88;
    if (e.telegraphMs > 0) return di == EI("spore_eye") ? 0x34d399 : 0xc084fc;
    if (e.windSlowMs > 0 || e.frostSlowMs > 0) return 0x7dd3fc;
    if (e.isElite) return 0xffd275;
    return 0;
}

// Phaser updateEnemySpawnIn: scale x0.4 -> x1 over the spawn-in (baseScale256 = final, already elite-scaled). The DS OBJ layer has
// no per-sprite alpha, so the 25% -> 100% fade becomes a flicker (hidden on alternate 2-frame phases) while growing.
static void enemySpawnScale(const EnemySpawn& e, int baseScale256, int& scale256) {
    const int t = e.spawnInMs > 0 ? 256 - (e.spawnInMs * 256) / std::max(1, enemySpawnInTotalMs(e)) : 256;
    scale256 = (baseScale256 * (102 + (154 * t) / 256)) / 256;
}

static bool enemySpawnFlickerHidden() { return ((s_frame >> 1) & 1u) != 0; }

// Phaser drawSpawnCircle: the dark summoning circle under a spawning enemy opens over the first 45% of the spawn-in, holds until 70%,
// then closes. The DS OBJ layer has no per-sprite alpha, so the closing fade becomes a shrink. radiusPx: 10 normal, 13 elite (bosses use bossDrawSpawnFx).
static void drawEnemySpawnCircle(const EnemySpawn& e, int ex, int ey, int radiusPx) {
    if (e.spawnInMs <= 0) return;
    const int t = 256 - (e.spawnInMs * 256) / std::max(1, enemySpawnInTotalMs(e));
    int k = 256; // 0..256 of the full radius
    if (t < 115) {
        const int inv = 256 - (t * 256) / 115;
        k = 256 - (inv * inv) / 256; // quick ease-out opening
    } else if (t >= 179) {
        k = ((256 - t) * 256) / 77;
    }
    Gfx::g_renderer.drawTopSpawnCircle(ex, ey + 4, (radiusPx * 16 * k) / 256);
}

static void drawEnemyEntity(const EnemySpawn& e, const Data::EnemyDef* def, int ex, int ey, int spriteIdx) {
    int di = def ? (int)(def - &Data::ENEMIES[0]) : -1;
    int frame = (di == EI("tutorial_dummy")) ? 0 : (int)((s_eTimeMs / 280u) & 1u);
    int scale256 = e.isElite ? 346 : 256;
    if (e.spawnInMs > 0) {
        drawEnemySpawnCircle(e, ex, ey, e.isElite ? 13 : 10);
        enemySpawnScale(e, scale256, scale256);
        if (enemySpawnFlickerHidden()) return;
    }
    // A follower shows the simulating peer's wind-up / telegraph / status tint, which only that peer knows
    const uint32_t tint = (s_netFollowerView && e.netTint) ? e.netTint : enemyTintFor(e, di);
    Gfx::g_renderer.drawTopEnemyFx(ex, ey, spriteIdx, frame, false, tint, scale256, e.hitFlashMs > 0);
}

static void drawEnemyProj(const Projectile& pr, int sx, int sy) {
    Gfx::Renderer::SpriteFx fx;
    fx.angle = pr.angle;
    fx.scaleX = fx.scaleY = pr.scale256;
    fx.tint = pr.tint24;
    Gfx::g_renderer.drawTopProjEx(sx, sy, pr.projSpriteIdx, fx);
}

// Test room dungeon chamber: Phaser updateTestRoomDungeon wave spawner
static void updateTestRoomEnemies(RoomData& r) {
    int plx = toInt(s_player.xFx), ply = toInt(s_player.yFx);
    if (plx < 20 * TILE_SIZE) {
        s_testSpawnCooldownMs = 0;
        s_testWaveCount = 4;
        if (r.enemyCount > 0) {
            r.enemyCount = 0;
            for (auto& pr : s_projs) if (!pr.fromPlayer) pr.active = false;
        }
        return;
    }
    if (plx < 21 * TILE_SIZE) return;
    for (int i = 0; i < r.enemyCount; i++) if (r.enemies[i].alive) return;
    if (s_testSpawnCooldownMs > 0) {
        s_testSpawnCooldownMs -= s_eDt;
        if (s_testSpawnCooldownMs > 0) return;
    }
    r.enemyCount = 0;
    s_eRng ^= (uint32_t)(s_frame * 2654435761u) | 1u;
    // The tutorial training dummy does nothing, so it is never part of a test-room wave
    const int dummyIdx = EI("tutorial_dummy");
    int di = (int)(eRand() % (uint32_t)(Data::ENEMIES.size() - 1));
    if (di >= dummyIdx) di++;
    const auto& def = Data::ENEMIES[di];
    int count = s_testWaveCount > MAX_ROOM_ENEMIES ? MAX_ROOM_ENEMIES : s_testWaveCount;
    for (int i = 0; i < count; i++) {
        int sx = eRandRange(22 * TILE_SIZE + 8, 30 * TILE_SIZE + 8);
        int sy = eRandRange(3 * TILE_SIZE + 8, 29 * TILE_SIZE + 8);
        for (int attempt = 0; attempt < 15; attempt++) {
            int cx = eRandRange(22 * TILE_SIZE + 8, 30 * TILE_SIZE + 8);
            int cy = eRandRange(3 * TILE_SIZE + 8, 29 * TILE_SIZE + 8);
            bool far = iDistSq(cx - plx, cy - ply) >= 48 * 48;
            bool clear = true;
            for (int px : { 23, 28 }) for (int py : { 7, 24 }) {
                if (iDistSq(cx - (px * TILE_SIZE + 8), cy - (py * TILE_SIZE + 8)) < 24 * 24) clear = false;
            }
            if (far && clear) { sx = cx; sy = cy; break; }
        }
        EnemySpawn& es = r.enemies[r.enemyCount];
        es = EnemySpawn{};
        es.defId = def.id;
        es.x = (int16_t)sx; es.y = (int16_t)sy;
        es.xFx = toFx(sx); es.yFx = toFx(sy);
        es.hp = (int16_t)(def.hp * 4);
        es.maxHp = es.hp;
        es.alive = true;
        enemyInitRuntime(es, r.enemyCount);
        r.enemyCount++;
        if (di != EI("tutorial_dummy")) g_save.discoverEnemy(def.id);
    }
    char buf[36];
    std::snprintf(buf, sizeof(buf), "WAVE %dX ", count);
    size_t n = std::strlen(buf);
    for (const char* c = def.name; *c && n < sizeof(buf) - 1; c++) buf[n++] = (char)((*c >= 'a' && *c <= 'z') ? *c - 32 : *c);
    buf[n] = '\0';
    showToast(buf);
    s_testWaveCount++;
    s_testSpawnCooldownMs = 450;
}
