// Floor bosses, Level 7 "The Crawling Chaos" set-piece and boss presentation.
// Textually included by game_scene.cpp after game_enemies.inc (shares its file-local statics). Port of Phaser GameScene:
// updateBossAI, updateNyarlathotepBoss, updateCrystalShields, updateLevel7Events, startNyarlathotepSummon,
// hitNyarlathotepArm, record/build Nyarlathotep history + dialogue, boss spawn/intro and the boss part of killEnemy.

static constexpr int B_HALF = 16;       // 32x32 boss body (arcade body = frame size)
static constexpr int B_NYAR_HALF = 37;  // boss_nyarlathotep body at scale 2.3 (73.6px)
static constexpr double B_BRAD_PER_RAD = 5215.18917;
static constexpr int32_t BQ8(double radPerSec) { return (int32_t)(radPerSec * B_BRAD_PER_RAD * 256.0); }

enum class BArm : uint8_t { idle, extending, holding, recoiling };
enum class BBeam : uint8_t { idle, telegraph, sweeping };

struct BThorn { bool active = false, erupted = false, hit = false; int16_t x = 0, y = 0; int16_t timerMs = 0; };
struct BPulse { bool active = false, hit = false; int16_t x = 0, y = 0; int32_t radQ8 = 0; };
struct BChunk { bool active = false; int16_t sx = 0, sy = 0, tx = 0, ty = 0, t = 0; };
struct BRainItem { bool active = false; int16_t x = 0, y = 0, t = 0; const char* id = nullptr; };

struct BossRt {
    uint8_t phase = 1;
    uint16_t step = 0;
    int aiTimer = 0;
    int windupMs = 0, idleMs = 0, dashingMs = 0;
    int32_t dashVxQ = 0, dashVyQ = 0; // Q12 px/s
    uint32_t windupTint = 0;
    bool windupTinted = false;
    bool prevFlash = false;
    int32_t shieldAngQ8 = 0;
    // Clockwork Witch sweeping laser
    BBeam witchState = BBeam::idle;
    int witchTimerMs = 0;
    int32_t witchAngQ8 = 0;
    int witchDir = 1;
    int witchHitCdMs = 0;
    int witchEndX = 0, witchEndY = 0;
    // Withered Everheart
    BThorn thorns[8];
    BPulse pulses[4];
    int pulse2DelayMs = -1;
    int tetherMs = 0;
    // Nyarlathotep
    bool summoning = false;
    int summonMs = 0;
    int summonTickMs = 0;
    BArm armState = BArm::idle;
    int16_t armAng = 0;
    int armLenQ8 = 0;
    int armCdMs = 2600;
    int nyarGrabbedMs = 0;
    int nyarThrowMs = 0;
    int nyarThrowVxQ = 0, nyarThrowVyQ = 0; // Q12 px/s
    BBeam beamState = BBeam::idle;
    int beamTimerMs = 0;
    int32_t beamAngQ8 = 0;
    int beamDir = 1;
    int beamCdMs = 4500;
    int beamHitCdMs = 0;
    int beamEndX = 0, beamEndY = 0;
    int spawnTimerMs = 7000;
    int rainTimerMs = 4000;
    bool rainHeartAlt = false;
    int dialogueTimerMs = 5500;
    int dialogueIdx = 0;
    BChunk chunks[3];
    BRainItem rain[2];
};
static BossRt s_bs;
static int s_bWhisperStep = 0;
static bool s_bLaugh = false;

// ---- Nyarlathotep history (Phaser localStorage 'glimmerdeep_nyar_history_v1'), stored in the main save ----
struct NyarHistory { uint32_t magic; uint32_t fought; uint32_t beaten; };
static NyarHistory s_nyarHist = { 0x4E594152u, 0, 0 };
static bool s_nyarHistLoaded = false;

static void nyarHistLoad() {
    if (s_nyarHistLoaded) return;
    s_nyarHistLoaded = true;
    s_nyarHist.fought = g_save.nyar().fought;
    s_nyarHist.beaten = g_save.nyar().beaten;
}
static void nyarHistSave() {
    g_save.nyar().fought = s_nyarHist.fought;
    g_save.nyar().beaten = s_nyarHist.beaten;
    g_save.persist();
}
static void recordNyarVictory() {
    nyarHistLoad();
    if (s_nyarHist.fought < 1) s_nyarHist.fought = 1;
    s_nyarHist.beaten++;
    nyarHistSave();
}

static char s_nyarPool[11][104];
static int s_nyarPoolCount = 0;
static char s_nyarOpening[104];

static void buildNyarDialogue(uint32_t fought, uint32_t beaten) {
    const char* name = "Wanderer";
    char* o = s_nyarOpening;
    const size_t on = sizeof(s_nyarOpening);
    if (beaten > 0) {
        if (beaten == 1) std::snprintf(o, on, "You thought ending a shadow meant you were free of me, %s?", name);
        else std::snprintf(o, on, "You keep tearing open the same wound, expecting the dark to let you go.");
    } else if (fought > 0) {
        if (fought == 1) std::snprintf(o, on, "I still remember the way you broke the last time you stood here, %s.", name);
        else std::snprintf(o, on, "The enjoyment of seeing you die so many times never truly dulls, %s.", name);
    } else {
        std::snprintf(o, on, "You walked so far into the dark, %s, only to find me waiting.", name);
    }
    int n = 0;
    auto add = [&](const char* fmt) { if (n < 11) std::snprintf(s_nyarPool[n++], sizeof(s_nyarPool[0]), fmt, name); };
    add("I have no reason to hate you, %s. Watching you suffer is simply amusing.");
    add("Every time you flinch, every time you hesitate... I taste it.");
    add("Do you feel how small you are against something older than light?");
    add("You believe you are the one choosing to be here. How adorable.");
    add("There is no grand purpose to your pain. Only my amusement.");
    add("Struggle harder, %s. Hope makes the breaking so much sweeter.");
    add("Let the light rain down for all the good it will do you.");
    add("No one else is here to hear you scream, %s.");
    add("You came alone into a place that devours light.");
    if (beaten > 0) add("That hollow triumph you felt before... it was mine to give, and mine to take.");
    else if (fought > 0) add("You already know how this ends, %s. Why return to be broken again?");
    s_nyarPoolCount = n;
}

// ---- helpers ----
static int bossIndexOf(const EnemySpawn& e) {
    const auto* d = Data::findBoss(e.defId);
    return d ? (int)(d - &Data::BOSSES[0]) : -1;
}
static constexpr uint32_t bossAccentRgb(int bi) {
    constexpr uint32_t k[7] = { 0xf49ac1, 0x6ef3ff, 0x66ffd9, 0xa6ff4d, 0xffd275, 0xff47b6, 0xff8c1a };
    return (bi >= 0 && bi < 7) ? k[bi] : 0xffffff;
}
static MusicTrack bossNormalTrack() {
    return s_floor.levelIndex == 6 ? MusicTrack::darkcave : MusicTrack::normal;
}
static bool bossStrEq(const char* a, const char* b) { return a && b && std::strcmp(a, b) == 0; }
static EnemySpawn* bossFind(RoomData& r, const char* id = nullptr) {
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive || !e.isBoss) continue;
        if (!id || bossStrEq(e.defId, id)) return &e;
    }
    return nullptr;
}
static int bossDamageOf(const Data::BossDef& d) {
    return d.damage + (s_floor.modifier == Data::LevelModifierId::greedy_shadows ? 1 : 0);
}
static int bossBaseSpeed(const Data::BossDef& d) {
    int s = d.speed;
    if (s_floor.modifier == Data::LevelModifierId::mischievous_spirits) s = (s * 115) / 100;
    else if (s_floor.modifier == Data::LevelModifierId::sleepy_night) s = (s * 85) / 100;
    return s;
}
static int bossCountMinions(const RoomData& r) {
    int n = 0;
    for (int i = 0; i < r.enemyCount; i++) if (r.enemies[i].alive && !r.enemies[i].isBoss) n++;
    return n;
}
static int bossDist(int x0, int y0, int x1, int y1) { return iSqrt32(iDistSq(x1 - x0, y1 - y0)); }
static int16_t bossAimAt(int x0, int y0, int x1, int y1) { return fxAtan2(y1 - y0, x1 - x0); }

static bool bossBoxFree(const RoomData& r, int cx, int cy, int half) {
    int x0 = cx - half, x1 = cx + half - 1, y0 = cy - half, y1 = cy + half - 1;
    if (x0 < 0 || y0 < 0) return false;
    int nx = (x1 - x0) / 15 + 1, ny = (y1 - y0) / 15 + 1;
    for (int j = 0; j <= ny; j++) {
        int py = (j >= ny) ? y1 : y0 + (j * (y1 - y0)) / ny;
        for (int i = 0; i <= nx; i++) {
            int px = (i >= nx) ? x1 : x0 + (i * (x1 - x0)) / nx;
            if (isTileSolid(r, px / TILE_SIZE, py / TILE_SIZE)) return false;
        }
    }
    return true;
}

static void bossMove(RoomData& r, EnemySpawn& e, int32_t vxQ, int32_t vyQ, int dt, int half) {
    if (vxQ != 0 || vyQ != 0) {
        fx32 nx = e.xFx + (fx32)((vxQ * dt) / 1000);
        fx32 ny = e.yFx + (fx32)((vyQ * dt) / 1000);
        if (bossBoxFree(r, toInt(nx), toInt(e.yFx), half)) e.xFx = nx;
        if (bossBoxFree(r, toInt(e.xFx), toInt(ny), half)) e.yFx = ny;
    }
    int rw = r.widthTiles * TILE_SIZE, rh = r.heightTiles * TILE_SIZE;
    if (e.xFx < toFx(16)) e.xFx = toFx(16);
    if (e.xFx > toFx(rw - 16)) e.xFx = toFx(rw - 16);
    if (e.yFx < toFx(16)) e.yFx = toFx(16);
    if (e.yFx > toFx(rh - 16)) e.yFx = toFx(rh - 16);
    e.x = (int16_t)toInt(e.xFx);
    e.y = (int16_t)toInt(e.yFx);
}

// Soft boid separation (pairs involving a boss use minDist 22); added to this frame's movement like Phaser.
static void bossSeparation(const RoomData& r, const EnemySpawn& e, int32_t& vxQ, int32_t& vyQ) {
    for (int j = 0; j < r.enemyCount; j++) {
        const EnemySpawn& b = r.enemies[j];
        if (!b.alive || &b == &e) continue;
        const int minDist = 22;
        int dx = e.x - b.x, dy = e.y - b.y;
        int dSq = dx * dx + dy * dy;
        if (dSq >= minDist * minDist) continue;
        int d = iSqrt32(dSq);
        int strength = div32((minDist - d) * 58 * FX_ONE, minDist);
        if (d < 1) {
            vxQ += strength;
        } else {
            vxQ += div32(dx * strength, d);
            vyQ += div32(dy * strength, d);
        }
    }
}

static void bossSpawnMinion(RoomData& r, const char* defId, int x, int y) {
    const auto* d = Data::findEnemy(defId);
    if (!d) return;
    int slot = -1;
    for (int i = 0; i < r.enemyCount; i++) if (!r.enemies[i].alive) { slot = i; break; }
    if (slot < 0) {
        if (r.enemyCount >= MAX_ROOM_ENEMIES) return;
        slot = r.enemyCount++;
    }
    EnemySpawn& m = r.enemies[slot];
    m = EnemySpawn{};
    m.defId = d->id;
    m.x = (int16_t)x;
    m.y = (int16_t)y;
    m.xFx = toFx(x);
    m.yFx = toFx(y);
    m.hp = (int16_t)(d->hp * 4);
    m.maxHp = m.hp;
    m.alive = true;
    enemyInitRuntime(m, slot);
    g_save.discoverEnemy(d->id);
}

static void bossAddLoot(RoomData& r, LootKind kind, int x, int y, const char* itemId, int amount) {
    int rw = r.widthTiles * TILE_SIZE, rh = r.heightTiles * TILE_SIZE;
    int cx = clampInt(x, 24, std::max(24, rw - 24));
    int cy = clampInt(y, 24, std::max(24, rh - 24));
    int slot = -1;
    for (int i = 0; i < r.lootCount; i++) {
        if (r.loot[i].collected && r.loot[i].kind != LootKind::chest) { slot = i; break; }
    }
    if (slot < 0) {
        if (r.lootCount >= MAX_ROOM_LOOT) return;
        slot = r.lootCount++;
    }
    LootSpawn& l = r.loot[slot];
    l = LootSpawn{};
    l.kind = kind;
    l.x = (int16_t)cx;
    l.y = (int16_t)cy;
    l.itemId = itemId;
    l.amount = (int16_t)amount;
    netTagLoot(r, slot);
}

static void bossShoot(int idx, const EnemySpawn& e, int16_t ang, int speed, int dmg, uint32_t color) {
    EProj o;
    spawnEnemyProj(idx, e.x, e.y, ang, speed, dmg, color, false, o);
    g_audio.playSfx(SfxId::enemy_shoot);
}

static void bossLaughStart() {
    s_bLaugh = true;
    g_audio.startBossLaughLoop();
}
static void bossLaughStop() {
    if (!s_bLaugh) return;
    s_bLaugh = false;
    g_audio.stopBossLaughLoop();
}

static bool bossPlayerLocked() { return s_bs.nyarGrabbedMs > 0 || s_bs.nyarThrowMs > 0; }

// ---------------------------------------------------------------------------------------------
// Crystal Guardian shield orbs (updateCrystalShields)
// ---------------------------------------------------------------------------------------------

static bool bossIsPhase2(const EnemySpawn& e) { return e.hp * 2 < e.maxHp || s_bs.phase == 2; }

static void bossShieldOrb(const EnemySpawn& e, int k, int& ox, int& oy, int16_t& ang) {
    bool p2 = bossIsPhase2(e);
    int count = p2 ? 3 : 2;
    int radius = p2 ? 24 : 23;
    ang = (int16_t)((s_bs.shieldAngQ8 >> 8) + (BRAD_FULL * k) / count);
    ox = e.x + toInt(fxCos(ang) * radius);
    oy = e.y + toInt(fxSin(ang) * radius);
}

// Player projectiles bounce off the orbiting shields and come back as 1-damage cyan bolts.
static bool bossTryReflect(RoomData& r, Projectile& pr) {
    if (pr.boomerang) return false;
    int px = toInt(pr.xFx), py = toInt(pr.yFx);
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive || !e.isBoss || e.spawnInMs > 0 || !bossStrEq(e.defId, "crystal_guardian")) continue;
        int count = bossIsPhase2(e) ? 3 : 2;
        for (int k = 0; k < count; k++) {
            int ox, oy;
            int16_t oa;
            bossShieldOrb(e, k, ox, oy, oa);
            if (iDistSq(px - ox, py - oy) >= 9 * 9) continue;
            fx32 nx = fxCos(oa), ny = fxSin(oa);
            int64_t dot = ((int64_t)pr.vxFx * nx + (int64_t)pr.vyFx * ny) >> FX_SHIFT;
            if (dot < 0) {
                pr.vxFx -= (fx32)((2 * dot * nx) >> FX_SHIFT);
                pr.vyFx -= (fx32)((2 * dot * ny) >> FX_SHIFT);
            } else {
                pr.vxFx = -pr.vxFx;
                pr.vyFx = -pr.vyFx;
            }
            pr.fromPlayer = false;
            pr.damage = 1;
            pr.tint24 = 0x6ef3ff;
            pr.hitMask = 0;
            pr.shooterIdx = -1;
            if (pr.lifeMs < 1800) pr.lifeMs = 1800;
            pr.xFx = toFx(ox) + nx * 10;
            pr.yFx = toFx(oy) + ny * 10;
            pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
            g_audio.playSfx(SfxId::hit);
            spawnBurst(ox, oy, 0x6ef3ff, 5);
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Nyarlathotep arm weak point (hitNyarlathotepArm)
// ---------------------------------------------------------------------------------------------

static bool bossHitNyarArm(RoomData& r, int x, int y, int radius, int dmgQ4) {
    if (s_bs.armState != BArm::extending && s_bs.armState != BArm::holding) return false;
    EnemySpawn* b = bossFind(r, "nyarlathotep");
    if (!b) return false;
    int len = s_bs.armLenQ8 >> 8;
    fx32 c = fxCos(s_bs.armAng), s = fxSin(s_bs.armAng);
    int tipX = b->x + toInt(c * len), tipY = b->y + toInt(s * len);
    int midX = b->x + toInt(c * ((len * 65) / 100)), midY = b->y + toInt(s * ((len * 65) / 100));
    int rt = radius + 12, rm = radius + 10;
    if (iDistSq(x - tipX, y - tipY) <= rt * rt || iDistSq(x - midX, y - midY) <= rm * rm) {
        damageEnemy(r, *b, dmgQ4);
        if (s_bs.armState == BArm::extending) {
            s_bs.armState = BArm::recoiling;
            spawnBurst(tipX, tipY, 0xff8c1a, 8);
        }
        return true;
    }
    return false;
}

// Keeps grabbed/thrown players inside the room and outside solid walls and pillars.
static void bossClampSafePlayerPos(const RoomData& r, int& px, int& py, int fallbackX, int fallbackY) {
    int rw = r.widthTiles * TILE_SIZE, rh = r.heightTiles * TILE_SIZE;
    int maxX = std::max(22, rw - 22), maxY = std::max(22, rh - 22);
    px = clampInt(px, 22, maxX);
    py = clampInt(py, 22, maxY);
    if (!playerBodyBlocked(r, toFx(px), toFx(py))) return;
    int fx = clampInt(fallbackX, 22, maxX), fy = clampInt(fallbackY, 22, maxY);
    if (!playerBodyBlocked(r, toFx(fx), toFx(fy))) { px = fx; py = fy; return; }
    static constexpr int DX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static constexpr int DY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
    for (int rad = 4; rad <= 40; rad += 4) {
        for (int k = 0; k < 8; k++) {
            int cx = clampInt(px + DX[k] * rad, 22, maxX);
            int cy = clampInt(py + DY[k] * rad, 22, maxY);
            if (!playerBodyBlocked(r, toFx(cx), toFx(cy))) { px = cx; py = cy; return; }
        }
    }
    px = fx; py = fy;
}

// Player movement override while grabbed / thrown by the Nyarlathotep arm. vx/vy are Q12 px per frame.
static void bossPlayerMotion(int32_t& vx, int32_t& vy, int dt) {
    RoomData& r = curRoom();
    if (s_bs.nyarGrabbedMs > 0) {
        s_bs.nyarGrabbedMs -= dt;
        if (s_bs.nyarGrabbedMs < 0) s_bs.nyarGrabbedMs = 0;
        EnemySpawn* b = bossFind(r, "nyarlathotep");
        if (b) {
            int len = s_bs.armLenQ8 >> 8;
            int tipX = b->x + toInt(fxCos(s_bs.armAng) * len);
            int tipY = b->y + toInt(fxSin(s_bs.armAng) * len);
            bossClampSafePlayerPos(r, tipX, tipY, toInt(s_player.xFx), toInt(s_player.yFx));
            s_player.xFx = toFx(tipX);
            s_player.yFx = toFx(tipY);
        }
        vx = 0;
        vy = 0;
        return;
    }
    if (s_bs.nyarThrowMs > 0) {
        s_bs.nyarThrowMs -= dt;
        if (s_bs.nyarThrowMs < 0) s_bs.nyarThrowMs = 0;
        int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
        int sx = px, sy = py;
        bossClampSafePlayerPos(r, sx, sy, px, py);
        if (sx != px || sy != py) {
            s_player.xFx = toFx(sx);
            s_player.yFx = toFx(sy);
            s_bs.nyarThrowMs = 0;
            vx = 0;
            vy = 0;
            return;
        }
        vx = s_bs.nyarThrowVxQ / 60;
        vy = s_bs.nyarThrowVyQ / 60;
    }
}

// ---------------------------------------------------------------------------------------------
// Boss AI (updateBossAI)
// ---------------------------------------------------------------------------------------------

struct BCtx {
    RoomData* r;
    EnemySpawn* e;
    int idx;
    int dt;
    int plx, ply;
    int16_t ang;
    int dist;
    int pm;       // slow factor, permille
    int dmg;
    int baseSpd;
    int bi;
    uint32_t accent;
};

static int32_t bossSpdQ(const BCtx& c, int factorPm) {
    return (int32_t)(c.baseSpd * FX_ONE * c.pm / 1000 * factorPm / 1000); // baseSpd (<= ~70 px/s) x 4096 x permille stays within 32 bits
}

static void bossChase(BCtx& c, int16_t ang, int32_t spdQ, int half) {
    int32_t vx = fxMul(fxCos(ang), spdQ), vy = fxMul(fxSin(ang), spdQ);
    bossSeparation(*c.r, *c.e, vx, vy);
    bossMove(*c.r, *c.e, vx, vy, c.dt, half);
}
static void bossStandStill(BCtx& c, int half) {
    int32_t vx = 0, vy = 0;
    bossSeparation(*c.r, *c.e, vx, vy);
    bossMove(*c.r, *c.e, vx, vy, c.dt, half);
}

static void bossBeamHitPlayer(BCtx& c, int dmg, int& cdMs, int& endX, int& endY, int32_t angQ8, int maxLen, int startD, int stepD, bool nyar) {
    EnemySpawn& e = *c.e;
    RoomData& r = *c.r;
    int16_t a = (int16_t)(angQ8 >> 8);
    fx32 cs = fxCos(a), sn = fxSin(a);
    int rw = r.widthTiles * TILE_SIZE, rh = r.heightTiles * TILE_SIZE;
    endX = e.x + toInt(cs * maxLen);
    endY = e.y + toInt(sn * maxLen);
    for (int d = startD; d <= maxLen; d += stepD) {
        int rx = e.x + toInt(cs * d), ry = e.y + toInt(sn * d);
        if (rx < 16 || rx > rw - 16 || ry < 16 || ry > rh - 16) { endX = rx; endY = ry; return; }
        if (isTileSolid(r, rx / TILE_SIZE, ry / TILE_SIZE)) { endX = rx; endY = ry; return; }
        if (cdMs <= 0 && iDistSq(rx - c.plx, ry - c.ply) < 9 * 9) {
            cdMs = 450;
            if (nyar) {
                const auto& it = s_player.inventory[s_player.activeSlot];
                bool canDeflect = s_player.statuses[(int)Data::StatusEffectId::starward].remainingMs > 0 ||
                                  (!it.empty() && it.id && (bossStrEq(it.id, "starcleaver") || bossStrEq(it.id, "astral_greatsword"))) ||
                                  Game::hasArtifact(s_player, "disco_prism") != -1;
                if (canDeflect) {
                    g_audio.playSfx(SfxId::swing);
                    spawnBurst(c.plx, c.ply, 0x6ef3ff, 8);
                } else {
                    damagePlayer(dmg, false, false, true);
                }
            } else {
                damagePlayer(dmg);
            }
            endX = rx;
            endY = ry;
            return;
        }
    }
}

static void bossAiStag(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    if (s.idleMs > 0) {
        s.idleMs -= c.dt;
        bossStandStill(c, B_HALF);
        if (s.idleMs > 0) return;
        s.aiTimer = p2 ? 1450 : 1850;
        int pattern = eRandRange(0, 99);
        if (pattern < 45) {
            int16_t base = (eRand() & 1) ? 0 : (int16_t)(BRAD_FULL / 8);
            for (int i = 0; i < 4; i++) bossShoot(c.idx, e, (int16_t)(base + (BRAD_FULL * i) / 4), 110, 1, c.accent);
        } else if (pattern < 80) {
            s.windupMs = 420;
            s.windupTint = 0xffe066;
            s.windupTinted = true;
        } else {
            static constexpr double offs[3] = { -0.25, 0.0, 0.25 };
            for (double off : offs) bossShoot(c.idx, e, (int16_t)(c.ang + RB(off)), 130, 1, c.accent);
        }
        return;
    }
    int32_t spd = bossSpdQ(c, p2 ? 1200 : 1000);
    if (s.aiTimer <= 0) {
        s.idleMs = 1000;
        bossStandStill(c, B_HALF);
        return;
    }
    bossChase(c, c.ang, spd, B_HALF);
}

static void bossAiCrystal(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    int32_t spd = bossSpdQ(c, p2 ? 1220 : 1000);
    int16_t moveAng = c.dist < 56 ? (int16_t)(c.ang + BRAD_HALF) : (c.dist > 105 ? c.ang : (int16_t)(c.ang + BRAD_QUARTER));
    bossChase(c, moveAng, spd, B_HALF);
    if (s.aiTimer <= 0) {
        int step = s.step;
        s.step++;
        s.aiTimer = p2 ? 3250 : 4250;
        if (step % 3 == 0) {
            int bolts = p2 ? 10 : 6;
            int16_t rot = (int16_t)((int32_t)(step * 2347) & 0x7FFF);
            for (int i = 0; i < bolts; i++) bossShoot(c.idx, e, (int16_t)(rot + (BRAD_FULL * i) / bolts), 115, c.dmg, c.accent);
        } else if (step % 3 == 1) {
            for (double off : { -0.1, 0.1 }) bossShoot(c.idx, e, (int16_t)(c.ang + RB(off)), 175, c.dmg, 0xffffff);
        } else {
            for (double off : { -0.2, 0.2 }) bossShoot(c.idx, e, (int16_t)(c.ang + RB(off)), 140, c.dmg, c.accent);
        }
    }
}

static void bossAiMothercap(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    bossChase(c, c.ang, bossSpdQ(c, (p2 ? 1220 : 1000) * 55 / 100), B_HALF);
    if (s.aiTimer <= 0) {
        int step = s.step;
        s.step++;
        s.aiTimer = p2 ? 2600 : 3500;
        int minions = bossCountMinions(*c.r);
        if (step % 3 == 0 && minions < 3) {
            int sx = clampInt(e.x + ((eRand() & 1) ? -26 : 26), 28, 148);
            int sy = clampInt(e.y + ((eRand() & 1) ? -20 : 20), 28, 148);
            bossSpawnMinion(*c.r, "mycelium_mite", sx, sy);
            spawnBurst(sx, sy, bossAccentRgb(c.bi), 8);
        } else {
            int bolts = p2 ? 12 : 8;
            int16_t offset = (int16_t)((step % 2) * (BRAD_HALF / bolts));
            for (int i = 0; i < bolts; i++) bossShoot(c.idx, e, (int16_t)(offset + (BRAD_FULL * i) / bolts), 85, c.dmg, c.accent);
        }
    }
}

static void bossAiSludge(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    bossChase(c, c.ang, bossSpdQ(c, (p2 ? 1220 : 1000) * 30 / 100), B_HALF);
    if (s.aiTimer <= 0) {
        int step = s.step;
        s.step++;
        s.aiTimer = p2 ? 1400 : 1850;
        int minions = bossCountMinions(*c.r);
        if (step % 3 == 1 && minions < 5) {
            int count = p2 ? 2 : 1;
            int rw = c.r->widthTiles * TILE_SIZE, rh = c.r->heightTiles * TILE_SIZE;
            for (int i = 0; i < count; i++) {
                int16_t sa = (int16_t)(c.ang + RB(i == 0 ? -0.6 : 0.6));
                int sx = clampInt(e.x + toInt(fxCos(sa) * 22), 26, rw - 26);
                int sy = clampInt(e.y + toInt(fxSin(sa) * 22), 26, rh - 26);
                bossSpawnMinion(*c.r, "ooze_ling", sx, sy);
                spawnBurst(sx, sy, bossAccentRgb(c.bi), 6);
            }
        } else {
            s.windupMs = 260;
            s.windupTint = 0xa6ff4d;
            s.windupTinted = true;
        }
    }
}

static void bossAiWitch(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    if (s.witchHitCdMs > 0) { s.witchHitCdMs -= c.dt; if (s.witchHitCdMs < 0) s.witchHitCdMs = 0; }

    if (s.witchState == BBeam::telegraph) {
        bossStandStill(c, B_HALF);
        s.witchTimerMs -= c.dt;
        if (s.witchTimerMs <= 0) {
            s.witchState = BBeam::sweeping;
            s.witchTimerMs = p2 ? 1900 : 2300;
        }
        return;
    }
    if (s.witchState == BBeam::sweeping) {
        bossStandStill(c, B_HALF);
        s.witchTimerMs -= c.dt;
        int total = p2 ? 1900 : 2300;
        // 45-degree arc over the whole sweep
        s.witchAngQ8 += s.witchDir * div32((BRAD_FULL / 8) * 256 * c.dt, total);
        bossBeamHitPlayer(c, c.dmg, s.witchHitCdMs, s.witchEndX, s.witchEndY, s.witchAngQ8, 220, 10, 3, false);
        if (s.witchTimerMs <= 0) {
            s.witchState = BBeam::idle;
            s.aiTimer = p2 ? 1500 : 2100;
        }
        return;
    }

    bossChase(c, c.ang, bossSpdQ(c, (p2 ? 1220 : 1000) * 22 / 100), B_HALF);
    if (s.aiTimer <= 0) {
        int step = s.step;
        s.step++;
        if (step % 3 == 0) {
            spawnBurst(e.x, e.y, bossAccentRgb(c.bi), 10);
            int nx = c.plx < 88 ? eRandRange(108, 144) : eRandRange(32, 68);
            int ny = c.ply < 88 ? eRandRange(108, 144) : eRandRange(32, 68);
            e.xFx = toFx(nx);
            e.yFx = toFx(ny);
            e.x = (int16_t)nx;
            e.y = (int16_t)ny;
            spawnBurst(nx, ny, bossAccentRgb(c.bi), 10);
        }
        int16_t aim = bossAimAt(e.x, e.y, c.plx, c.ply);
        s.witchDir = (eRand() & 1) ? 1 : -1;
        s.witchAngQ8 = ((int32_t)aim - s.witchDir * (BRAD_FULL / 16)) * 256; // start -22.5 deg for the 45-deg sweep
        s.witchState = BBeam::telegraph;
        s.witchTimerMs = 450;
    }
}

static void bossAiEverheart(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    bool p2 = s.phase == 2;
    int bx = e.x, by = e.y;
    bossChase(c, c.ang, bossSpdQ(c, (p2 ? 1220 : 1000) * 65 / 100), B_HALF);

    for (auto& th : s.thorns) {
        if (!th.active) continue;
        th.timerMs -= c.dt;
        if (!th.erupted) {
            if (th.timerMs <= 0) {
                th.erupted = true;
                th.timerMs = 450;
                spawnBurst(th.x, th.y, 0xff47b6, 8);
                g_audio.playSfx(SfxId::hit);
            }
        } else {
            if (!th.hit && iDistSq(c.plx - th.x, c.ply - th.y) <= 14 * 14) {
                th.hit = true;
                damagePlayer(c.dmg);
            }
            if (th.timerMs <= 0) th.active = false;
        }
    }

    int pulseSpeedQ8 = (p2 ? 86 : 72) * 256;
    for (auto& p : s.pulses) {
        if (!p.active) continue;
        p.radQ8 += (pulseSpeedQ8 * c.dt) / 1000;
        int rad = p.radQ8 >> 8;
        if (!p.hit && s_player.dodgeMs <= 0) {
            int pd = bossDist(c.plx, c.ply, p.x, p.y);
            if (std::abs(pd - rad) < 6) {
                p.hit = true;
                damagePlayer(std::max(1, c.dmg - 1));
            }
        }
        if (rad >= 72) p.active = false;
    }
    if (s.pulse2DelayMs >= 0) {
        s.pulse2DelayMs -= c.dt;
        if (s.pulse2DelayMs < 0) {
            s.pulse2DelayMs = -1;
            for (auto& p : s.pulses) if (!p.active) { p = BPulse{ true, false, e.x, e.y, 14 * 256 }; break; }
        }
    }

    if (s.tetherMs > 0) {
        s.tetherMs -= c.dt;
        int td = bossDist(bx, by, c.plx, c.ply);
        if (td > 82) {
            s.tetherMs = 0;
            showToast("Snapped the Everheart tether!", Gfx::COL_MINT);
        } else if (s.tetherMs <= 0) {
            damagePlayer(2);
            e.hp = (int16_t)std::min((int)e.maxHp, (int)e.hp + 16);
            spawnBurst(bx, by, 0xff47b6, 10);
            showToast("Everheart drained your vitality!", Gfx::COL_PINK);
        }
    }

    if (s.aiTimer <= 0) {
        int step = s.step;
        s.step++;
        s.aiTimer = p2 ? 5000 : 5800;
        int mode = step % 3;
        if (mode == 0) {
            auto addThorn = [&](int x, int y) {
                for (auto& th : s.thorns) if (!th.active) { th = BThorn{ true, false, false, (int16_t)x, (int16_t)y, 850 }; return; }
            };
            addThorn(clampInt(c.plx, 26, 150), clampInt(c.ply, 26, 150));
            int extra = p2 ? 3 : 2;
            for (int k = 0; k < extra; k++) {
                int16_t ta = (int16_t)((BRAD_FULL * k) / extra + (int)(eRand() % 4172u)); // + random 0..0.8 rad
                addThorn(clampInt(c.plx + toInt(fxCos(ta) * 34), 26, 150), clampInt(c.ply + toInt(fxSin(ta) * 34), 26, 150));
            }
        } else if (mode == 1) {
            for (auto& p : s.pulses) if (!p.active) { p = BPulse{ true, false, (int16_t)bx, (int16_t)by, 14 * 256 }; break; }
            s.pulse2DelayMs = 520;
        } else {
            if (c.dist <= 76) {
                s.tetherMs = 1800;
                showToast("Everheart tether! Move away to break!", Gfx::COL_PINK);
            } else {
                for (auto& p : s.pulses) if (!p.active) { p = BPulse{ true, false, (int16_t)bx, (int16_t)by, 14 * 256 }; break; }
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Nyarlathotep (updateNyarlathotepBoss)
// ---------------------------------------------------------------------------------------------

static int16_t bossRotateTo(int16_t cur, int16_t target, int stepBrad) {
    int16_t diff = (int16_t)(target - cur);
    if (std::abs((int)diff) <= stepBrad) return target;
    return (int16_t)(cur + (diff > 0 ? stepBrad : -stepBrad));
}

static void bossSpawnNyarSpawns(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    int rw = c.r->widthTiles * TILE_SIZE, rh = c.r->heightTiles * TILE_SIZE;
    triggerShake(120, 2);
    int count = s.phase == 2 ? 3 : 2;
    for (int i = 0; i < count; i++) {
        int16_t sa = (int16_t)(c.ang + RB((i - 0.5) * 1.1));
        int sx = clampInt(e.x + toInt(fxCos(sa) * 34), 28, rw - 28);
        int sy = clampInt(e.y + toInt(fxSin(sa) * 34), 28, rh - 28);
        for (auto& ch : s.chunks) {
            if (ch.active) continue;
            ch = BChunk{ true, e.x, e.y, (int16_t)sx, (int16_t)sy, 0 };
            break;
        }
    }
}

static void bossNyarRain(BCtx& c) {
    RoomData& r = *c.r;
    BossRt& s = s_bs;
    s.rainTimerMs -= c.dt;
    if (s.rainTimerMs > 0) return;
    s.rainTimerMs = 4000;
    int floorItems = 0;
    bool heartdewOnFloor = false;
    for (int i = 0; i < r.lootCount; i++) {
        const auto& l = r.loot[i];
        if (l.collected || l.kind != LootKind::item) continue;
        floorItems++;
        if (bossStrEq(l.itemId, "heartdew_potion")) heartdewOnFloor = true;
    }
    for (const auto& rd : s.rain) if (rd.active) floorItems++;
    bool anyLowHp = s_player.hp < 8;
    bool heartdewHeld = false;
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        const auto& it = s_player.inventory[i];
        if (!it.empty() && bossStrEq(it.id, "heartdew_potion") && it.uses > 0) heartdewHeld = true;
    }
    bool forceHeartdew = false;
    if (anyLowHp && !heartdewOnFloor && !heartdewHeld) {
        s.rainHeartAlt = !s.rainHeartAlt;
        forceHeartdew = s.rainHeartAlt;
    } else {
        s.rainHeartAlt = false;
    }
    if (floorItems >= 10) return;
    int rw = r.widthTiles * TILE_SIZE, rh = r.heightTiles * TILE_SIZE;
    int maxX = std::max(40, rw - 36), maxY = std::max(40, rh - 36);
    int midX = rw / 2, midY = rh / 2;
    constexpr int minCenterDist = 64;
    int tx = eRandRange(36, maxX);
    int ty = eRandRange(36, maxY);
    for (int tries = 0; tries < 24; tries++) {
        int cx = eRandRange(36, maxX);
        int cy = eRandRange(36, maxY);
        if (iDistSq(cx - midX, cy - midY) >= minCenterDist * minCenterDist && !isTileSolid(r, cx / TILE_SIZE, cy / TILE_SIZE)) {
            tx = cx; ty = cy; break;
        }
    }
    if (iDistSq(tx - midX, ty - midY) < minCenterDist * minCenterDist) {
        tx = (tx < midX) ? std::max(36, midX - minCenterDist) : std::min(maxX, midX + minCenterDist);
    }
    SeededRandom rng(eRand() ^ (uint32_t)(s_eTimeMs * 2654435761u));
    const char* itemId = forceHeartdew ? "heartdew_potion" : Game::rollBossCombatItemId(rng);
    for (auto& rd : s.rain) {
        if (rd.active) continue;
        rd = BRainItem{ true, (int16_t)tx, (int16_t)ty, 0, itemId };
        break;
    }
}

static void bossAiNyar(BCtx& c) {
    EnemySpawn& e = *c.e;
    BossRt& s = s_bs;
    int dt = c.dt;
    int bx = e.x, by = e.y;

    const bool p2 = s.phase == 2;

    // Drift menacingly toward the player while neither the beam nor the arm is active
    if (s.beamState == BBeam::idle && s.armState == BArm::idle) bossChase(c, c.ang, bossSpdQ(c, p2 ? 1250 : 1000), B_NYAR_HALF);
    else bossStandStill(c, B_NYAR_HALF);

    // Giant players can't be pinned, grabbed or thrown (a grab/pin already in effect is released)
    const bool giant = hasStatus(s_player, StatusId::giant);
    if (giant) {
        s.nyarGrabbedMs = 0;
        s.nyarThrowMs = 0;
        if (s.armState == BArm::holding) s.armState = BArm::recoiling;
    }

    // Enormous curving grabbing tentacle-arm
    if (s.armCdMs > 0) s.armCdMs = std::max(0, s.armCdMs - dt);
    if (s.armState == BArm::idle && s.armCdMs <= 0 && s.beamState == BBeam::idle) {
        s.armState = BArm::extending;
        s.armAng = c.ang;
        s.armLenQ8 = 24 * 256;
    } else if (s.armState == BArm::extending) {
        s.armAng = bossRotateTo(s.armAng, c.ang, (int)((0.9 * B_BRAD_PER_RAD * dt) / 1000));
        s.armLenQ8 += (p2 ? 185 : 150) * 256 * dt / 1000;
        int len = s.armLenQ8 >> 8;
        int tipX = bx + toInt(fxCos(s.armAng) * len), tipY = by + toInt(fxSin(s.armAng) * len);
        if (iDistSq(tipX - c.plx, tipY - c.ply) < 15 * 15) {
            if (giant) {
                s.armState = BArm::recoiling;
            } else {
                s.armState = BArm::holding;
                s.nyarGrabbedMs = 1500;
            }
            damagePlayer(1, false, false, true);
        } else {
            int rw = c.r->widthTiles * TILE_SIZE, rh = c.r->heightTiles * TILE_SIZE;
            if (tipX <= 22 || tipX >= rw - 22 || tipY <= 22 || tipY >= rh - 22 ||
                isTileSolid(*c.r, tipX / TILE_SIZE, tipY / TILE_SIZE)) {
                s.armState = BArm::recoiling;
            }
        }
    } else if (s.armState == BArm::holding) {
        if (s.nyarGrabbedMs <= 0) {
            fx32 cs = fxCos(s.armAng), sn = fxSin(s.armAng);
            s.nyarThrowVxQ = cs * 230;
            s.nyarThrowVyQ = sn * 230;
            s.nyarThrowMs = 360;
            damagePlayer(2, false, false, true);
            triggerShake(180, 3);
            s.armState = BArm::recoiling;
        }
    } else if (s.armState == BArm::recoiling) {
        s.armLenQ8 -= 220 * 256 * dt / 1000;
        if ((s.armLenQ8 >> 8) <= 20) {
            s.armLenQ8 = 0;
            s.armState = BArm::idle;
            s.armCdMs = p2 ? 1750 : 2400;
        }
    }

    // Sweeping orange heart beam (blocked by walls / pillars, deflectable)
    if (s.beamCdMs > 0) s.beamCdMs = std::max(0, s.beamCdMs - dt);
    if (s.beamHitCdMs > 0) s.beamHitCdMs = std::max(0, s.beamHitCdMs - dt);
    if (s.beamState == BBeam::idle && s.beamCdMs <= 0 && s.armState == BArm::idle) {
        s.beamState = BBeam::telegraph;
        s.beamTimerMs = 580;
        s.beamDir = (eRand() & 1) ? 1 : -1;
        s.beamAngQ8 = ((int32_t)c.ang - (int32_t)s.beamDir * RB(0.68)) * 256;
    } else if (s.beamState == BBeam::telegraph) {
        s.beamTimerMs -= dt;
        if (s.beamTimerMs <= 0) {
            s.beamState = BBeam::sweeping;
            s.beamTimerMs = 1950;
        }
    } else if (s.beamState == BBeam::sweeping) {
        s.beamTimerMs -= dt;
        s.beamAngQ8 += s.beamDir * ((BQ8(p2 ? 1.15 : 0.95) * dt) / 1000);
        bossBeamHitPlayer(c, 2, s.beamHitCdMs, s.beamEndX, s.beamEndY, s.beamAngQ8, 320, 16, 4, true);
        if (s.beamTimerMs <= 0) {
            s.beamState = BBeam::idle;
            s.beamCdMs = p2 ? 2900 : 3900;
        }
    }

    // Tear off dark chunks to create chaos spawns
    s.spawnTimerMs -= dt;
    if (s.spawnTimerMs <= 0) {
        s.spawnTimerMs = p2 ? 7200 : 9600;
        if (bossCountMinions(*c.r) < 6) bossSpawnNyarSpawns(c);
    }

    bossNyarRain(c);

    // 4th-wall-breaking taunts
    s.dialogueTimerMs -= dt;
    if (s.dialogueTimerMs <= 0 && s_nyarPoolCount > 0) {
        s.dialogueTimerMs = 8500;
        showToast(s_nyarPool[s.dialogueIdx % s_nyarPoolCount], Gfx::COL_PINK);
        s.dialogueIdx++;
    }
}

// Per-entity boss update, called by enemyStep for every living boss.
static bool bossUpdate(RoomData& r, EnemySpawn& e, int idx, int dt, int plx, int ply) {
    const auto* bd = Data::findBoss(e.defId);
    if (!bd) return false;
    BossRt& s = s_bs;
    BCtx c{ &r, &e, idx, dt, plx, ply, 0, 0, 1000, bossDamageOf(*bd), bossBaseSpeed(*bd), (int)(bd - &Data::BOSSES[0]), 0 };
    c.accent = bossAccentRgb(c.bi);
    c.ang = bossAimAt(e.x, e.y, plx, ply);
    c.dist = bossDist(e.x, e.y, plx, ply);
    e.flipX = false;

    // Hit-flash end clears the windup tint (Phaser clearTint)
    bool flashing = e.hitFlashMs > 0;
    if (s.prevFlash && !flashing) s.windupTinted = false;
    s.prevFlash = flashing;

    // Slow / wind / frost factors
    if (e.slowMs > 0) c.pm = c.pm * 500 / 1000;
    if (e.windSlowMs > 0) {
        e.windSlowMs -= dt;
        if (e.windSlowMs <= 0) e.windSlowMs = 0; else c.pm = c.pm * 350 / 1000;
    }
    if (e.frostSlowMs > 0) {
        e.frostSlowMs -= dt;
        if (e.frostSlowMs <= 0) e.frostSlowMs = 0; else c.pm = c.pm * 500 / 1000;
    }
    if (e.slowMs > 0) {
        e.slowMs -= dt;
        if (e.slowMs < 0) e.slowMs = 0;
    }

    // Contact damage (boss reach 20) against the player and summoned skeletons
    if ((c.bi == 6 || s_player.statuses[(int)Data::StatusEffectId::giant].remainingMs <= 0) && iDistSq(e.x - plx, e.y - ply) < 20 * 20) {
        damagePlayer(c.dmg, false, false, c.bi == 6);
    }
    for (auto& sk : s_skeletons) {
        if (!sk.active || sk.hitFlashMs > 0) continue;
        if (iDistSq(e.x - toInt(sk.xFx), e.y - toInt(sk.yFx)) < 18 * 18) damageSkeleton(sk, c.dmg);
    }

    if (e.hp * 2 < e.maxHp && s.phase == 1) {
        s.phase = 2;
        spawnBurst(e.x, e.y, bossAccentRgb(c.bi), 14);
    }

    if (c.bi == 6) {
        bossAiNyar(c);
        return true;
    }

    // Windup / dash (shared by the Hollow Stag charge and the Sludge Empress lunge)
    int half = B_HALF;
    if (s.windupMs > 0) {
        s.windupMs -= dt;
        bossStandStill(c, half);
        if (s.windupMs <= 0) {
            s.windupTinted = false;
            s.dashingMs = 340;
            int32_t dq = 165 * FX_ONE * c.pm / 1000;
            s.dashVxQ = fxMul(fxCos(c.ang), dq);
            s.dashVyQ = fxMul(fxSin(c.ang), dq);
        }
        return true;
    }
    if (s.dashingMs > 0) {
        s.dashingMs -= dt;
        bossMove(r, e, s.dashVxQ, s.dashVyQ, dt, half);
        if (s.dashingMs <= 0 && c.bi == 0) {
            s.windupTinted = false;
            s.idleMs = 3000;
        }
        return true;
    }

    s.aiTimer -= dt;
    if (c.bi == 1) {
        s.shieldAngQ8 += ((bossIsPhase2(e) ? BQ8(2.5) : BQ8(1.9)) * dt) / 1000;
    }
    switch (c.bi) {
        case 0: bossAiStag(c); break;
        case 1: bossAiCrystal(c); break;
        case 2: bossAiMothercap(c); break;
        case 3: bossAiSludge(c); break;
        case 4: bossAiWitch(c); break;
        case 5: bossAiEverheart(c); break;
        default: break;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Boss room flow: intro, Level 7 summon, death
// ---------------------------------------------------------------------------------------------

static void bossOnNewFloor() {
    s_bWhisperStep = 0;
    s_bs = BossRt{};
    bossLaughStop();
}

static void bossOnEnterRoom(RoomData& r, bool firstVisit) {
    s_bs = BossRt{};
    s_eRng ^= (uint32_t)(s_frame * 2654435761u) | 1u;
    if (r.type != RoomType::boss) return;
    if (s_floor.levelIndex == 6) {
        // The final boss room seals permanently on entry, even after defeating the boss.
        r.doorsLocked = true;
    }
    if (r.bossDefeated) {
        bossLaughStop();
        g_audio.setMusicTrack(bossNormalTrack());
        return;
    }
    bool fought = false;
    for (int i = 0; i < r.enemyCount; i++) {
        const EnemySpawn& e = r.enemies[i];
        if (e.isBoss && e.alive && e.hp > 0) fought = r.bossFought;
    }
    if (s_floor.levelIndex == 6 && !fought) {
        // Level 7 boss room starts eerily empty until the player steps inward
        r.nyarSummonPending = true;
        for (int i = 0; i < r.enemyCount; i++) if (r.enemies[i].isBoss) r.enemies[i].alive = false;
        bossLaughStop();
        g_audio.setMusicTrack(bossNormalTrack());
        return;
    }
    r.nyarSummonPending = false;
    r.doorsLocked = true;
    bool spawnedIn = false;
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.isBoss) continue;
        const auto* bd = Data::findBoss(e.defId);
        if (!bd) continue;
        const bool keep = fought && e.alive && e.hp > 0;
        const int16_t hp = keep ? e.hp : (int16_t)(bd->hp * 4);
        const int16_t x = keep ? e.x : 128, y = keep ? e.y : 88;
        e = EnemySpawn{};
        e.defId = bd->id;
        e.isBoss = true;
        e.alive = true;
        std::snprintf(e.uid, sizeof(e.uid), "boss"); // Phaser's uid, so co-op peers keep matching it
        e.x = x;
        e.y = y;
        e.xFx = toFx(x);
        e.yFx = toFx(y);
        e.hp = hp;
        e.maxHp = std::max(hp, (int16_t)(bd->hp * 4));
        enemyInitRuntime(e, i);
        s_bs.aiTimer = eRandRange(300, 900);
        g_save.discoverBoss(bd->id);
        r.bossFought = true;
        if (firstVisit && !keep) {
            e.spawnInMs = (int16_t)enemySpawnInTotalMs(e);
            spawnedIn = true;
        }
        char msg[96];
        std::snprintf(msg, sizeof(msg), "%s: %s", bd->name, bd->subtitle);
        showToast(msg, Gfx::COL_PINK);
    }
    if (spawnedIn) g_audio.playSfx(SfxId::enemy_spawn);
    if (s_floor.levelIndex == 6) {
        g_audio.setMusicTrack(MusicTrack::nyar_boss);
        bossLaughStart();
    } else {
        g_audio.setMusicTrack(MusicTrack::boss);
    }
}

static void bossStartSummon(RoomData& r) {
    r.nyarSummonPending = false;
    s_bs.summoning = true;
    s_bs.summonMs = 0;
    s_bs.summonTickMs = 0;
    r.doorsLocked = true;
    buildRoomTilemap();
    g_audio.playSfx(SfxId::boss_spawn);
    triggerShake(1100, 3);
    nyarHistLoad();
    uint32_t fought = s_nyarHist.fought, beaten = s_nyarHist.beaten;
    s_nyarHist.fought = fought + 1;
    nyarHistSave();
    buildNyarDialogue(fought, beaten);
    s_bs.dialogueIdx = 0;
    s_bs.dialogueTimerMs = 6500;
}

static void bossFinishSummon(RoomData& r) {
    s_bs.summoning = false;
    const auto* bd = Data::findBoss("nyarlathotep");
    int cx = (r.widthTiles * TILE_SIZE) / 2, cy = (r.heightTiles * TILE_SIZE) / 2;
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.isBoss || !bd) continue;
        e = EnemySpawn{};
        e.defId = bd->id;
        e.isBoss = true;
        e.alive = true;
        e.x = (int16_t)cx;
        e.y = (int16_t)cy;
        e.xFx = toFx(cx);
        e.yFx = toFx(cy);
        e.hp = (int16_t)(bd->hp * 4);
        e.maxHp = e.hp;
        enemyInitRuntime(e, i);
        std::snprintf(e.uid, sizeof(e.uid), "boss"); // Phaser's uid, so co-op peers keep matching it
        r.bossFought = true;
        g_save.discoverBoss(bd->id);
        break;
    }
    s_bs.armState = BArm::idle;
    s_bs.armLenQ8 = 0;
    triggerShake(450, 5);
    spawnBurst(cx, cy, 0xff8c1a, 24);
    spawnBurst(cx, cy, 0x7e22ce, 20);
    g_audio.playSfx(SfxId::explosion);
    g_audio.setMusicTrack(MusicTrack::nyar_boss);
    bossLaughStart();
    showToast(s_nyarOpening, Gfx::COL_ORANGE);
}

// Called once per frame before the enemies update (updateLevel7Events + Nyarlathotep side effects).
static void bossFrameUpdate(RoomData& r, int dt) {
    if (s_floor.levelIndex != 6) return;
    BossRt& s = s_bs;

    // Falling item rain / torn-off chunks animate even without a boss entity
    for (auto& ch : s.chunks) {
        if (!ch.active) continue;
        ch.t += dt;
        if (ch.t >= 240) {
            ch.active = false;
            if (r.type == RoomType::boss) {
                bossSpawnMinion(r, "eldritch_spawn", ch.tx, ch.ty);
                spawnBurst(ch.tx, ch.ty, 0x7e22ce, 8);
                spawnBurst(ch.tx, ch.ty, 0xff8c1a, 4);
            }
        }
    }
    for (auto& rd : s.rain) {
        if (!rd.active) continue;
        rd.t += dt;
        if (rd.t >= 360) {
            rd.active = false;
            if (r.type == RoomType::boss && !r.bossDefeated) {
                spawnBurst(rd.x, rd.y, 0x6ef3ff, 5);
                bossAddLoot(r, LootKind::item, rd.x, rd.y, rd.id, 1);
            }
        }
    }

    int px = toInt(s_player.xFx);
    if (s_player.gx == 0 && s_player.gy == 1) {
        if (px > 140 && s_bWhisperStep < 1) {
            s_bWhisperStep = 1;
            g_audio.playSfx(SfxId::boss_awaken);
            showToast("Something ancient shifts behind the far gate...", Gfx::COL_VIOLET);
        } else if (px > 290 && s_bWhisperStep < 2) {
            s_bWhisperStep = 2;
            showToast("Hundreds of unseen eyes follow your steps...", Gfx::COL_ORANGE);
        } else if (px > 440 && s_bWhisperStep < 3) {
            s_bWhisperStep = 3;
            showToast("The Crawling Chaos waits in the dark...", Gfx::COL_PINK);
        }
        return;
    }

    if (r.type == RoomType::boss && r.nyarSummonPending && !s.summoning && !r.bossDefeated && px >= 68) {
        bossStartSummon(r);
        netOnBossSummon(r);
    }
    if (s.summoning) {
        s.summonMs += dt;
        s.summonTickMs += dt;
        while (s.summonTickMs >= 50) {
            s.summonTickMs -= 50;
            int cx = (r.widthTiles * TILE_SIZE) / 2, cy = (r.heightTiles * TILE_SIZE) / 2;
            spawnBurst(cx + eRandRange(-24, 24), cy + eRandRange(-24, 24), 0x7e22ce, 1);
        }
        if (s.summonMs >= 1400) bossFinishSummon(r);
    }
}

// Boss part of killEnemy: rewards, door unlock, exit portal, Nyarlathotep cleanup.
static void bossOnDeath(RoomData& r, EnemySpawn& e) {
    int ex = e.x, ey = e.y;
    int bi = bossIndexOf(e);
    if (bi == 6) {
        for (int i = 0; i < r.enemyCount; i++) {
            EnemySpawn& m = r.enemies[i];
            if (&m == &e || !m.alive) continue;
            spawnBurst(m.x, m.y, 0xff8c1a, 5);
            m.alive = false;
        }
        for (auto& ch : s_bs.chunks) ch.active = false;
        recordNyarVictory();
        showToast("A vessel shatters... and yet, Wanderer, I am still behind your eyes.", Gfx::COL_YELLOW);
    }
    s_bs = BossRt{};
    r.bossDefeated = true;
    r.cleared = true;
    r.doorsLocked = (s_floor.levelIndex == 6);
    if (syncAnvilDoors()) showToast("Stone grinds somewhere on the floor...", Gfx::COL_GRAY);
    buildRoomTilemap();
    g_audio.playSfx(SfxId::boss_dead);
    bossLaughStop();
    g_audio.setMusicTrack(bossNormalTrack());
    bossAddLoot(r, LootKind::shard, ex - 16, ey, nullptr, scaleShardAmount(12));
    bossAddLoot(r, LootKind::item, ex + 16, ey, enemyRollItem(), 1);
    triggerArtifacts(Data::ArtifactTrigger::elite_kill);
    netReviveLongestDownedOnBossDefeat();
}

// ---------------------------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------------------------

// Decorative boss effects stop emitting once fewer than this many OAM entries remain, so enemy bullets, loot and the HUD stay visible.
static constexpr int B_OAM_RESERVE = 36;

static void bDot(int x, int y, uint32_t col, int scale = 256, int depth = -1) {
    if (Gfx::g_renderer.oamFree() < B_OAM_RESERVE) return;
    static const int16_t spark = projSpr("particle_spark");
    Gfx::Renderer::SpriteFx fx;
    fx.tint = col;
    fx.scaleX = fx.scaleY = scale;
    fx.depth = depth;
    Gfx::g_renderer.drawTopProjEx(x, y, spark, fx);
}
static void bLine(int x0, int y0, int x1, int y1, int spacing, uint32_t col) {
    int len = bossDist(x0, y0, x1, y1);
    if (len < 1) return;
    int n = len / spacing;
    for (int i = 1; i <= n; i++) bDot(x0 + ((x1 - x0) * i) / n, y0 + ((y1 - y0) * i) / n, col);
}
static void bRing(int cx, int cy, int rad, int n, uint32_t col, int16_t phase = 0) {
    for (int k = 0; k < n; k++) {
        int16_t a = (int16_t)((BRAD_FULL * k) / n + phase);
        bDot(cx + toInt(fxCos(a) * rad), cy + toInt(fxSin(a) * rad), col);
    }
}
static void bBeam(int x0, int y0, int x1, int y1) {
    int len = bossDist(x0, y0, x1, y1);
    int16_t a = bossAimAt(x0, y0, x1, y1);
    int n = len / 12;
    for (int i = 1; i <= n && Gfx::g_renderer.oamFree() >= B_OAM_RESERVE; i++) Gfx::g_renderer.drawTopLaserSeg(x0 + ((x1 - x0) * i) / n, y0 + ((y1 - y0) * i) / n, a);
    Gfx::g_renderer.drawTopLaserFlare(x1, y1);
}

// Nyarlathotep (updateNyarlathotepBoss steps 1-5): the real sprite stays invisible in Phaser and the figure is drawn procedurally. Here the
// body (arms, torso, cloak, head, horns, shoulder eyes) is baked into 6 looping frames (tools/export_nyar_art.mjs); the slit eyes, heart glow
// and the 12 undulating tentacles are drawn live on top of / behind it.
static int16_t s_nyOffBase[12], s_nyOffTotal[12], s_nyOffWave[12][4];
static bool s_nyOffInit = false;

static void bossDrawNyarBody(const EnemySpawn& e, int ex, int ey) {
    if (!s_nyOffInit) {
        s_nyOffInit = true;
        for (int t = 0; t < 12; t++) {
            s_nyOffBase[t] = RB(t * 0.7);
            s_nyOffTotal[t] = RB(t * 1.4);
            for (int j = 0; j < 4; j++) s_nyOffWave[t][j] = RB(t * 1.3 - (1.5 * (j + 1)) * 0.9);
        }
    }
    const bool hit = e.hitFlashMs > 0;
    const int frame = (int)((s_eTimeMs / Gfx::NyarArt::FRAME_MS) % Gfx::NyarArt::FRAMES);
    Gfx::g_renderer.drawTopNyarBody(ex, ey, frame, hit);

    // Piercing slit eyes (they dim periodically) and the forehead fissure eye
    const int hx = ex + Gfx::NyarArt::HEAD_DX[frame], hy = ey - 28 + Gfx::NyarArt::HEAD_DY[frame];
    const int eyeScale = fxSin(ePhase(PHK(0.006))) > -2867 ? 150 : 80; // sin > -0.7: glow 0.95, else 0.35
    bDot(hx - 4, hy - 4, 0xff8c1a, eyeScale, 9500);
    bDot(hx + 3, hy - 4, 0xff8c1a, eyeScale, 9500);
    bDot(hx, hy - 8, 0xff47b6, 110, 9500);
    // Searing heart: pulsing glow (heartPulse = 5.5 +- 1.4, halo radius heartPulse + 5)
    const int pulse = (fxSin(ePhase(PHK(0.008))) * 22) >> FX_SHIFT;
    Gfx::g_renderer.drawTopGlow(ex, ey - 2, 168 + pulse, 0xff6b1a, true);

    // 12 whip-like tentacles radiating in every direction, behind the body
    constexpr int16_t kSwayA = RB(0.22);
    constexpr int16_t kWaveA = RB(0.45);
    for (int t = 0; t < 12; t++) {
        if (Gfx::g_renderer.oamFree() < B_OAM_RESERVE) return;
        const int16_t baseA = (int16_t)((BRAD_FULL * t) / 12 + ((fxSin(ePhase(PHK(0.0011), s_nyOffBase[t])) * kSwayA) >> FX_SHIFT));
        const int total = 44 + ((fxSin(ePhase(PHK(0.0026), s_nyOffTotal[t])) * 12) >> FX_SHIFT);
        for (int j = 0; j < 4; j++) {
            const int frac100 = 25 * (j + 1);
            const int16_t wave = (int16_t)(((fxSin(ePhase(PHK(0.0042), s_nyOffWave[t][j])) * ((kWaveA * frac100) / 100)) >> FX_SHIFT));
            const int16_t sa = (int16_t)(baseA + wave);
            const int rad = 16 + (total * frac100) / 100;
            const int thick10 = std::max(15, ((100 - (frac100 * 78) / 100) * 75) / 100); // line width x10
            const int scale = ((thick10 + 25) * 8) / 5; // halo radius (thick + 2.5) / 2 of an 8 px radius blob
            Gfx::g_renderer.drawTopNyarBlob(ex + toInt(fxCos(sa) * rad), ey + toInt(fxSin(sa) * rad), 0, scale, hit);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// First-visit entrances of the floor 1-6 bosses (Phaser drawBossSpawnFx / updateBossSpawnSprite), 1600 ms. Everything is a pure function of t
// (Q8, 0..256) and drawn under the boss. The OBJ layer has no alpha: floor shapes are flat discs (50% hardware blend where the reference is
// translucent and nothing lies under them), lines / outlines / particles are tinted spark / star sprites that shrink away over the last 15% of t,
// and the body is cropped / dithered / scaled by drawTopBossFx. At most ~30 sprites and 12 particle + 3 disc colours per frame.
// ---------------------------------------------------------------------------------------------

static constexpr int BS_FLOOR = 5500;      // floor discs (stacked ones add +10 each), under every actor
static constexpr int BS_PART_LOW = 5600;   // floor-level specks
static constexpr int BS_PART_HIGH = 8500;  // rising specks, still under the boss (depth 9000)
static constexpr uint8_t BS_BEAT[3] = { 77, 141, 205 };                          // Everheart heartbeats at t = 0.3 / 0.55 / 0.8
static constexpr uint32_t BS_BEAT_COL[3] = { 0xff47b6, 0xf43f5e, 0xfda4af };

static int bsRamp(int t, int fromPct, int lenPct) { return clampInt((t * 100 - fromPct * 256) / lenPct, 0, 256); } // clamp01((t - from) / len)
static int bsEase(int t) { const int inv = 256 - t; return 256 - ((inv * inv * inv) >> 16); }                    // 1 - (1 - t)^3
static int bsFade(int t) { return t > 217 ? ((256 - t) * 256) / 39 : 256; }                                       // everything fades over the last 15%

static void bsPt(int x, int y, uint32_t col, int scale256, int fade, bool star, int depth) {
    const int s = (scale256 * fade) >> 8;
    if (s < 80 || Gfx::g_renderer.oamFree() < B_OAM_RESERVE) return;
    Gfx::g_renderer.drawTopParticle(x, y, star, col, false, s, depth);
}
// Particle on the ellipse (rx, ry) around cx, cy at angle a
static void bsPtE(int cx, int cy, int16_t a, int rx, int ry, uint32_t col, int scale256, int fade, bool star, int depth) {
    bsPt(cx + toInt(fxCos(a) * rx), cy + toInt(fxSin(a) * ry), col, scale256, fade, star, depth);
}
// Floor ellipse with radii in 1/16 px. alpha256 < 230 draws it 50% blended with the colour pre-dimmed to alpha * colour + 0.5 * floor.
static void bsDisc(int x, int y, int rxQ4, int ryQ4, int fade, uint32_t col, int alpha256, int depth) {
    rxQ4 = (rxQ4 * fade) >> 8;
    ryQ4 = (ryQ4 * fade) >> 8;
    if (rxQ4 < 16 || ryQ4 < 8 || Gfx::g_renderer.oamFree() < B_OAM_RESERVE) return;
    const bool blend = alpha256 < 230;
    if (blend) {
        const int k = std::min(256, alpha256 * 2);
        col = (((((col >> 16) & 255) * k) >> 8) << 16) | (((((col >> 8) & 255) * k) >> 8) << 8) | ((((col & 255) * k) >> 8));
    }
    Gfx::g_renderer.drawTopFloorDisc(x, y, rxQ4, ryQ4, col, blend, depth);
}

// Floor effects of each entrance, cx / cy = the spot on the floor (screen px).
static void bossDrawSpawnFx(int bi, int cx, int cy, int t) {
    const int F = bsFade(t);
    switch (bi) {
        case 0: { // hollow_stag: moonlight column, soil, 8 thorny roots, drifting leaves
            const int open = bsRamp(t, 0, 25);
            const int colH = (64 * bsRamp(t, 0, 30)) >> 8;
            bsDisc(cx, cy, (352 * open) >> 8, (128 * open) >> 8, F, 0x0b1a2e, 141, BS_FLOOR);
            if (colH >= 4) {
                bsDisc(cx, cy - colH / 2, 224, colH * 8, F, 0xcfe8ff, 56, BS_FLOOR + 10);
                bsDisc(cx, cy - colH / 2, 80, colH * 8, F, 0xffffff, 77, BS_FLOOR + 20);
            }
            const int grow = bsRamp(t, 0, 60);
            for (int i = 0; i < 8; i++) {
                const int16_t a = (int16_t)((BRAD_FULL * i) / 8 + 1825);
                const int len = (30 * grow * (179 + 38 * ((i * 5) % 3))) >> 16;
                if (len < 1) continue;
                for (int seg = 2; seg <= 4; seg += 2) { // 4 wiggling segments -> the middle and the tip
                    const int f = seg * 64;
                    const int wig = (fxSin((int16_t)(t * 183 + i * 8866 + seg * 5215)) * 3 * f) >> 20;
                    const int lf = (len * f) >> 8;
                    const int x = cx + toInt(fxCos(a) * lf) - toInt(fxSin(a) * wig);
                    const int y = cy + (((toInt(fxSin(a) * lf) + toInt(fxCos(a) * wig)) * 154) >> 8);
                    bsPt(x, y, seg == 2 ? 0x3b2a1a : 0x6b4a2b, 256, F, seg == 2, BS_PART_LOW);
                }
            }
            for (int j = 0; j < 5; j++) {
                const int i = j * 2 + 1;
                const int16_t a = (int16_t)(i * 10952 + t * 61);
                const int rise = (t * 55 * (3 + (i & 3)) / 1536 + i * 9) % 60;
                bsPt(cx + toInt(fxCos(a) * (8 + ((i * 7) % 5) * 5)), cy - 6 - rise, (j & 1) ? 0x4ade80 : 0x86efac, 256, F, false, BS_PART_HIGH);
            }
        } break;
        case 1: { // crystal_guardian: 8 shards fold inward, prismatic ring
            static constexpr uint32_t kCol[4] = { 0xf9a8d4, 0x67e8f9, 0xc4b5fd, 0xfde68a };
            const int open = bsRamp(t, 0, 20);
            bsDisc(cx, cy, (368 * open) >> 8, (144 * open) >> 8, F, 0x1e1b4b, 128, BS_FLOOR);
            const int r = 6 + (34 * (256 - bsEase(t))) / 256;
            const int size256 = (8 * (256 - ((141 * t) >> 8)) * bsRamp(t, 0, 15)) >> 8; // 8 px * (1 - 0.55 t), px x 256
            for (int i = 0; i < 8; i++) {
                bsPtE(cx, cy - 4, (int16_t)(i * 4096 + t * 24), r, (r * 154) >> 8, kCol[i & 3], size256 / 5, F, true, BS_PART_HIGH); // 5 px star cell
            }
            const int rx = 6 + ((35 * t) >> 8);
            for (int k = 0; k < 10; k++) {
                bsPtE(cx, cy - 4, (int16_t)((BRAD_FULL * k) / 10), rx, (rx * 154) >> 8, kCol[((t * 12) >> 8) & 3], 256, F, false, BS_PART_LOW);
            }
        } break;
        case 2: { // mothercap: spore puffs, 8 mushrooms popping up, drifting specks
            const int open = bsRamp(t, 0, 30);
            bsDisc(cx, cy, (416 * open) >> 8, (160 * open) >> 8, F, 0x3b0a45, 115, BS_FLOOR);
            const int ring = 8 + ((30 * bsEase(t)) >> 8);
            for (int i = 0; i < 6; i++) {
                const int16_t a = (int16_t)((BRAD_FULL * i) / 6 + t * 16);
                const int sw = fxSin((int16_t)(t * 285 + i * 5215));
                const int rQ4 = sw > 1365 ? 80 : (sw < -1365 ? 32 : 56); // radius 3 +- 2 px in 3 steps (shares affine matrices)
                bsDisc(cx + toInt(fxCos(a) * ring), cy - 6 + (toInt(fxSin(a) * ring) >> 1), rQ4, rQ4, F, 0xe9d5ff, 90, BS_FLOOR + 10);
            }
            for (int i = 0; i < 8; i++) {
                const int pop = bsRamp(t, 12 + 4 * i, 25);
                if (pop <= 0) continue;
                const int16_t a = (int16_t)(i * 4096 + 2086);
                const int px = cx + toInt(fxCos(a) * 30), py = cy + toInt(fxSin(a) * 15);
                bsPt(px, py - ((5 * pop) >> 9), 0xfde68a, 256, F, false, BS_PART_LOW);
                bsPt(px, py - ((5 * pop) >> 8), (i & 1) ? 0xc084fc : 0xf472b6, ((pop * 4 + 255) >> 8) * 115, F, true, BS_PART_HIGH); // cap: 4 sizes
            }
            for (int j = 0; j < 5; j++) {
                const int i = j * 3;
                const int16_t a = (int16_t)(i * 9909);
                const int rise = ((t * (28 + 10 * (i % 5)) * 3) / 896 + i * 7) % 56;
                bsPt(cx + toInt(fxCos(a) * (6 + (i * 11) % 28)), cy - rise, 0xf5d0fe, 256, F, false, BS_PART_HIGH);
            }
        } break;
        case 3: { // sludge_empress: acid pool, bubbles, drips
            const int open = bsRamp(t, 0, 30);
            bsDisc(cx, cy + 2, (448 * open) >> 8, (176 * open) >> 8, F, 0x86efac, 256, BS_FLOOR);       // rim
            bsDisc(cx, cy + 2, (432 * open) >> 8, (160 * open) >> 8, F, 0x14532d, 256, BS_FLOOR + 10);   // pool
            bsDisc(cx, cy + 2, (352 * open) >> 8, (128 * open) >> 8, F, 0x1c9248, 256, BS_FLOOR + 20);   // lighter inner (pre-mixed, nothing to blend with)
            for (int i = 0; i < 6; i++) {
                const int ph = ((t * 16) / 5 + i * 95) & 255; // (t * 3.2 + i * 0.37) % 1
                if (ph > 230) continue;                        // popped
                const int16_t a = (int16_t)(i * 12516);
                const int bx = cx + toInt(fxCos(a) * (6 + (i % 4) * 6));
                const int by = cy + 2 + toInt(fxSin(a) * (2 + (i % 3) * 2)) - ((ph * 4) >> 8);
                bsPt(bx, by, 0xbbf7d0, (512 + 7 * ((ph >> 6) * 64 + 32)) / 5, F, true, BS_PART_LOW); // grows 2 -> 9 px in 4 steps
            }
            static constexpr int8_t kDrip[4] = { 0, 2, 3, 5 };
            const int drip = bsRamp(t, 30, 50), dripFade = 256 - bsRamp(t, 80, 20);
            for (int k = 0; k < 4; k++) {
                const int i = kDrip[k];
                const int dl = ((4 + (i % 3) * 4) * drip * dripFade) >> 16;
                if (dl >= 1) bsPt(cx - 15 + i * 6, cy - 12 - dl, 0x4ade80, 256, F, false, BS_PART_HIGH);
            }
        } break;
        case 4: { // clockwork_witch: brass clock face spins up, gear teeth, final time-stop ring
            const int open = bsRamp(t, 0, 25);
            const int rxQ4 = (384 * open) >> 8, ryQ4 = (230 * open) >> 8;
            bsDisc(cx, cy, rxQ4, ryQ4, F, 0xfbbf24, 256, BS_FLOOR);                                       // rim
            bsDisc(cx, cy, std::max(0, rxQ4 - 32), std::max(0, ryQ4 - 19), F, 0x451a03, 256, BS_FLOOR + 10); // face
            const int rx = (24 * open) >> 8, ry = (rx * 154) >> 8;
            if (rx >= 4) {
                for (int i = 0; i < 12; i++) bsPtE(cx, cy, (int16_t)((BRAD_FULL * i) / 12), (rx * 230) >> 8, (ry * 230) >> 8, 0xfde68a, 256, F, false, BS_PART_LOW);
                const int16_t ma = (int16_t)(t * 384 - 8192); // minute hand: 3 turns
                for (int k = 1; k <= 3; k++) bsPtE(cx, cy, ma, (rx * k) >> 2, (ry * k) >> 2, 0xfef3c7, 256, F, false, BS_PART_LOW + 10);
                const int16_t ha = (int16_t)(t * 64 - 8192); // hour hand: half a turn
                bsPtE(cx, cy, ha, (rx * 22) / 100, (ry * 22) / 100, 0xf59e0b, 256, F, false, BS_PART_LOW + 10);
                bsPtE(cx, cy, ha, (rx * 45) / 100, (ry * 45) / 100, 0xf59e0b, 256, F, false, BS_PART_LOW + 10);
                if (t <= 200) {
                    for (int i = 0; i < 6; i++) { // gear teeth orbit in opposite directions
                        bsPtE(cx, cy, (int16_t)((BRAD_FULL * i) / 6 + ((i & 1) ? -t : t) * 51), (rx * 302) >> 8, (ry * 302) >> 8, 0xb45309, 256, F, false, BS_PART_LOW);
                    }
                }
            }
            if (t > 200) {
                const int p = bsRamp(t, 78, 22);
                const int pr = 24 + ((60 * p) >> 8);
                for (int i = 0; i < 10; i++) {
                    bsPtE(cx, cy, (int16_t)((BRAD_FULL * i) / 10), pr, (pr * 154) >> 8, 0xfbbf24, 320, ((256 - p) * F) >> 8, false, BS_PART_HIGH);
                }
            }
        } break;
        case 5: { // withered_everheart: crimson floor, 10 thorned vines creep out and wither, three heartbeat rings
            const int open = bsRamp(t, 0, 20);
            bsDisc(cx, cy, (400 * open) >> 8, (144 * open) >> 8, F, 0x1a0510, 154, BS_FLOOR);
            const int creep = bsRamp(t, 0, 55);
            const int wither = 256 - ((102 * bsRamp(t, 70, 30)) >> 8);
            for (int i = 0; i < 10; i++) {
                const int16_t a = (int16_t)((BRAD_FULL * i) / 10 + 1043);
                const int len = (34 * creep * wither * (179 + 26 * ((i * 3) % 4))) >> 24;
                if (len < 1) continue;
                bsPtE(cx, cy, a, (len * 140) >> 8, (len * 84) >> 8, (i & 1) ? 0x581c3a : 0x3b0a24, 256, F, true, BS_PART_LOW); // vine
                bsPtE(cx, cy, a, len, (len * 154) >> 8, 0x7f1d4e, 256, F, false, BS_PART_LOW + 10);                             // thorn tip
            }
            for (int b = 0; b < 3; b++) {
                const int p = ((t - BS_BEAT[b]) * 256) / 51; // 0.2 of t per beat
                if (p < 0 || p > 256) continue;
                const int rr = 8 + ((34 * p) >> 8);
                for (int k = 0; k < 8; k++) {
                    bsPtE(cx, cy - 2, (int16_t)((BRAD_FULL * k) / 8), rr, (rr * 141) >> 8, BS_BEAT_COL[b], 384, ((256 - p) * F) >> 8, false, BS_PART_HIGH);
                }
            }
        } break;
        default: break;
    }
}

// Body of each entrance (updateBossSpawnSprite): scale (scaleY 0 = scaleX), kept top rows, dither alpha (0..16) and downward offset in px.
static void bossSpawnSprite(int bi, int t, int& scaleX, int& scaleY, int& crop, int& alpha16, int& yOff) {
    const int E = bsEase(t);
    alpha16 = bsRamp(t, 20, 60) >> 4;
    switch (bi) {
        case 0: // scanned in from the antlers down
            crop = (bsRamp(t, 25, 60) * 32 + 255) >> 8;
            alpha16 = 16;
            break;
        case 1: { // prismatic flicker
            const int flick = fxSin((int16_t)(t * 1426)) > -1229 ? 256 : 115; // sin(70 t) > -0.3 ? 1 : 0.45
            alpha16 = ((bsRamp(t, 30, 50) * flick) >> 8) >> 4;
        } break;
        case 2: { // swells up with a squash-and-stretch wobble
            const int grow = 64 + ((192 * E) >> 8);
            const int wob = (((fxSin((int16_t)(t * 570)) * 36) >> 12) * (256 - t)) >> 8; // 0.14 sin(28 t) (1 - t)
            scaleX = (grow * (256 + wob)) >> 8;
            scaleY = (grow * (256 - wob)) >> 8;
            alpha16 = bsRamp(t, 10, 40) >> 4;
        } break;
        case 3: // rises out of the pool: top rows only, sunk by the hidden rest so the visible bottom stays at the pool surface
            crop = (bsRamp(t, 30, 62) * 32 + 255) >> 8;
            yOff = 32 - crop;
            alpha16 = 16;
            break;
        case 4: // stutters into place in 16 time-skip steps
            alpha16 = t < 90 ? 0 : ((((t * 16) >> 8) % 3) == 0 ? 5 : 16);
            break;
        case 5: { // swells with three heartbeats
            int pulse = 0;
            for (int b = 0; b < 3; b++) {
                const int d = std::abs(t - (int)BS_BEAT[b]);
                if (d >= 26) continue;
                const int xx = (d * 20 * d * 20) >> 8; // ((t - beat) / 0.05)^2 in Q8
                pulse += 65536 / (256 + xx + ((xx * xx) >> 9)); // ~ exp(-x^2)
            }
            scaleX = ((179 + ((77 * E) >> 8)) * (256 + ((31 * pulse) >> 8))) >> 8;
            alpha16 = bsRamp(t, 10, 40) >> 4;
        } break;
        default: break;
    }
}

static void bossDrawEntity(const RoomData& r, const EnemySpawn& e, int ex, int ey) {
    const auto* bd = Data::findBoss(e.defId);
    if (!bd) return;
    int bi = (int)(bd - &Data::BOSSES[0]);
    if (bi == 1 && e.spawnInMs <= 0) {
        int count = bossIsPhase2(e) ? 3 : 2;
        int shieldSpr = Assets::findEnvSprite("obj_crystal_shield");
        for (int k = 0; k < count; k++) {
            int ox, oy;
            int16_t oa;
            bossShieldOrb(e, k, ox, oy, oa);
            Gfx::g_renderer.drawTopEnvRot(ox - e.x + ex, oy - e.y + ey, shieldSpr, (int16_t)(oa + BRAD_QUARTER));
        }
    }
    if (bi == 6) {
        bossDrawNyarBody(e, ex, ey);
        (void)r;
        return;
    }
    bool flash = e.hitFlashMs > 0;
    uint32_t tint = 0;
    if (!flash) {
        if (s_bs.windupMs > 0 && s_bs.windupTinted) tint = s_bs.windupTint;
        else if (e.slowMs > 0) tint = 0x55ff88;
        else if (e.windSlowMs > 0 || e.frostSlowMs > 0) tint = 0x7dd3fc;
    }
    int frame = (int)((s_eTimeMs / 280u) & 1u);
    int spr = Assets::findBossSprite(bd->spriteKey);
    int scaleX = 256, scaleY = 0, crop = 32, alpha16 = 16, yOff = 0;
    if (e.spawnInMs > 0) {
        const int t = 256 - (e.spawnInMs * 256) / BOSS_SPAWN_IN_MS;
        bossDrawSpawnFx(bi, ex, ey + 4, t);
        bossSpawnSprite(bi, t, scaleX, scaleY, crop, alpha16, yOff);
    }
    Gfx::g_renderer.drawTopBossFx(ex, ey + yOff, spr, frame, false, flash, tint, scaleX, crop, alpha16, scaleY);
    (void)r;
}

static void bossDrawEffects(const RoomData& r, int camX, int camY) {
    const BossRt& s = s_bs;
    const EnemySpawn* boss = nullptr;
    for (int i = 0; i < r.enemyCount; i++) if (r.enemies[i].alive && r.enemies[i].isBoss) { boss = &r.enemies[i]; break; }
    int bi = boss ? bossIndexOf(*boss) : -1;

    if (boss && bi == 4) {
        int bx = boss->x - camX, by = boss->y - camY;
        if (s.witchState == BBeam::telegraph) {
            int16_t a = (int16_t)(s.witchAngQ8 >> 8);
            bLine(bx, by, bx + toInt(fxCos(a) * 200), by + toInt(fxSin(a) * 200), 14, 0xffd275);
        } else if (s.witchState == BBeam::sweeping) {
            bBeam(bx, by, s.witchEndX - camX, s.witchEndY - camY);
        }
    }

    if (boss && bi == 5) {
        for (const auto& th : s.thorns) {
            if (!th.active) continue;
            int tx = th.x - camX, ty = th.y - camY;
            if (!th.erupted) {
                bRing(tx, ty, 14, 6, 0xff47b6);
                int grow = 850 - th.timerMs;
                if (grow > 0) Gfx::g_renderer.drawTopTremorCircle(tx, ty, std::max(32, (grow * 478) / 850));
            } else if (th.timerMs > 100 || (s_frame & 2)) {
                Gfx::g_renderer.drawTopBlackhole(tx, ty, 478);
            }
        }
        for (const auto& p : s.pulses) {
            if (!p.active) continue;
            int rad = p.radQ8 >> 8;
            bRing(p.x - camX, p.y - camY, rad, std::max(8, std::min(20, rad / 5)), 0xff47b6);
        }
        if (s.tetherMs > 0) {
            const int tx = s_netFollowerView ? s_netTetherX : toInt(s_player.xFx), ty = s_netFollowerView ? s_netTetherY : toInt(s_player.yFx);
            bLine(boss->x - camX, boss->y - camY, tx - camX, ty - camY, 10, 0xff47b6);
        }
    }

    if (boss && bi == 6) {
        int bx = boss->x - camX, by = boss->y - camY;
        if (s.armState != BArm::idle && s.armLenQ8 > 0) {
            // Curving grabbing tentacle-arm: violet-haloed black segments with an orange grasping tip
            int len = s.armLenQ8 >> 8;
            int16_t perp = (int16_t)(s.armAng + BRAD_QUARTER);
            int tipX = bx, tipY = by;
            for (int sIdx = 1; sIdx <= 8; sIdx++) {
                int frac100 = (sIdx * 100) / 8;
                int curve = (fxSin(ePhase(PHK(0.01), (int32_t)((BRAD_HALF * frac100) / 100))) * 10 * (100 - (frac100 * 40) / 100)) / 100 >> FX_SHIFT;
                int ax = bx + toInt(fxCos(s.armAng) * ((len * frac100) / 100)) + toInt(fxCos(perp) * curve);
                int ay = by + toInt(fxSin(s.armAng) * ((len * frac100) / 100)) + toInt(fxSin(perp) * curve);
                int thick10 = std::max(40, ((100 - frac100 / 2) * 110) / 100);
                Gfx::g_renderer.drawTopNyarBlob(ax, ay, 1, (thick10 * 16) / 10 + 48, false, 9100);
                tipX = ax;
                tipY = ay;
            }
            Gfx::g_renderer.drawTopNyarBlob(tipX, tipY, 2, 208, false, 9150);
        }
        if (s.beamState == BBeam::telegraph) {
            int16_t a = (int16_t)(s.beamAngQ8 >> 8);
            bLine(bx, by, bx + toInt(fxCos(a) * 260), by + toInt(fxSin(a) * 260), 16, 0xff8c1a);
        } else if (s.beamState == BBeam::sweeping) {
            bBeam(bx, by, s.beamEndX - camX, s.beamEndY - camY);
        }
    }

    for (const auto& ch : s.chunks) {
        if (!ch.active) continue;
        int u = (ch.t * 256) / 240;
        int inv = 256 - u;
        int ease = 256 - (inv * inv) / 256;
        int x = ch.sx + ((ch.tx - ch.sx) * ease) / 256 - camX;
        int y = ch.sy + ((ch.ty - ch.sy) * ease) / 256 - camY;
        // Torn-off chunk: black orb with a violet outline shrinking to 0.7 while it flies out
        Gfx::g_renderer.drawTopNyarBlob(x, y, 1, 240 - (ease * 72) / 256, false, 10000);
    }
    for (const auto& rd : s.rain) {
        if (!rd.active) continue;
        int u = (rd.t * 256) / 360;
        int dy = 54 - (54 * ((u * u) / 256)) / 256;
        // Landing shadow (Phaser: 10x4 black ellipse at 0.7 alpha)
        Gfx::g_renderer.drawTopNyarBlob(rd.x - camX, rd.y + 4 - camY, 3, 160, false, 5000, true, 64);
        InventoryItem tmp = createItemInstance(rd.id);
        const char* key = tmp.iconKey ? tmp.iconKey : "item_shard";
        Gfx::g_renderer.drawTopItem(rd.x - camX, rd.y - dy - camY, Assets::findItemIcon(key));
    }
    if (s.summoning) {
        // Summoning circle: violet outer ring, orange inner ring and six orbiting orange sparks
        int cx = (r.widthTiles * TILE_SIZE) / 2 - camX, cy = (r.heightTiles * TILE_SIZE) / 2 - camY;
        int t256 = std::min(256, (s.summonMs * 256) / 1400);
        bRing(cx, cy, (42 * t256) >> 8, 20, 0x7e22ce);
        bRing(cx, cy, (26 * (256 - (t256 * 35) / 100)) >> 8, 12, 0xff8c1a);
        int16_t rot = (int16_t)((t256 * (BRAD_FULL * 3 / 2)) >> 8);
        bRing(cx, cy, (34 * t256) >> 8, 6, 0xff8c1a, rot);
    }
}
