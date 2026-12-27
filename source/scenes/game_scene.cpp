#include "scenes.hpp"
#include "../core/fixed.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../core/rng.hpp"
#include "../data/biomes.hpp"
#include "../data/enemies.hpp"
#include "../data/items.hpp"
#include "../data/weapons.hpp"
#include "../data/room_templates.hpp"
#include "../game/types.hpp"
#include "../game/dungeon_gen.hpp"
#include "../game/items.hpp"
#include "game_hud.hpp"
#include "../game/puzzles.hpp"
#include "../game/achievements.hpp"
#include "../gfx/nyar_art.hpp"
#include "../game/room_layout.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../gfx/asset_ids.hpp"
#include "../net/net.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>

using namespace Game;

static FloorData s_floor;
static PlayerState s_player;
struct SlimeSplatter {
    bool active = false;
    bool fromEnemy = false;
    int16_t x = 0;
    int16_t y = 0;
    int16_t radius = 17;
    int16_t lifeMs = 0;
};
static constexpr int MAX_SLIME_SPLATTERS = 16;
static SlimeSplatter s_slimeSplatters[MAX_SLIME_SPLATTERS];

struct SummonedSkeleton {
    bool active = false;
    fx32 xFx = 0;
    fx32 yFx = 0;
    int16_t hp = 10;
    int16_t attackCooldownMs = 0;
    int16_t hitFlashMs = 0;
    int8_t formationIndex = 0;
    bool flipX = false;
};
struct DecoyPlush {
    bool active = false;
    int16_t x = 0;
    int16_t y = 0;
    int16_t timerMs = 0;
    bool visual = false; // a teammate's: only shown
};
static constexpr int MAX_DECOYS = 4;
static DecoyPlush s_decoys[MAX_DECOYS];

struct MeteorStrike {
    bool active = false;
    int16_t delayMs = 0;
    int16_t fallMs = 0;
    int16_t blazeMs = 0;
    int16_t mx = 0;
    int16_t my = 0;
    bool visual = false; // a teammate's: only shown
};
static constexpr int MAX_METEORS = 6;
static MeteorStrike s_meteors[MAX_METEORS];

struct RainDrop {
    bool active = false;
    int32_t xFx = 0;
    int32_t yFx = 0;
    int16_t targetY = 0;
};
struct WindStreak {
    bool active = false;
    int32_t xFx = 0;
    int16_t y = 0;
    int16_t vxPxPerSec = 280;
    int16_t lifeMs = 0;
    int16_t maxLifeMs = 700;
};
static constexpr int MAX_RAIN_DROPS = 28;
static constexpr int RAIN_DROPS_ACTIVE = MAX_RAIN_DROPS / 2; // DS shows half of Phaser-style rain density
static constexpr int MAX_WIND_STREAKS = 16;
static RainDrop s_rainDrops[MAX_RAIN_DROPS];
static int s_rainStepMs = 0; // time the drops have not been moved by yet
static WindStreak s_windStreaks[MAX_WIND_STREAKS];
static uint32_t s_floorWeatherElapsedMs = 0;
static uint32_t s_roomWeatherOffsets[GRID_SIZE][GRID_SIZE];
static int s_roomWindTimers[GRID_SIZE][GRID_SIZE];
static int s_acidRainDmgTimerMs = 7000;
static int s_playerWindSlowMs = 0;
static int s_playerHitFlashMs = 0;

struct CloudbreakerStep {
    bool active = false;
    int16_t delayMs = 0;
    int16_t lifeMs = 0; // 280ms grow animation once triggered
    int16_t x = 0;
    int16_t y = 0;
};
static constexpr int MAX_CB_STEPS = 18;
static CloudbreakerStep s_cbSteps[MAX_CB_STEPS];
static constexpr int MAX_NET_CB_STEPS = 9;
static CloudbreakerStep s_netCbSteps[MAX_NET_CB_STEPS]; // a teammate's: only shown
static uint32_t s_cbHitMask = 0;

struct CometTrailNode {
    bool active = false;
    int16_t x = 0;
    int16_t y = 0;
    int16_t lifeMs = 0;
    uint32_t hitMask = 0;
};
static constexpr int MAX_COMET_NODES = 16;
static CometTrailNode s_cometNodes[MAX_COMET_NODES];
static int s_cometTrailActiveMs = 0;
static int s_cometTrailAccumMs = 0;

// Umbral Lance charge (replaces the dash while the lance is held)
static int s_lanceMs = 0;
static int16_t s_lanceAngle = 0;
static int s_lanceStabMs = 0;
static int s_lanceSlot = 0;
static bool s_lanceDurabilityPaid = false;
static uint16_t s_lanceHitMask = 0, s_lanceImpaleMask = 0;

static constexpr int MAX_SKELETONS = 4;
static SummonedSkeleton s_skeletons[MAX_SKELETONS];

static Projectile s_projs[MAX_PROJECTILES];
static bool s_netVisualProj = false; // wNewProj marks the shots it spawns as visual-only while a teammate's attack is replayed
static uint32_t s_netReplayOwner = 0;
static bool s_netFollowerView = false; // co-op: another peer simulates the room on screen (set by netUpdate)
static int s_netTetherX = 0, s_netTetherY = 0; // the simulator's life-drain target
static Particle s_parts[MAX_PARTICLES];
static bool s_isTutorial = false;
static bool s_paused = false;
static bool s_shopOpen = false;
static bool s_mapExpanded = false;
static int s_pauseCursor = 0;
static int s_shopCursor = 0;
static int s_shakeMs = 0;
static int s_shakeMag = 2;
static int s_giantStepShakeCooldownMs = 0;
static int s_giantStompCooldownMs = 0;
static bool s_consumableShot = false; // consumable projectiles ignore wild_magic/sparkling speed mods
static void triggerStarBomb(int x, int y, bool opensSecretWalls = true, bool visualOnly = false);
static void resetItemRoomState();
static void triggerStarseed();
static void onRoomClearedArtifacts();
static void spawnCrateLoot(RoomData& r, int cx, int cy);
static void spawnPersistentFloorItem(const char* itemId, int x, int y, int uses);
static int16_t s_grappleAng = 0;
static void worldOnEnterRoom();
static void onRoomCleared();
static void triggerShake(int ms, int mag = 2) {
    if (!g_save.settings().screenShake) return;
    if (ms > s_shakeMs) s_shakeMs = ms;
    if (mag > s_shakeMag) s_shakeMag = mag;
}
enum class SpikePhase : uint8_t { idle = 0, arming, active };
struct SpikeState {
    SpikePhase phase = SpikePhase::idle;
    int16_t timerMs = 0;
    bool hitThisCycle = false;
};
static SpikeState s_spikes[16];
static int s_slashTimerMs = 0;
static int16_t s_slashAngle = 0;
static int s_slashRange = 18;
static bool s_slash360 = false;
static bool s_slashWhip = false;
static bool s_slashThrust = false;
static bool s_slashAxeSlam = false;
static int16_t s_thrustSpr = 0;
static const char* s_slashWeaponIcon = nullptr;
static uint32_t s_slashColor24 = 0xffffff;
static int s_echoWaveTimerMs = 0;
static int s_echoSlashDelayMs = 0;
static int s_echoOriginX = 0, s_echoOriginY = 0;
static int16_t s_echoAngle = 0;
static int s_echoRange = 28;
static int s_echoDmgQ4 = 4;
static int s_frostShotDelayMs = 0;
static int s_frostTipX = 0, s_frostTipY = 0;
static int16_t s_frostAngle = 0;
static int s_frostSpeed = 220;
static int s_frostDmgQ4 = 8;
static bool s_beamActive = false;
static int s_beamEndX = 0, s_beamEndY = 0;
static int s_beamDamageTickMs = 0;
static int s_beamDrainAccumMs = 0;
static int s_beamFxAccumMs = 0;
static int s_boltMs = 0;
static int s_boltX1 = 0, s_boltY1 = 0, s_boltX2 = 0, s_boltY2 = 0;
static uint32_t s_boltSeed = 0;
static int s_chaosDiceMs = 0;
static int s_chaosDiceX = 0, s_chaosDiceY = 0;
static int s_chaosRingMs = 0, s_chaosRingMaxMs = 300;
static int s_chaosRingX = 0, s_chaosRingY = 0, s_chaosRingStartR = 8, s_chaosRingEndR = 30;
static int s_grappleLineMs = 0;
static int s_grappleX1 = 0, s_grappleY1 = 0, s_grappleX2 = 0, s_grappleY2 = 0;
static int s_grapplePullMs = 0;
static uint32_t s_grapplePathHit = 0; // enemies already struck by this grapple's flight (bit per room enemy)
static int s_grappleDurMs = 110; // pull time = distance / 1000 px/s, so the hook always travels at a constant speed
static int s_grappleStartX = 0, s_grappleStartY = 0, s_grappleDestX = 0, s_grappleDestY = 0;
static int s_grappleTargetIdx = -1;
static bool s_grappleWallHit = false;
static int s_voidRiftMs = 0;
static int s_voidRiftX = 0, s_voidRiftY = 0, s_voidRiftRadius = 15;
static uint32_t s_frame = 0;
static int s_bossSupplyMs = 0;
static uint32_t s_lastSaveFrame = 0;
// Phaser delta at 60 Hz averages 16.67 ms: the DS (60 fps frames) ticks timers with the same 17/17/16 cadence as enemies
static inline int frameDtMs() { return (s_frame % 3 == 2) ? 16 : 17; }
// Pocket Watch: while above 0, enemies, bosses and every projectile run at quarter speed (real-time timer)
static int s_timeWarpMs = 0;
static int s_warpVig = 0; // screen-edge vignette strength 0..256 (fades in over ~0.25 s, out over ~0.5 s)
static uint32_t s_fxClockMs = 0; // ambient-visual clock: runs at quarter rate while the Pocket Watch is active
static inline int warpDt(int dt) { return s_timeWarpMs > 0 ? (dt + (int)(s_frame & 3)) / 4 : dt; }
static inline int32_t warpVel(int32_t v) { return s_timeWarpMs > 0 ? v / 4 : v; }
static char s_prompt[48] = "";
static char s_toast[96] = "";
static Gfx::TextColor s_toastCol = Gfx::COL_MINT;
static int s_toastMs = 0;
static int s_staminaRegenMs = 0;
static int s_statusTickMs = 0;
static int s_burnFxMs = 0;
static int s_doorCooldownMs = 0;
static int s_roomEntryGraceMs = 0;
static bool s_dailyRun = true;
static uint32_t s_runDateNum = 0;
static bool s_tutorialReturnToMenu = false;
static uint32_t s_shopClosedFrame = 0;
static bool s_attackLatch = false; // B was used on a menu/overlay: ignore it for attacks until released
static int s_prevShards = 0;
static uint32_t s_totalShards = 0;
static uint32_t s_runStartFrame = 0;
static int s_camXQ8 = 0, s_camYQ8 = 0, s_camRoomKey = -1;
static bool s_runEnding = false;
static uint32_t s_floorSerial = 0; // bumped whenever the floor is replaced mid-frame
static int s_roomsCompletedPrior = 0; // rooms completed on earlier floors of this run
// Per-run achievement flags (Ach::FRUGAL / NO_HEAL / SOLO_FULL_CLEAR)
static bool s_runBought = false, s_runHealed = false, s_runSkippedRoom = false;

// Every room on the floor visited and cleared (puzzle/secret rooms solved too)
static bool isFloorFullyCompleted(const FloorData& f) {
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            const RoomData& r = f.rooms[y][x];
            if (!r.exists) continue;
            if (!r.visited || !r.cleared) return false;
            if ((r.type == RoomType::puzzle || r.type == RoomType::secret) && !r.puzzleSolved) return false;
        }
    }
    return true;
}
// Rooms visited and cleared (puzzle/secret rooms also need to be solved); the start room doesn't count
static int countCompletedRooms(const FloorData& f) {
    int n = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            const RoomData& r = f.rooms[y][x];
            if (!r.exists || r.type == RoomType::start || !r.visited || !r.cleared) continue;
            if ((r.type == RoomType::puzzle || r.type == RoomType::secret) && !r.puzzleSolved) continue;
            n++;
        }
    }
    return n;
}
static RoomData& curRoom() { return s_floor.rooms[s_player.gy][s_player.gx]; }

// The reinforced door of the floor's anvil room opens for good once the floor boss is defeated (the anvil room itself also becomes
// visible on the map). Returns true if anything was opened by this call.
static bool syncAnvilDoors() {
    if (s_floor.levelIndex == 6 || !s_floor.rooms[2][5].bossDefeated) return false;
    bool opened = false;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& rm = s_floor.rooms[y][x];
            if (!rm.exists || !(rm.anvilWall || rm.type == RoomType::anvil) || rm.secretRevealed) continue;
            rm.secretRevealed = true;
            opened = true;
        }
    }
    return opened;
}
static void enemyInitRuntime(EnemySpawn& e, int idx);
static int enemySpawnInTotalMs(const EnemySpawn& e);

static void initFloorWeather() {
    s_floorWeatherElapsedMs = 0;
    s_acidRainDmgTimerMs = 7000;
    s_playerWindSlowMs = 0;
    for (auto& d : s_rainDrops) d.active = false;
    s_rainStepMs = 0;
    for (auto& w : s_windStreaks) w.active = false;

    struct RC { uint8_t gx, gy; };
    RC rooms[36];
    int rc = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            s_roomWeatherOffsets[y][x] = 15000;
            s_roomWindTimers[y][x] = 20000;
            if (s_floor.rooms[y][x].exists && rc < 36) rooms[rc++] = { (uint8_t)x, (uint8_t)y };
        }
    }
    SeededRandom wrng(s_floor.seed + (uint32_t)s_floor.levelIndex * 997u + 17u);
    if (s_floor.levelIndex == 5 && rc > 0) {
        wrng.shuffle(rooms, rc);
        int rainyCount = std::max(1, (rc + 2) / 4);
        for (int i = 0; i < rc; i++) {
            s_roomWeatherOffsets[rooms[i].gy][rooms[i].gx] =
                (i < rainyCount) ? (uint32_t)wrng.range(0, 12000) : (uint32_t)wrng.range(15000, 59000);
        }
    }
    if (s_floor.levelIndex == 1) {
        for (int i = 0; i < rc; i++) {
            s_roomWindTimers[rooms[i].gy][rooms[i].gx] = wrng.range(10000, 30000);
        }
    }
}

static bool isRoomAcidRainActive(int gx, int gy) {
    if (s_floor.levelIndex != 5) return false;
    switch (s_floor.rooms[gy][gx].type) {
        case RoomType::boss: case RoomType::puzzle: case RoomType::merchant: case RoomType::healing: case RoomType::event: case RoomType::treasure: return false;
        default: break;
    }
    uint32_t off = s_roomWeatherOffsets[gy][gx];
    return ((s_floorWeatherElapsedMs + off) % 60000u) < 15000u;
}

static void spawnSlimeSplatter(int x, int y, bool fromEnemy) {
    const RoomData& r = curRoom();
    int maxX = std::max(24, r.widthTiles * TILE_SIZE - 24);
    int maxY = std::max(24, r.heightTiles * TILE_SIZE - 24);
    if (x < 24) x = 24;
    if (x > maxX) x = maxX;
    if (y < 24) y = 24;
    if (y > maxY) y = maxY;
    int slot = -1;
    int minLife = 999999;
    for (int i = 0; i < MAX_SLIME_SPLATTERS; i++) {
        if (!s_slimeSplatters[i].active) { slot = i; break; }
        if (s_slimeSplatters[i].lifeMs < minLife) { minLife = s_slimeSplatters[i].lifeMs; slot = i; }
    }
    if (slot >= 0) {
        s_slimeSplatters[slot] = { true, fromEnemy, (int16_t)x, (int16_t)y, (int16_t)(fromEnemy ? 14 : 17), (int16_t)(fromEnemy ? 3400 : 5000) };
    }
}

static void showFloorToast();

// Healing is always in half-hearts (Heartdew = 4 = two full hearts) on every difficulty; overshooting the maximum also refills a missing quarter.
static bool playerAtFullHp() { return s_player.hp >= s_player.maxHp && s_player.hpQuarter == 0; }
static void healHp(int halfHearts) {
    if (halfHearts > 0 && !playerAtFullHp()) s_runHealed = true;
    const int target = s_player.hp + halfHearts;
    if (target > s_player.maxHp) {
        s_player.hp = s_player.maxHp;
        s_player.hpQuarter = 0;
    } else {
        s_player.hp = (int16_t)target;
    }
}
static void setFullHp() {
    if (!playerAtFullHp()) s_runHealed = true;
    s_player.hp = s_player.maxHp;
    s_player.hpQuarter = 0;
}

static void showToast(const char* msg, Gfx::TextColor col = Gfx::COL_MINT) {
    std::snprintf(s_toast, sizeof(s_toast), "%.95s", msg);
    s_toastCol = col;
    s_toastMs = 2600;
}

static uint32_t s_partRng = 0x9E3779B9u;
static uint32_t partRand() {
    s_partRng ^= s_partRng << 13;
    s_partRng ^= s_partRng >> 17;
    s_partRng ^= s_partRng << 5;
    return s_partRng;
}

static Particle* newParticle() {
    for (auto& p : s_parts) {
        if (!p.active) return &p;
    }
    return nullptr;
}

// One particle travelling (dx, dy) px over lifeMs (linear, fading out like Phaser's alpha tween).
static bool netActive();
static void emitParticle(int x, int y, int dx, int dy, int lifeMs, uint32_t color, bool star, bool shrink = false) {
    Particle* p = newParticle();
    if (!p) return;
    const int frames = std::max(1, (lifeMs * 60 + 500) / 1000);
    p->active = true;
    p->xFx = toFx(x);
    p->yFx = toFx(y);
    p->vxFx = (toFx(dx)) / frames;
    p->vyFx = (toFx(dy)) / frames;
    p->lifeMs = (int16_t)lifeMs;
    p->lifeMaxMs = (int16_t)lifeMs;
    p->star = star;
    p->shrink = shrink;
    p->color = color;
}

// Forward declarations for co-op multiplayer (game_net.inc)
static bool netActive();
static bool netIsRoomAuthority();
static void netResetTargets();
static void netTagLoot(RoomData& r, int slot);
static void netOnLootPickup(RoomData& r, const LootSpawn& l);
static void netOnCrateBroken(RoomData& r, int cx, int cy);
static void netOnShopBuy(RoomData& r, int idx);
static void netOnSpikeArmed(int idx);
static void netOnBlockMoved(int idx, int ntx, int nty);
static void netOnBlocksReset();
static void netOnPuzzle(const RoomData& r, const char* part, int value);
static void netOnSecret(const RoomData& r, const char* what);
static void netOnPillarUsed(RoomData& r, int idx);
static void netOnAnvilUsed(RoomData& r);
static bool netRedirectEnemyDamage(RoomData& r, EnemySpawn& e, int dmgQ4, int knockAng);
static bool netOnLocalZeroHp();
static void netUpdateSyncedProjectile(Projectile& pr);
static int netUpdateFollowerEnemies(RoomData& r, int dt);
static void netAssignFloorLootUids();
static void netSetupCallbacks();
static void netUpdate(int dt);
static void netDrawRemotePlayers(int camX, int camY);
static void netRenderRemoteSlashes(int camX, int camY);
static void netRenderRemoteFx(int camX, int camY);
static void netBroadcastAttack(const char* weaponId, int16_t angle);
static void netBroadcastHeldAttack(int dt);
static void netBroadcastItemFx(const char* itemId, int x = -1, int y = -1, int tx = -1, int ty = -1, int roll = -1);
static void netEnemyMove(RoomData& r, EnemySpawn& e, int x, int y);
static bool netReviveAlly(const char* itemId, int amountHp, bool all);
static void netReviveLongestDownedOnBossDefeat();
static bool netMayAdvance();
static int netCountRemoteHeldItems();
static void netUpdateVisualProjectile(Projectile& pr, RoomData& r);
static bool netSyringeHit(const Projectile& pr, int healAmount);
static bool netAllyInRoom();
static bool netDownedFrame(int dt);
static void netOnMirrorTurned(RoomData& r, int idx);
static void netOnBossSummon(RoomData& r);
static bool netAnyAllyDown();

// Phaser GameScene.spawnParticles: star/spark alternate (even index = star), each flies 10..26px in a random direction and fades
// over 280ms. The DS always uses the 'reduced' particle quality: half the count (min 1).
static void spawnBurst(int x, int y, uint32_t color, int count) {
    const int n = std::max(1, count / 2);
    for (int i = 0; i < n; i++) {
        const int16_t ang = (int16_t)(partRand() & 0x7FFF);
        const int dist = 10 + (int)(partRand() % 17u);
        emitParticle(x, y, toInt(fxCos(ang) * dist), toInt(fxSin(ang) * dist), 280, color, (i & 1) == 0);
    }
}

// Phaser spawnStarShatterParticles (12 pieces, 6 on DS): shrinking multi-colour shards, 14..30px over 240..360ms.
static void spawnStarShatterParticles(int x, int y) {
    static constexpr uint32_t kCol[4] = { 0xffe066, 0xffd275, 0xffffff, 0xff9f1c };
    for (int i = 0; i < 6; i++) {
        const int16_t ang = (int16_t)((i * BRAD_FULL) / 6 + (int)(partRand() % 2048u) - 1024);
        const int dist = 14 + (int)(partRand() % 17u);
        emitParticle(x, y, toInt(fxCos(ang) * dist), toInt(fxSin(ang) * dist), 240 + (int)(partRand() % 121u), kCol[i % 4], (i & 1) == 0, true);
    }
}

// Phaser spawnSlimeDropParticle: a tiny green drop falling 5..9px over 260..380ms.
static void spawnSlimeDropParticle(int x, int y) {
    static constexpr uint32_t kCol[3] = { 0x55ff88, 0x80ed99, 0x38b000 };
    emitParticle(x + (int)(partRand() % 11u) - 5, y + (int)(partRand() % 7u) - 2, 0, 5 + (int)(partRand() % 5u), 260 + (int)(partRand() % 121u), kCol[partRand() % 3u], false, true);
}

// Red embers shed by a burning player (green for acid burns; the 2-ember per-second burst uses one colour): fly up within a 120 degree arc (+/-60 from straight up) over 240..360ms.
static void spawnPlayerBurnParticles(int x, int y, int count, bool acid = false) {
    static constexpr uint32_t kAcidEmbers[4] = { 0x65a30d, 0x84cc16, 0xa6ff4d, 0xd9f99d };
    constexpr int kUp = BRAD_FULL * 3 / 4;
    constexpr int kHalfArc = BRAD_FULL / 6; // 60 degrees
    for (int i = 0; i < count; i++) {
        const int16_t ang = (int16_t)(kUp + (int)(partRand() % (2u * kHalfArc + 1u)) - kHalfArc);
        const int dist = 10 + (int)(partRand() % 9u);
        emitParticle(x + (int)(partRand() % 9u) - 4, y + (int)(partRand() % 7u) - 3, toInt(fxCos(ang) * dist), toInt(fxSin(ang) * dist),
                     240 + (int)(partRand() % 121u), acid ? (count > 1 ? 0x9ef01au : kAcidEmbers[partRand() % 4u]) : 0xff2a1a, (i & 1) == 0);
    }
}

// Fade-out dither: the DS has no per-sprite alpha, so a particle is drawn on a shrinking share of frames as its life runs out.
static bool particleVisible(int lifeMs, int lifeMaxMs, int salt) {
    const int keep = std::max(1, (lifeMs * 4 + lifeMaxMs - 1) / lifeMaxMs);
    return (int)((s_frame + (uint32_t)salt) & 3u) < keep;
}

static bool areAllLevel7ChambersCleared() {
    if (s_floor.levelIndex != 6) return true;
    int count = 0;
    for (int gx = 1; gx <= 4; gx++) {
        for (int gy = 0; gy <= 2; gy += 2) {
            const RoomData& rm = s_floor.rooms[gy][gx];
            if (rm.exists && rm.visited && rm.cleared) count++;
        }
    }
    return count >= 8;
}

// Static solid tiles of the room being played (pillars, template/puzzle obstacles, test divider) are cached in a bitmap built on first
// use; crates, push blocks and the border doorways still depend on live state and are evaluated on top of it.
static constexpr int SOLID_MAX_DIM = 48;
static uint8_t s_solidBits[SOLID_MAX_DIM][SOLID_MAX_DIM / 8] DTCM_BSS;
static uint8_t s_crateBits[SOLID_MAX_DIM][SOLID_MAX_DIM / 8] DTCM_BSS;
static const RoomData* s_solidRoom = nullptr;
static bool s_solidHasBlocks = false;

static inline bool solidBit(const uint8_t (*m)[SOLID_MAX_DIM / 8], int tx, int ty) { return (m[ty][tx >> 3] >> (tx & 7)) & 1; }

static bool isTileSolidSlow(const RoomData& r, int tx, int ty) {
    const int w = r.widthTiles, h = r.heightTiles;
    if (tx < 0 || ty < 0 || tx >= w || ty >= h) return true;
    if (tx == 0 || ty == 0 || tx == w - 1 || ty == h - 1) {
        // Locked rooms and closed boss gates block their doorway tiles
        if (r.doorsLocked) return true;
        return !borderDoorOpen(r, tx, ty, areAllLevel7ChambersCleared());
    }
    if (r.isTestRoom && tx == TEST_DIVIDER_TX && (ty < 14 || ty > 18)) return true;
    if (bigPillarAt(r, tx, ty)) return true;
    if (tutorialPillarAt(r, tx, ty)) return true;
    if (crateSolidAt(r, tx, ty)) return true;
    if (templatePillarAt(r, tx, ty)) return true;
    if (puzzleTileSolid(r, tx, ty) || puzzleBlockSolid(r, tx, ty)) return true;
    return false;
}

static void buildSolidMap(const RoomData& r) {
    std::memset(s_solidBits, 0, sizeof(s_solidBits));
    std::memset(s_crateBits, 0, sizeof(s_crateBits));
    const int w = std::min<int>(r.widthTiles, SOLID_MAX_DIM), h = std::min<int>(r.heightTiles, SOLID_MAX_DIM);
    for (int ty = 1; ty < h - 1; ty++) {
        for (int tx = 1; tx < w - 1; tx++) {
            bool solid = (r.isTestRoom && tx == TEST_DIVIDER_TX && (ty < 14 || ty > 18)) || bigPillarAt(r, tx, ty) ||
                         tutorialPillarAt(r, tx, ty) || templatePillarAt(r, tx, ty) ||
                         puzzleTileSolid(r, tx, ty);
            if (solid) s_solidBits[ty][tx >> 3] |= (uint8_t)(1u << (tx & 7));
        }
    }
    forEachRoomCrate(r, [&](int, int tx, int ty) {
        if (tx > 0 && ty > 0 && tx < w - 1 && ty < h - 1) s_crateBits[ty][tx >> 3] |= (uint8_t)(1u << (tx & 7));
        return false;
    });
    s_solidHasBlocks = (r.type == RoomType::puzzle || r.type == RoomType::secret) && r.puzzleKind == PuzzleKind::block_push;
    s_solidRoom = &r;
}

ITCM_CODE static bool isTileSolid(const RoomData& r, int tx, int ty) {
    const int w = r.widthTiles, h = r.heightTiles;
    if ((unsigned)tx >= (unsigned)w || (unsigned)ty >= (unsigned)h) return true;
    if (tx == 0 || ty == 0 || tx == w - 1 || ty == h - 1 || w > SOLID_MAX_DIM || h > SOLID_MAX_DIM) return isTileSolidSlow(r, tx, ty);
    if (s_solidRoom != &r) buildSolidMap(r);
    if (solidBit(s_solidBits, tx, ty)) return true;
    if (solidBit(s_crateBits, tx, ty) && crateSolidAt(r, tx, ty)) return true;
    return s_solidHasBlocks && puzzleBlockSolid(r, tx, ty);
}

// Phaser draw25DWallTile uses a taller wall face when another solid wall tile sits directly below.
static bool isWallShadeTile(const RoomData& r, int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= r.widthTiles || ty >= r.heightTiles) return false;
    if (tx == 0 || ty == 0 || tx == r.widthTiles - 1 || ty == r.heightTiles - 1) {
        return !borderDoorOpen(r, tx, ty, areAllLevel7ChambersCleared());
    }
    if (r.isTestRoom && tx == TEST_DIVIDER_TX && (ty < 14 || ty > 18)) return true;
    if (templatePillarAt(r, tx, ty)) return true;
    return puzzleTileSolid(r, tx, ty);
}

static void buildRoomTilemap() {
    RoomData& r = curRoom();
    const auto& biome = Data::BIOMES[s_floor.levelIndex % (int)Data::BIOMES.size()];
    Gfx::g_renderer.applyBiomePalette(biome);
    Gfx::g_renderer.clearRoomMap();

    const bool isL7 = s_floor.levelIndex == 6;
    for (int ty = 0; ty < r.heightTiles; ty++) {
        for (int tx = 0; tx < r.widthTiles; tx++) {
            bool border = (tx == 0 || ty == 0 || tx == r.widthTiles - 1 || ty == r.heightTiles - 1);
            if (border || (r.isTestRoom && tx == TEST_DIVIDER_TX && (ty < 14 || ty > 18))) {
                Gfx::g_renderer.setRoomTile(tx, ty, isWallShadeTile(r, tx, ty + 1) ? Gfx::RT_WALL_TOP : Gfx::RT_WALL_DARK);
            } else {
                bool dark = (((tx + ty) & 1) == 0);
                bool vein = isL7 && ((tx * 37 + ty * 19) % 7 == 0); // Phaser: corrupted void veins on Level 7 floors
                Gfx::RoomTile ft = vein ? (dark ? Gfx::RT_FLOOR_DARK_VEIN : Gfx::RT_FLOOR_LIGHT_VEIN)
                                        : (dark ? Gfx::RT_FLOOR_DARK : Gfx::RT_FLOOR_LIGHT);
                Gfx::g_renderer.setRoomTile(tx, ty, ft);
            }
        }
    }

    // Open doorways: locked rooms show the iron gate, unlocked ones the exit arrow
    const bool gateOpen = areAllLevel7ChambersCleared();
    auto doorTile = [&](int tx, int ty) {
        bool open = !r.doorsLocked;
        Gfx::RoomTile t;
        if (ty == 0) t = open ? Gfx::RT_DOOR_OPEN_N : Gfx::RT_DOOR_LOCKED_H;
        else if (ty >= r.heightTiles - 1) t = open ? Gfx::RT_DOOR_OPEN_S : Gfx::RT_DOOR_LOCKED_H;
        else if (tx == 0) t = open ? Gfx::RT_DOOR_OPEN_W : Gfx::RT_DOOR_LOCKED_V;
        else t = open ? Gfx::RT_DOOR_OPEN_E : Gfx::RT_DOOR_LOCKED_V;
        Gfx::g_renderer.setRoomTile(tx, ty, t);
    };
    if (r.hallwayDoorCount > 0) {
        for (int i = 0; i < r.hallwayDoorCount; i++) {
            const auto& hd = r.hallwayDoors[i];
            if (hd.isBossGate && !gateOpen) {
                Gfx::g_renderer.setRoomTile(hd.tx, hd.ty, isWallShadeTile(r, hd.tx, hd.ty + 1) ? Gfx::RT_BOSS_GATE_TALL : Gfx::RT_BOSS_GATE);
                Gfx::g_renderer.setBossGateColors();
            }
            else doorTile(hd.tx, hd.ty);
        }
    } else if (r.isTestRoom) {
        doorTile(0, TEST_EXIT_TY);
    } else {
        const int mid = 5;
        const int lastX = r.widthTiles - 1, lastY = r.heightTiles - 1;
        if (borderDoorOpen(r, mid, 0, gateOpen)) doorTile(mid, 0);
        if (borderDoorOpen(r, mid, lastY, gateOpen)) doorTile(mid, lastY);
        if (borderDoorOpen(r, 0, mid, gateOpen)) doorTile(0, mid);
        if (borderDoorOpen(r, lastX, mid, gateOpen)) doorTile(lastX, mid);

        // Unrevealed secret walls show a crack hint (taller wall face when another wall tile is below); the doorway of an anvil room is a
        // reinforced block instead
        auto crack = [&](int tx, int ty) {
            if (r.anvilWall) {
                Gfx::g_renderer.setRoomTile(tx, ty, Gfx::RT_ANVIL_DOOR);
                Gfx::g_renderer.setAnvilDoorColors();
                return;
            }
            Gfx::g_renderer.setRoomTile(tx, ty, isWallShadeTile(r, tx, ty + 1) ? Gfx::RT_SECRET_CRACK_TALL : Gfx::RT_SECRET_CRACK);
        };
        if (r.secretN && !r.secretRevealed) crack(mid, 0);
        if (r.secretS && !r.secretRevealed) crack(mid, lastY);
        if (r.secretW && !r.secretRevealed) crack(0, mid);
        if (r.secretE && !r.secretRevealed) crack(lastX, mid);
    }

    // Level 7 boss-room pillars are 32x32 marble sprites (drawn in gameSceneRender), not wall tiles

    for (int ty = 1; ty < r.heightTiles - 1; ty++) {
        for (int tx = 1; tx < r.widthTiles - 1; tx++) {
            bool below = isWallShadeTile(r, tx, ty + 1);
            if (puzzleTileSolid(r, tx, ty)) {
                Gfx::g_renderer.setRoomTile(tx, ty, below ? Gfx::RT_OBSTACLE_TALL : Gfx::RT_OBSTACLE);
            } else if (tutorialPillarAt(r, tx, ty) || templatePillarAt(r, tx, ty)) {
                Gfx::g_renderer.setRoomTile(tx, ty, below ? Gfx::RT_PILLAR_TALL : Gfx::RT_PILLAR);
            }
        }
    }
}

static GameHud::View makeHudView() {
    GameHud::View v;
    v.floor = &s_floor;
    v.player = &s_player;
    v.room = &curRoom();
    v.paused = s_paused;
    v.shopOpen = s_shopOpen;
    v.mapExpanded = s_mapExpanded;
    v.isTutorial = s_isTutorial;
    v.cheatSkip = !netActive() && g_save.settings().cheatMode != CheatMode::off;
    v.pauseCursor = s_pauseCursor;
    v.shopCursor = s_shopCursor;
    v.toast = s_toastMs > 0 ? s_toast : nullptr;
    v.toastColor = s_toastCol;
    v.prompt = s_prompt;
    v.runElapsedMs = s_player.runElapsedMs;
    v.frame = s_frame;
    return v;
}

static void redrawSubScreen() {
    GameHud::drawSubScreen(makeHudView());
}

static bool s_l7GateToastShown = false;

static int l7ClearedChamberCount() {
    if (s_floor.levelIndex != 6) return 0;
    int count = 0;
    for (int gx = 1; gx <= 4; gx++) {
        for (int gy = 0; gy <= 2; gy += 2) {
            const RoomData& rm = s_floor.rooms[gy][gx];
            if (rm.exists && rm.visited && rm.cleared) count++;
        }
    }
    return count;
}

// Enemies that overlap solid tiles (random spawn spots vs pillars/crates) get pushed to the nearest free tile,
// like Phaser's arcade collider separating them from the wall bodies.
static void pushEnemyOutOfSolid(const RoomData& r, EnemySpawn& e) {
    int ex = toInt(e.xFx), ey = toInt(e.yFx);
    if (!isTileSolid(r, ex / TILE_SIZE, ey / TILE_SIZE)) return;
    int bestD = 0x7fffffff, bx = ex, by = ey;
    int tx0 = ex / TILE_SIZE, ty0 = ey / TILE_SIZE;
    for (int ty = ty0 - 3; ty <= ty0 + 3; ty++) {
        for (int tx = tx0 - 3; tx <= tx0 + 3; tx++) {
            if (isTileSolid(r, tx, ty)) continue;
            int cx = tx * TILE_SIZE + 8, cy = ty * TILE_SIZE + 8;
            int d = (cx - ex) * (cx - ex) + (cy - ey) * (cy - ey);
            if (d < bestD) { bestD = d; bx = cx; by = cy; }
        }
    }
    e.xFx = toFx(bx);
    e.yFx = toFx(by);
}

// Phaser stores live enemy positions back into the room before leaving it so they respawn where they were.
static void saveRoomEnemyPositions(RoomData& r) {
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive) continue;
        e.x = (int16_t)toInt(e.xFx);
        e.y = (int16_t)toInt(e.yFx);
    }
}

static void bossOnEnterRoom(RoomData& r, bool firstVisit);
static void bossOnNewFloor();
static void weaponsResetState();

// Timed effects refer to enemies/positions of the room being left, so they must not outlive it (or the run).
static void resetTransientEffects() {
    s_beamActive = false;
    s_beamDamageTickMs = 0;
    s_beamDrainAccumMs = 0;
    s_boltMs = 0;
    s_chaosDiceMs = 0;
    s_chaosRingMs = 0;
    s_grappleLineMs = 0;
    s_grapplePullMs = 0;
    s_voidRiftMs = 0;
    s_echoWaveTimerMs = 0;
    s_echoSlashDelayMs = 0;
    s_frostShotDelayMs = 0;
    s_cbHitMask = 0;
    weaponsResetState();
}

static void enterRoomPx(int gx, int gy, int spawnX, int spawnY) {
    s_solidRoom = nullptr;
    netResetTargets();
    syncAnvilDoors();
    // Pending journal progress is written here (room changes already hitch), but at most every 30 s: an SD / EEPROM / flash write
    // blocks for 80 ms .. 1 s on real hardware. Pausing, run end and scene changes always flush.
    if (s_frame - s_lastSaveFrame >= 1800) {
        s_lastSaveFrame = s_frame;
        g_save.flushIfDirty();
    }
    s_player.gx = (int8_t)gx;
    s_player.gy = (int8_t)gy;
    s_player.xFx = toFx(spawnX);
    s_player.yFx = toFx(spawnY);
    s_doorCooldownMs = 350;
    s_roomEntryGraceMs = ROOM_ENTRY_GRACE_MS;
    s_player.invulnMs = (int16_t)std::max((int)s_player.invulnMs, ROOM_ENTRY_GRACE_MS);
    s_slashTimerMs = 0;
    s_player.attackCooldownMs = 200;
    for (auto& p : s_projs) p.active = false;
    for (auto& s : s_slimeSplatters) s.active = false;
    for (auto& d : s_decoys) d.active = false;
    resetItemRoomState();
    resetTransientEffects();
    for (auto& cb : s_cbSteps) cb.active = false;
    for (auto& cb : s_netCbSteps) cb.active = false;
    for (auto& cn : s_cometNodes) cn.active = false;
    s_cometTrailActiveMs = 0;
    s_cometTrailAccumMs = 0;
    s_lanceMs = 0;
    s_lanceHitMask = s_lanceImpaleMask = 0;
    for (auto& sp : s_spikes) sp = SpikeState{};

    RoomData& r = curRoom();
    const bool firstVisit = !r.visited;
    r.visited = true;
    // A hidden room someone walks into shows on everyone's map
    if (firstVisit && r.type == RoomType::secret) netOnSecret(r, "found");
    worldOnEnterRoom();

    // Wandering Eye reveals every secret room on the floor
    if (hasArtifact(s_player, "wandering_eye") != -1) {
        for (int ry = 0; ry < GRID_SIZE; ry++) {
            for (int rx = 0; rx < GRID_SIZE; rx++) {
                RoomData& sr = s_floor.rooms[ry][rx];
                if (sr.exists && sr.type == RoomType::secret && !sr.secretRevealed) {
                    sr.secretRevealed = true;
                    netOnSecret(sr, "wall");
                }
            }
        }
    }

    // Reposition active summoned skeletons around player on room transition
    static constexpr int8_t kSkRoomOff[4][2] = { {-12, -8}, {12, -8}, {-12, 8}, {12, 8} };
    int maxSkX = r.widthTiles * TILE_SIZE - 24;
    int maxSkY = r.heightTiles * TILE_SIZE - 24;
    for (auto& sk : s_skeletons) {
        if (!sk.active) continue;
        int idx = sk.formationIndex & 3;
        int sx = clampInt(spawnX + kSkRoomOff[idx][0], 24, maxSkX);
        int sy = clampInt(spawnY + kSkRoomOff[idx][1], 24, maxSkY);
        sk.xFx = toFx(sx);
        sk.yFx = toFx(sy);
    }

    // Combat rooms (and Level 7 merchant chambers with guards) lock their doors while enemies remain
    bool spawnsEnemies = !r.cleared && (r.type == RoomType::combat || r.type == RoomType::hazard || r.type == RoomType::elite ||
                                        (r.type == RoomType::merchant && r.enemyCount > 0));
    if (spawnsEnemies) {
        bool hasAlive = false;
        bool spawnedIn = false;
        // No spawn-in for enemies a teammate has already fought
        bool spawnIn = firstVisit && !r.engaged;
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive || r.enemies[i].hp < r.enemies[i].maxHp) spawnIn = false;
        }
        for (int i = 0; i < r.enemyCount; i++) {
            EnemySpawn& e = r.enemies[i];
            if (!e.alive) continue;
            e.xFx = toFx(e.x);
            e.yFx = toFx(e.y);
            enemyInitRuntime(e, i);
            pushEnemyOutOfSolid(r, e);
            hasAlive = true;
            if (e.isBoss) g_save.discoverBoss(e.defId);
            else if (std::string_view(e.defId) != "tutorial_dummy") g_save.discoverEnemy(e.defId);
            e.spawnInMs = 0;
            if (spawnIn && std::string_view(e.defId) != "tutorial_dummy") {
                e.spawnInMs = (int16_t)enemySpawnInTotalMs(e);
                spawnedIn = true;
            }
        }
        if (spawnedIn) g_audio.playSfx(SfxId::enemy_spawn);
        if (hasAlive) {
            r.doorsLocked = true;
        } else {
            r.cleared = true;
            r.doorsLocked = false;
        }
    }

    if (r.type != RoomType::boss) {
        g_audio.stopBossLaughLoop();
        g_audio.setMusicTrack(s_floor.levelIndex == 6 ? MusicTrack::darkcave : MusicTrack::normal);
    }
    bossOnEnterRoom(r, firstVisit);

    // Level 7 hallway progress
    if (s_floor.levelIndex == 6 && gx == 0 && gy == 1) {
        int cleared = l7ClearedChamberCount();
        if (cleared < 8) {
            char msg[40];
            std::snprintf(msg, sizeof(msg), "Sealed Chambers Cleared: %d / 8", cleared);
            showToast(msg, Gfx::COL_ORANGE);
        } else if (!s_l7GateToastShown) {
            s_l7GateToastShown = true;
            g_audio.playSfx(SfxId::unlock);
            showToast("The sealed gate at the end of the hall opens...", Gfx::COL_YELLOW);
        }
    }

    if (r.isTutorial && r.tutorialStep == 7 && !r.secretRevealed) {
        bool hasBomb = false;
        for (int i = 0; i < MAX_INV_SLOTS; i++) {
            if (!s_player.inventory[i].empty() && s_player.inventory[i].id && std::string_view(s_player.inventory[i].id) == "star_bomb") {
                hasBomb = true;
            }
        }
        for (int i = 0; i < r.lootCount; i++) {
            if (!r.loot[i].collected && r.loot[i].itemId && std::string_view(r.loot[i].itemId) == "star_bomb") hasBomb = true;
        }
        if (!hasBomb && r.lootCount < MAX_ROOM_LOOT) {
            r.loot[r.lootCount++] = { LootKind::item, 88, 88, "star_bomb", -1, false };
        }
    }

    s_solidRoom = nullptr;
    buildRoomTilemap();
    redrawSubScreen();
}

static void enterRoom(int gx, int gy, int spawnTx, int spawnTy) {
    enterRoomPx(gx, gy, spawnTx * TILE_SIZE + 8, spawnTy * TILE_SIZE + 8);
}

static void advanceFloor() {
    s_floorSerial++;
    if (s_isTutorial) {
        // skipTutorial(): mark complete, play unlock, then return to the menu (replay) or start the real run
        g_scenes.finishTutorial();
        return;
    } else if (s_floor.levelIndex + 1 >= (int)Data::BIOMES.size()) {
        RunResult res{ true, 7, s_player.kills, s_player.runElapsedMs, (int)s_totalShards };
        res.levelsCompleted = 7;
        res.roomsCompleted = s_roomsCompletedPrior + countCompletedRooms(s_floor);
        if (!isFloorFullyCompleted(s_floor)) s_runSkippedRoom = true;
        Ach::unlock(Ach::EVERHEART_RESTORED);
        Ach::unlock(Ach::SOLO_CHAMPION);
        if (s_player.runElapsedMs < 1800000u) Ach::unlock(Ach::SPEEDRUNNER);
        if (!s_runBought) Ach::unlock(Ach::FRUGAL);
        if (!s_runHealed) Ach::unlock(Ach::NO_HEAL);
        if (!s_runSkippedRoom) Ach::unlock(Ach::SOLO_FULL_CLEAR);
        if (s_runEnding) return;
        s_runEnding = true;
        g_audio.stopAllGameplayLoops();
        g_scenes.finishRun(res);
        return;
    } else {
        int nextLvl = s_floor.levelIndex + 1;
        s_roomsCompletedPrior += countCompletedRooms(s_floor);
        if (!isFloorFullyCompleted(s_floor)) s_runSkippedRoom = true;
        if (nextLvl >= 2) Ach::unlock(Ach::FLOOR_3);
        if (nextLvl >= 5) Ach::unlock(Ach::FLOOR_6);
        // Daily runs chain the daily seeds like Phaser; random-seed runs derive each floor from their own seed
        uint32_t nextSeed = s_dailyRun ? getSeedForDate(s_runDateNum, nextLvl) : deriveSeed(s_floor.seed, nextLvl + 1, 99);
        generateFloor(s_floor, nextLvl, nextSeed);
        s_l7GateToastShown = false;
        bossOnNewFloor();
    }
    if (s_floor.levelIndex == 6) enterRoomPx(s_floor.startGx, s_floor.startGy, 64, 72);
    else enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
    initFloorWeather();
    showFloorToast();
}

// GameScene.checkDoorTransitions: the player's centre inside a door trigger rectangle (inclusive) changes rooms.
static void checkDoorTransitions(RoomData& r) {
    if (s_doorCooldownMs > 0) {
        s_doorCooldownMs -= frameDtMs();
        return;
    }
    if (r.doorsLocked) return;

    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    const bool gateOpen = areAllLevel7ChambersCleared();
    const int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;

    struct DoorZone { int x, y, w, h; int tgx, tgy, spX, spY; bool test, tutorialExit; };
    DoorZone zones[12];
    int zc = 0;
    auto add = [&](int x, int y, int w, int h, int tgx, int tgy, int spX, int spY, bool test, bool tutExit) {
        if (zc < 12) zones[zc++] = { x, y, w, h, tgx, tgy, spX, spY, test, tutExit };
    };
    const int gx = s_player.gx, gy = s_player.gy;

    if (r.isTestRoom) {
        add(8, TEST_EXIT_TY * TILE_SIZE + 8, 16, 18, 0, 0, 0, 0, true, false);
    } else if (r.hallwayDoorCount > 0) {
        for (int i = 0; i < r.hallwayDoorCount; i++) {
            const auto& hd = r.hallwayDoors[i];
            if (hd.isBossGate && !gateOpen) continue;
            bool vert = hd.dir == 0 || hd.dir == 1;
            add(hd.tx * TILE_SIZE + 8, hd.ty * TILE_SIZE + 8, vert ? 18 : 16, vert ? 16 : 18, hd.targetGx, hd.targetGy, hd.spawnX, hd.spawnY, false, false);
        }
    } else {
        if (r.connN || (r.secretN && r.secretRevealed)) add(88, 8, 18, 16, gx, gy - 1, 88, 152, false, false);
        if (r.connS || (r.secretS && r.secretRevealed)) add(88, roomH - 8, 18, 16, gx, gy + 1, 88, 24, false, false);
        if (r.connW || (r.secretW && r.secretRevealed)) add(8, 88, 16, 18, gx - 1, gy, 152, 88, false, false);
        if (r.connE || (r.secretE && r.secretRevealed)) add(roomW - 8, 88, 16, 18, gx + 1, gy, 24, 88, false, false);
        if (r.tutorialSkipDoor) add(8, 88, 16, 18, 0, 0, 0, 0, false, true);
        if (r.tutorialExitDoor) add(roomW - 8, 88, 16, 18, 0, 0, 0, 0, false, true);
    }

    for (int i = 0; i < zc; i++) {
        const DoorZone& d = zones[i];
        if (px < d.x - d.w / 2 || px > d.x + d.w / 2 || py < d.y - d.h / 2 || py > d.y + d.h / 2) continue;
        if (d.test) {
            generateFloor(s_floor, 0, getSeedForDate(s_runDateNum, 0));
            s_dailyRun = true;
            s_l7GateToastShown = false;
            bossOnNewFloor();
            initFloorWeather();
            enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
            showToast(Data::BIOMES[0].name);
            return;
        }
        if (d.tutorialExit) {
            advanceFloor();
            return;
        }
        if (d.tgx < 0 || d.tgx >= GRID_SIZE || d.tgy < 0 || d.tgy >= GRID_SIZE || !s_floor.rooms[d.tgy][d.tgx].exists) return;
        saveRoomEnemyPositions(r);
        enterRoomPx(d.tgx, d.tgy, d.spX, d.spY);
        return;
    }
}

// Only the elite/boss-kill artifact trigger is generic; other artifacts have bespoke hooks (see game_items.inc).
static void triggerArtifacts(Data::ArtifactTrigger trig) {
    if (trig == Data::ArtifactTrigger::elite_kill) triggerStarseed();
}

static void damageSkeleton(SummonedSkeleton& sk, int dmg) {
    if (!sk.active) return;
    sk.hp -= (int16_t)dmg;
    sk.hitFlashMs = 140;
    int sx = toInt(sk.xFx), sy = toInt(sk.yFx);
    spawnBurst(sx, sy, 0xe2e8f0, 4);
    if (sk.hp <= 0) {
        spawnBurst(sx, sy, 0xc084fc, 8);
        sk.active = false;
    }
}

static void onPlayerZeroHp() {
    if (s_isTutorial) {
        const RoomData& tr = curRoom();
        setFullHp();
        s_player.stamina = s_player.maxStamina;
        clearNegativeStatuses(s_player);
        s_player.invulnMs = 1800;
        int safeX = tr.connW ? 32 : 88;
        int safeY = (tr.connS && !tr.connW) ? 142 : 88;
        s_player.xFx = toFx(safeX);
        s_player.yFx = toFx(safeY);
        g_audio.playSfx(SfxId::heal);
        spawnBurst(safeX, safeY, 0x66ffd9, 10);
        showToast("Respawned in room! Full HP restored.", Gfx::COL_MINT);
        return;
    }

    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        auto& sl = s_player.inventory[i];
        if (!sl.empty() && sl.id && (std::string_view(sl.id) == "revive_totem" || std::string_view(sl.id) == "necromancy_altar")) {
            char msg[64];
            std::snprintf(msg, sizeof(msg), "%s saved you!", sl.name ? sl.name : "Totem");
            consumeUse(s_player, i, 1);
            s_player.hp = 6;
            s_player.hpQuarter = 0;
            s_player.invulnMs = 1500;
            g_audio.playSfx(SfxId::heal);
            showToast(msg, Gfx::COL_YELLOW);
            redrawSubScreen();
            return;
        }
    }

    if (netOnLocalZeroHp()) return;
    if (s_runEnding) return;
    s_runEnding = true;
    g_audio.stopAllGameplayLoops();
    RunResult res{ false, s_floor.levelIndex + 1, s_player.kills, s_player.runElapsedMs, (int)s_totalShards };
    res.levelsCompleted = s_floor.levelIndex;
    res.roomsCompleted = s_roomsCompletedPrior + countCompletedRooms(s_floor);
    Ach::recordDeath();
    g_scenes.finishRun(res);
}

// fromBurn: the damage tick of a burn that started before the Titan Shroom; everything else is ignored while giant
static void damagePlayer(int dmg, bool fromBurn = false, bool fromProjectile = false, bool ignoreGiant = false) {
    // Cheats only exist in singleplayer
    auto cm = netActive() ? CheatMode::off : g_save.settings().cheatMode;
    if (cm == CheatMode::immortal || cm == CheatMode::immortal_tester) return;
    if (s_player.invulnMs > 0 || s_roomEntryGraceMs > 0 || (s_player.dodgeMs > 0 && !(fromProjectile && s_lanceMs > 0)) || s_runEnding || s_player.downed) return;
    if (hasStatus(s_player, StatusId::giant) && !fromBurn && !ignoreGiant) return;

    int coreIdx = hasArtifact(s_player, "everheart_core");
    if (coreIdx >= 0) {
        consumeUse(s_player, coreIdx, 1);
        healHp(2);
        s_player.invulnMs = 800;
        g_audio.playSfx(SfxId::heal);
        spawnBurst(toInt(s_player.xFx), toInt(s_player.yFx), 0xff47b6, 10);
        showToast("Everheart Core blocked & healed!", Gfx::COL_PINK);
        redrawSubScreen();
        return;
    }
    int glassIdx = hasArtifact(s_player, "glass_heart");
    if (glassIdx >= 0) {
        consumeUse(s_player, glassIdx, 1);
        s_player.invulnMs = 700;
        g_audio.playSfx(SfxId::break_item);
        showToast("Glass Heart absorbed the hit!", Gfx::COL_SKY);
        redrawSubScreen();
        return;
    }

    if (s_player.statuses[(int)Data::StatusEffectId::fragile].remainingMs > 0) dmg += 1;
    // Damage is tracked in quarter hearts: Normal takes `dmg` half-hearts (2 quarters each), Easy takes half of that (1 quarter each).
    int dmgQ = g_scenes.difficulty() == Difficulty::easy ? dmg : dmg * 2;
    if (s_player.shield > 0) {
        // A shield pip blocks up to a half-heart (2 quarters) of a hit, so even a quarter-heart hit uses a whole pip
        int absorbed = std::min((int)s_player.shield, (dmgQ + 1) / 2);
        s_player.shield -= (int16_t)absorbed;
        dmgQ = std::max(0, dmgQ - absorbed * 2);
    }
    int totalQ = std::max(0, s_player.hp * 2 - s_player.hpQuarter - dmgQ);
    s_player.hp = (int16_t)((totalQ + 1) / 2);
    s_player.hpQuarter = (uint8_t)(totalQ & 1);
    s_player.invulnMs = 750;
    s_playerHitFlashMs = 120;
    g_audio.playSfx(SfxId::player_hurt);
    triggerShake(130, 4);

    if (s_player.hp <= 0) onPlayerZeroHp();
}

static void dropActiveItem() {
    auto& slot = s_player.inventory[s_player.activeSlot];
    if (slot.empty()) return;
    InventoryItem item = slot;
    slot.clear();
    int16_t aim = s_player.aimAngle;
    spawnPersistentFloorItem(item.id, toInt(s_player.xFx) + toInt(fxCos(aim) * 18), toInt(s_player.yFx) + toInt(fxSin(aim) * 18), item.uses);
    g_audio.playSfx(SfxId::swing);
    char msg[96];
    std::snprintf(msg, sizeof(msg), "Dropped %s", item.name ? item.name : "item");
    showToast(msg, Gfx::COL_PURPLE);
    redrawSubScreen();
}

// Defined in game_enemies.inc: knockAng in brads (-1 = none); melee pops bubbles / cracks ice first
static void damageEnemy(RoomData& r, EnemySpawn& e, int dmgQ4, int16_t knockAng = -1, bool melee = false);
static void enemyShove(const RoomData& r, EnemySpawn& e, int nx, int ny);
static bool enemyBoxFree(const RoomData& r, fx32 cx, fx32 cy);
static void enemyInitRuntime(EnemySpawn& e, int idx);
static bool bossUpdate(RoomData& r, EnemySpawn& e, int idx, int dtMs, int playerX, int playerY);
// Defined in game_bosses.inc
static void bossOnDeath(RoomData& r, EnemySpawn& e);
static void bossOnEnterRoom(RoomData& r, bool firstVisit);
static void bossOnNewFloor();
static void bossFrameUpdate(RoomData& r, int dt);
static void bossDrawEntity(const RoomData& r, const EnemySpawn& e, int ex, int ey);
static void bossDrawEffects(const RoomData& r, int camX, int camY);
static bool bossHitNyarArm(RoomData& r, int x, int y, int radius, int dmgQ4);
static bool bossTryReflect(RoomData& r, Projectile& pr);
static void bossPlayerMotion(int32_t& vx, int32_t& vy, int dt);
static bool playerBodyBlocked(const RoomData& r, fx32 xFx, fx32 yFx);
static bool bossPlayerLocked();

static void detonateBombAt(RoomData& r, int bx, int by) {
    (void)r;
    triggerStarBomb(bx, by);
}

static int iSqrt32(int32_t v) {
    return v <= 0 ? 0 : (int)sqrt32((uint32_t)v); // hardware square root unit: exact floor(sqrt(v))
}

static void spawnPlayerProj(int16_t ang, int speedPxPerSec, int dmgQ4, int16_t lifeMs, int16_t bounces, bool boomerang, bool homing, bool explosive, int16_t spriteIdx, bool isBomb = false, bool isBubble = false, bool freezes = false, bool starShatter = false, bool splitSpore = false, bool isMusicNote = false, bool voidRift = false, bool cometBoost = false, bool slows = false, bool slimeSplatter = false, int8_t ignoreEnemyIdx = -1, uint8_t pal = 0) {
    int spdMod = (!s_consumableShot && s_floor.modifier == Data::LevelModifierId::wild_magic) ? 120 : 100;
    int effSpeed = (speedPxPerSec * spdMod) / 100;
    if (!s_consumableShot) effSpeed = applyProjectileSpeed(s_player, effSpeed);
    fx32 spdFx = (FX_ONE * effSpeed) / 60;
    if (spdFx < 256) spdFx = 256;
    for (auto& pr : s_projs) {
        if (!pr.active) {
            pr = Projectile{};
            pr.active = true;
            pr.fromPlayer = true;
            pr.xFx = s_player.xFx;
            pr.yFx = s_player.yFx;
            pr.vxFx = fxMul(fxCos(ang), spdFx);
            pr.vyFx = fxMul(fxSin(ang), spdFx);
            pr.damage = (int16_t)dmgQ4;
            pr.lifeMs = lifeMs;
            pr.bounces = bounces;
            pr.boomerang = boomerang;
            pr.homing = homing;
            pr.explosive = explosive;
            pr.isBomb = isBomb;
            pr.isBubble = isBubble;
            pr.freezes = freezes;
            pr.starShatter = starShatter;
            pr.splitSpore = splitSpore;
            pr.isMusicNote = isMusicNote;
            pr.voidRift = voidRift;
            pr.cometBoost = cometBoost;
            pr.slows = slows;
            pr.slimeSplatter = slimeSplatter;
            pr.startX = (int16_t)toInt(s_player.xFx);
            pr.startY = (int16_t)toInt(s_player.yFx);
            pr.floatPhase = isMusicNote ? (int16_t)((s_frame * 3917) & 0x7FFF) : 0;
            pr.ignoreEnemyIdx = ignoreEnemyIdx;
            pr.angle = ang;
            pr.projSpriteIdx = spriteIdx;
            pr.pal = pal;
            pr.smallScale = false;
            pr.bubbled = false;
            return;
        }
    }
}

// Auto Aim: the direction one shot is fired in. Snaps to the nearest living enemy/boss within +/-11.25 degrees (1024 brads) of the aim;
// the stored aim angle itself is never touched.
static int16_t attackAimAngle(const RoomData& r) {
    const int16_t base = s_player.aimAngle;
    // A replayed teammate attack already carries the direction they fired in
    if (s_netVisualProj || !g_save.settings().autoAim) return base;
    constexpr int CONE_HALF = BRAD_FULL / 32;
    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int16_t best = base;
    int32_t bestD = 0x7FFFFFFF;
    for (int i = 0; i < r.enemyCount; i++) {
        const EnemySpawn& e = r.enemies[i];
        if (!e.alive || e.spawnInMs > 0) continue;
        const int dx = e.x - px, dy = e.y - py;
        const int32_t d = iDistSq(dx, dy);
        if (d == 0 || d >= bestD) continue;
        const int16_t to = fxAtan2(dy, dx);
        const int diff = (((to - base) + BRAD_HALF) & (BRAD_FULL - 1)) - BRAD_HALF;
        if (std::abs(diff) > CONE_HALF) continue;
        bestD = d;
        best = to;
    }
    return best;
}

namespace { void spawnFireParticles(int x, int y, int count); } // game_weapons.inc

#include "game_items.inc"
#include "game_weapons.inc"

// --- Umbral Lance -------------------------------------------------------------------------------
static void endLanceCharge(bool grantInvuln) {
    if (grantInvuln) s_player.invulnMs = std::max<int16_t>(s_player.invulnMs, 250); // a quarter second of grace after the charge
    s_lanceMs = 0;
    s_lanceHitMask = s_lanceImpaleMask = 0;
}

// The lance only loses durability on its first enemy hit of a charge, or on every charge while a Tiny Comet is held
static void spendLanceDurability() {
    if (s_lanceDurabilityPaid) return;
    const auto& slot = s_player.inventory[s_lanceSlot];
    if (slot.empty() || std::string_view(slot.id) != "umbral_lance") return;
    s_lanceDurabilityPaid = true;
    wConsumeUse(s_lanceSlot);
}

static bool tryLanceCharge(int16_t ang) {
    if (s_player.attackCooldownMs > 0 || s_player.dodgeMs > 0) return false;
    const int slotIdx = s_player.activeSlot;
    const auto& slot = s_player.inventory[slotIdx];
    if (slot.empty() || std::string_view(slot.id) != "umbral_lance") return false;
    const auto* w = Data::findWeapon("umbral_lance");
    if (!w) return false;
    if (s_player.stamina < w->staminaCost * 100) {
        showToast("NOT ENOUGH STAMINA!");
        return false;
    }
    s_player.stamina -= (int16_t)(w->staminaCost * 100);
    const int chargeMs = 240;
    s_lanceAngle = ang;
    s_lanceMs = chargeMs;
    s_lanceHitMask = s_lanceImpaleMask = 0;
    s_lanceStabMs = 0;
    s_player.dodgeMs = chargeMs;
    int32_t spd = applyDodgeDistance(s_player, 400); // the charge is a dash, so dash-distance buffs apply
    s_player.dodgeVxFx = (fxCos(ang) * spd) / 60;
    s_player.dodgeVyFx = (fxSin(ang) * spd) / 60;
    s_player.attackCooldownMs = (int16_t)(w->cooldownMs + chargeMs); // the 0.5s cooldown starts when the charge ends
    if (fxCos(s_player.aimAngle) != 0) s_player.flipX = fxCos(s_player.aimAngle) < 0;
    g_audio.playSfx(SfxId::stab);
    g_audio.playSfx(SfxId::dodge);
    spawnBurst(toInt(s_player.xFx), toInt(s_player.yFx), 0xc4a1ff, 8);
    netBroadcastAttack("umbral_lance", ang);
    int cometIdx = hasArtifact(s_player, "tiny_comet");
    if (cometIdx >= 0) {
        consumeUse(s_player, cometIdx, 1);
        s_cometTrailActiveMs = chargeMs;
        s_cometTrailAccumMs = 20;
        netBroadcastItemFx("tiny_comet");
        redrawSubScreen();
    }
    triggerShake(260, 2);
    s_lanceSlot = slotIdx;
    s_lanceDurabilityPaid = false;
    if (cometIdx >= 0) spendLanceDurability();
    return true;
}

static void updateLanceCharge(RoomData& r, int dt) {
    s_lanceMs = std::max(0, s_lanceMs - dt);
    const auto* w = Data::findWeapon("umbral_lance");
    if (!w) return;
    const int16_t a = s_lanceAngle;
    const fx32 c = fxCos(a), s = fxSin(a);
    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    const int tipU = 34; // enemies speared head-on ride on the lance tip
    const int minX = r.isTestRoom ? 21 * TILE_SIZE + 8 : 22;
    const int maxX = std::max(minX, r.widthTiles * TILE_SIZE - 22), maxY = std::max(22, r.heightTiles * TILE_SIZE - 22);

    for (int i = 0; i < r.enemyCount; i++) {
        auto& e = r.enemies[i];
        if (!e.alive || (s_lanceHitMask & (1u << i))) continue;
        const int dx = e.x - px, dy = e.y - py;
        const int u = (dx * c + dy * s) >> FX_SHIFT;
        const int v = (-dx * s + dy * c) >> FX_SHIFT;
        const int av = v < 0 ? -v : v;
        if (u >= 2 && u <= 44 && av <= (e.isBoss ? 14 : 8)) {
            // Directly in front: skewered. Regular enemies are carried on the tip and keep being stabbed; bosses just take the hit
            s_lanceHitMask |= (uint16_t)(1u << i);
            spendLanceDurability();
            spawnBurst(e.x, e.y, 0xc4a1ff, 6);
            wDamage(r, e, w->damageQ4, ((int)a) & 0x7FFF, true);
            if (!e.isBoss && e.alive) s_lanceImpaleMask |= (uint16_t)(1u << i);
            triggerShake(100, 2);
        } else if (u >= -4 && u <= 46 && av <= (e.isBoss ? 30 : 24)) {
            // Slightly off to one side: thrown out in that direction
            s_lanceHitMask |= (uint16_t)(1u << i);
            spendLanceDurability();
            spawnBurst(e.x, e.y, 0xc4a1ff, 4);
            const int16_t sideA = (int16_t)(a + (v > 0 ? 4096 : -4096));
            wDamage(r, e, 4, ((int)sideA) & 0x7FFF, true);
            if (e.alive && !e.isBoss) {
                const int nx = clampInt(e.x + toInt(fxCos(sideA) * 12), minX, maxX);
                const int ny = clampInt(e.y + toInt(fxSin(sideA) * 12), 22, maxY);
                if (enemyBoxFree(r, toFx(nx), toFx(ny))) {
                    e.xFx = toFx(nx); e.x = (int16_t)nx;
                    e.yFx = toFx(ny); e.y = (int16_t)ny;
                }
            }
            triggerShake(70, 1);
        }
    }
    bossHitNyarArm(r, px + toInt(c * 12), py + toInt(s * 12), 18, w->damageQ4);

    // The lance smashes any crate its head runs into
    bool smashed = false;
    wForEachCrate(r, [&](int i, int cx, int cy) {
        const int cu = ((cx - px) * c + (cy - py) * s) >> FX_SHIFT;
        const int cv = (-(cx - px) * s + (cy - py) * c) >> FX_SHIFT;
        if (cu >= 0 && cu <= 48 && (cv < 0 ? -cv : cv) <= 12) {
            wSmashCrate(r, i, cx, cy);
            smashed = true;
        }
        return false;
    });
    if (smashed) buildRoomTilemap();

    // Carry the impaled enemies along with the tip and stab them repeatedly
    s_lanceStabMs += dt;
    const bool stab = s_lanceStabMs >= 70;
    if (stab) s_lanceStabMs -= 70;
    for (int i = 0; i < r.enemyCount; i++) {
        if (!(s_lanceImpaleMask & (1u << i))) continue;
        auto& e = r.enemies[i];
        if (!e.alive) { s_lanceImpaleMask &= (uint16_t)~(1u << i); continue; }
        const int cx = clampInt(px + toInt(c * tipU), minX, maxX);
        const int cy = clampInt(py + toInt(s * tipU), 22, maxY);
        if (enemyBoxFree(r, toFx(cx), toFx(cy))) {
            e.xFx = toFx(cx); e.x = (int16_t)cx;
            e.yFx = toFx(cy); e.y = (int16_t)cy;
        }
        e.velXQ = e.velYQ = 0;
        if (stab) {
            spawnBurst(e.x, e.y, 0xd8bfff, 2);
            wDamage(r, e, 4, -1, false);
            if (!e.alive) s_lanceImpaleMask &= (uint16_t)~(1u << i);
        }
    }

    if (s_lanceMs <= 0) endLanceCharge(true);
}


static void firePlayerAttack() {
    auto& slot = s_player.inventory[s_player.activeSlot];
    if (s_player.attackCooldownMs > 0 || s_player.dodgeMs > 0) return;

    RoomData& r = curRoom();

    if (slot.category == ItemCategory::consumable) {
        s_player.attackCooldownMs = 250;
        useConsumable(s_player.activeSlot);
        return;
    }
    if (!slot.empty() && std::string_view(slot.id) == "wandering_eye") {
        s_player.attackCooldownMs = 250;
        useWanderingEyeWallBreak(s_player.activeSlot);
        return;
    }

    // Teammates are told the direction fired (auto aim included), picked before the hit can kill its target
    const int16_t aim = netActive() ? attackAimAngle(r) : 0;

    // Bare-fists weak punch when active slot is empty or holding a passive artifact
    if (slot.empty() || slot.category == ItemCategory::artifact) {
        if (s_player.dodgeMs > 0) return;
        s_player.attackCooldownMs = 300;
        wMeleeAttack(nullptr, s_player.activeSlot, r);
        netBroadcastAttack("unarmed", aim);
        return;
    }

    if (slot.category != ItemCategory::weapon) return;
    const auto* w = Data::findWeapon(slot.id);
    if (!w) return;
    if (w->style == WStyle::lance_charge) {
        tryLanceCharge(attackAimAngle(r));
        return;
    }
    if (s_player.dodgeMs > 0) return;
    fireEquippedWeapon(s_player.activeSlot, *w, r);
    // No cooldown means nothing was fired (no stamina, or a held weapon)
    if (s_player.attackCooldownMs > 0) netBroadcastAttack(w->id, aim);
}
#include "game_world.inc"

static void handleInteract() {
    RoomData& r = curRoom();
    int px = toInt(s_player.xFx);
    int py = toInt(s_player.yFx);

    // 1. Loot / Chests
    for (int i = 0; i < r.lootCount; i++) {
        auto& l = r.loot[i];
        if (l.collected) continue;
        if (l.kind != LootKind::chest && l.kind != LootKind::item) continue;
        if (iDistSq(l.x - px, l.y - py) >= 26 * 26) continue;
        if (l.kind == LootKind::chest) {
            openChest(r, l);
            return;
        }
        if (l.itemId) {
            pickupFloorItem(l);
            return;
        }
    }

    if (worldInteract()) return;
    // 7. Wandering Eye wall break when standing near a cracked wall
    int eyeSlot = hasArtifact(s_player, "wandering_eye");
    if (eyeSlot >= 0 && eyeSlot == s_player.activeSlot && isNearClosedSecretWall(px, py)) {
        useWanderingEyeWallBreak(eyeSlot);
        return;
    }

    // 8. Fallback: no world object in range and the active slot is a consumable -> use it
    const auto& activeItem = s_player.inventory[s_player.activeSlot];
    if (!activeItem.empty() && activeItem.category == ItemCategory::consumable) {
        useConsumable(s_player.activeSlot);
    }
}

#include "game_enemies.inc"
#include "game_bosses.inc"

// A melee swing / thrust animation (the local one is built from the s_slash* globals, teammates' from their attack events)
struct SlashFx {
    int timerMs = 0;
    int16_t angle = 0;
    int range = 0;
    bool is360 = false, whip = false, thrust = false, axe = false, lance = false;
    const char* icon = nullptr;
    uint32_t color = 0xffffff;
    int thrustSpr = 0;
};

static void renderSlashFx(const SlashFx& f, int sx, int sy) {
    if (f.timerMs <= 0) return;
    if (f.lance) {
        const fx32 lc = fxCos(f.angle), ls = fxSin(f.angle);
        Gfx::g_renderer.drawTopItem(sx + toInt(lc * 24), sy + toInt(ls * 24), Assets::findItemIcon("item_umbral_lance"), (int16_t)(f.angle + 4096), true, 512);
    } else if (f.axe) {
        // Obsidian Axe: slams forward 8px -> 24px over first 110ms, then impact ring at 24px
        int elapsed = 220 - f.timerMs;
        int dist = (elapsed < 110) ? (8 + (16 * elapsed) / 110) : 24;
        int ax = sx + toInt(fxCos(f.angle) * dist);
        int ay = sy + toInt(fxSin(f.angle) * dist);
        if (f.icon) {
            Gfx::g_renderer.drawTopItem(ax, ay, Assets::findItemIcon(f.icon), (int16_t)(f.angle + 4096), true);
        }
        if (elapsed >= 110) {
            int slamX = sx + toInt(fxCos(f.angle) * 24);
            int slamY = sy + toInt(fxSin(f.angle) * 24);
            for (int k = 0; k < 6; k++) {
                int16_t a = (int16_t)((k * BRAD_FULL) / 6);
                Gfx::g_renderer.drawTopProj(slamX + toInt(fxCos(a) * 14), slamY + toInt(fxSin(a) * 14), 1);
            }
        }
    } else if (f.whip || f.thrust) {
        // Forward thrust / whip line: thin spark streak ending at exact range + weapon sprite thrusting out
        int ext = (f.timerMs > 90) ? (180 - f.timerMs) : f.timerMs;
        if (f.thrust && f.icon) {
            bool isFork = (std::string_view(f.icon) == "item_shadow_fork");
            bool isNeedle = (std::string_view(f.icon) == "item_frost_needle");
            int maxThrust = std::min(f.range, isFork ? 36 : (isNeedle ? 20 : 28));
            if (maxThrust < 8) maxThrust = 8;
            int curDist = 6 + ((maxThrust - 6) * ext) / 90;
            int16_t pokeRot = (int16_t)(f.angle + (isFork ? 8192 : 4096));
            Gfx::g_renderer.drawTopItem(sx + toInt(fxCos(f.angle) * curDist), sy + toInt(fxSin(f.angle) * curDist),
                                        Assets::findItemIcon(f.icon), pokeRot, true);
            int sparkSpr = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);
            for (int d = 8; d <= f.range - 6; d += 6) {
                Gfx::g_renderer.drawTopProj(sx + toInt(fxCos(f.angle) * d), sy + toInt(fxSin(f.angle) * d), sparkSpr);
            }
        } else {
            int sprIdx = f.whip ? (int)(Assets::findProjSprite("proj_spore") - Assets::PROJ_BASE) : f.thrustSpr;
            int maxDist = (f.range * ext) / 90;
            for (int d = 8; d <= maxDist; d += 8) {
                Gfx::g_renderer.drawTopProj(sx + toInt(fxCos(f.angle) * d), sy + toInt(fxSin(f.angle) * d), sprIdx, f.angle, true);
            }
        }
    } else if (f.is360) {
        // Lantern Flail: centered on player, radius 27px -> 36px over 150ms
        int elapsed = clampInt(150 - f.timerMs, 0, 150);
        if (elapsed > 110 && (s_frame & 1)) { /* quick fade out */ }
        else {
            int baseSc = 460; // radius range*0.75 = 27px (large circle cell radius is 15px)
            int sc = baseSc + (baseSc * 35 * elapsed) / (100 * 150);
            Gfx::g_renderer.drawTopSlashCircle(sx, sy, sc, 0, true, f.color);
        }
    } else if (f.icon) {
        // Sweeping weapon sprite (crescent_katana, vine_scythe, frost_fang, astral_greatsword): 45-deg arc
        bool isGreatsword = (std::string_view(f.icon) == "item_astral_greatsword");
        bool isScythe = (std::string_view(f.icon) == "item_vine_scythe");
        int dur = isGreatsword ? 145 : 105;
        int elapsed = clampInt(dur - f.timerMs, 0, dur);
        int16_t sweepAng = (int16_t)(f.angle - 2048 + (elapsed * 4096) / dur);
        int16_t rotOff = isScythe ? 8192 : 4096;
        int radialOff = isGreatsword ? 22 : (isScythe ? 12 : 10);
        int trailR = isGreatsword ? 44 : (isScythe ? 35 : 21);
        int wx = sx + toInt(fxCos(sweepAng) * radialOff);
        int wy = sy + toInt(fxSin(sweepAng) * radialOff);
        if (isScythe) {
            // pivot is the handle base (6.5, 15) of the 16x16 sprite; the sprite rotates about its centre, so offset the centre to put the base on the radial-offset point
            const fx32 c = fxCos((int16_t)(sweepAng + rotOff)), s = fxSin((int16_t)(sweepAng + rotOff));
            const fx32 lx = -9696, ly = 45248; // (-1.5, 7) px * 404/256 in Q12
            wx -= toInt(fxMul(lx, c) - fxMul(ly, s));
            wy -= toInt(fxMul(lx, s) + fxMul(ly, c));
        }
        int swipeScale = isGreatsword ? 500 : (isScythe ? 404 : 294); // ~1.95x (fills 32x32 dbl box without clipping), 1.58x, 1.15x
        Gfx::g_renderer.drawTopItem(wx, wy, Assets::findItemIcon(f.icon), (int16_t)(sweepAng + rotOff), true, swipeScale);
        for (int k = -2; k <= 2; k++) {
            int16_t a = (int16_t)(f.angle + k * 1024);
            Gfx::g_renderer.drawTopProj(sx + toInt(fxCos(a) * trailR), sy + toInt(fxSin(a) * trailR), (k == 0) ? 1 : 0);
        }
    } else {
        // Default melee slash circle centered 16px in front of player (bare fists, Moonblade, Starcleaver, Echo Dagger, Honey Hammer)
        int slashX = sx + toInt(fxCos(f.angle) * 16);
        int slashY = sy + toInt(fxSin(f.angle) * 16);
        bool isHeavy = (f.range >= 40);
        int dur = isHeavy ? 220 : 150;
        int elapsed = clampInt(dur - f.timerMs, 0, dur);
        if (elapsed <= (dur * 3) / 4 || (s_frame & 1) == 0) {
            int baseSc = isHeavy ? 341 : 222; // Phaser circle radius 20 / 13 (cell radius 15) -> x1.35
            int sc = baseSc + (baseSc * 35 * elapsed) / (100 * dur);
            Gfx::g_renderer.drawTopSlashCircle(slashX, slashY, sc, 0, true, f.color);
        }
    }
}

static void updateParticles(int dt) {
    for (auto& pt : s_parts) {
        if (!pt.active) continue;
        pt.lifeMs -= warpDt(dt);
        if (pt.lifeMs <= 0) { pt.active = false; continue; }
        pt.xFx += warpVel(pt.vxFx);
        pt.yFx += warpVel(pt.vyFx);
    }
}

#include "game_net.inc"

static void showFloorToast() {
    if (s_isTutorial) {
        showToast("Tutorial: Learn the ropes of Glimmerdeep!", Gfx::COL_MINT);
        return;
    }
    const auto& biome = Data::BIOMES[s_floor.levelIndex % (int)Data::BIOMES.size()];
    char msg[64];
    std::snprintf(msg, sizeof(msg), "Floor %d: %s", biome.level, biome.name);
    showToast(msg, Gfx::COL_PINK);
}

static void closeShop() {
    s_shopOpen = false;
    s_shopClosedFrame = s_frame;
    redrawSubScreen();
}

// openMerchantShop buy callback: charges the price, swaps into the active slot and keeps the shop open
static void buyShopItem(int idx) {
    const ShopStockItem& st = curRoom().shopStock[idx];
    if (!st.itemId || st.sold) {
        g_audio.playSfx(SfxId::hit);
        return;
    }
    worldBuyShopItem(idx);
}

static void handleShopInput() {
    if (g_input.down & KEY_UP) { if (s_shopCursor > 0) s_shopCursor--; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.down & KEY_DOWN) { if (s_shopCursor < 3) s_shopCursor++; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.down & KEY_LEFT) { if (s_shopCursor < 3) s_shopCursor = (s_shopCursor + 2) % 3; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.down & KEY_RIGHT) { if (s_shopCursor < 3) s_shopCursor = (s_shopCursor + 1) % 3; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.attackDown()) { closeShop(); return; }
    else if (g_input.interactDown()) {
        if (s_shopCursor == 3) { closeShop(); return; }
        buyShopItem(s_shopCursor);
        return;
    }
    for (int i = 0; i < 3; i++) {
        int rx, ry, rw, rh;
        GameHud::shopCardTouchRect(i, rx, ry, rw, rh);
        if (g_input.touchInRect(rx, ry, rw, rh)) {
            s_shopCursor = i;
            if (!curRoom().shopStock[i].sold) buyShopItem(i);
            else redrawSubScreen();
            return;
        }
    }
    int rx, ry, rw, rh;
    GameHud::shopCloseTouchRect(rx, ry, rw, rh);
    if (g_input.touchInRect(rx, ry, rw, rh)) closeShop();
}

static void handleMapInput() {
    if (g_input.mapToggleDown() || g_input.attackDown() || g_input.touchDown) {
        s_mapExpanded = false;
        s_shopClosedFrame = s_frame;
        redrawSubScreen();
    }
}

static bool handlePauseInput() { // true when the choice left this room (skip floor / quit)
    const int n = GameHud::pauseButtonCount(s_isTutorial);
    int chosen = -1;
    if (g_input.down & KEY_UP) { s_pauseCursor = (s_pauseCursor + n - 1) % n; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.down & KEY_DOWN) { s_pauseCursor = (s_pauseCursor + 1) % n; g_audio.playSfx(SfxId::swing); redrawSubScreen(); }
    else if (g_input.interactDown()) chosen = s_pauseCursor;
    for (int i = 0; i < n && chosen < 0; i++) {
        int rx, ry, rw, rh;
        if (GameHud::pauseButtonTouchRect(s_isTutorial, i, rx, ry, rw, rh) && g_input.touchInRect(rx, ry, rw, rh)) chosen = i;
    }
    if (chosen < 0) return false;
    switch (GameHud::pauseButtonKind(s_isTutorial, chosen)) {
        case GameHud::PAUSE_BTN_RESUME:
            s_paused = false;
            redrawSubScreen();
            break;
        case GameHud::PAUSE_BTN_AUDIO:
            g_save.settings().muted = !g_save.settings().muted;
            g_audio.applySettings();
            g_save.markDirty();
            redrawSubScreen();
            break;
        case GameHud::PAUSE_BTN_SKIP:
            s_paused = false;
            redrawSubScreen();
            advanceFloor();
            return true;
        default:
            s_paused = false;
            g_audio.stopAllGameplayLoops();
            g_audio.setMusicTrack(MusicTrack::menu);
            g_scenes.start(SceneId::menu);
            return true;
    }
    return false;
}

// B closes the pause menu like it closes the shop / map
static bool handlePauseMenu() {
    if (g_input.attackDown()) {
        s_paused = false;
        s_attackLatch = true;
        s_pauseCursor = 0;
        redrawSubScreen();
        return false;
    }
    if (g_input.held & KEY_B) s_attackLatch = true;
    return handlePauseInput();
}

// Player body is 7x7 at offset (4.5, 9.5) in the centre-origin 16x24 frame: x in [px-3.5, px+3.5], y in [py-2.5, py+4.5]
static constexpr fx32 BODY_HALF_W_FX = 14336;
static constexpr fx32 BODY_TOP_FX = -10240;
static constexpr fx32 BODY_BOTTOM_FX = 18432;

static bool playerBodyBlocked(const RoomData& r, fx32 xFx, fx32 yFx) {
    fx32 left = xFx - BODY_HALF_W_FX, right = xFx + BODY_HALF_W_FX - 1;
    fx32 top = yFx + BODY_TOP_FX, bottom = yFx + BODY_BOTTOM_FX - 1;
    if (left < 0 || top < 0) return true;
    int tx0 = toInt(left) / TILE_SIZE, tx1 = toInt(right) / TILE_SIZE;
    int ty0 = toInt(top) / TILE_SIZE, ty1 = toInt(bottom) / TILE_SIZE;
    for (int ty = ty0; ty <= ty1; ty++) {
        for (int tx = tx0; tx <= tx1; tx++) {
            if (isTileSolid(r, tx, ty)) return true;
        }
    }
    return false;
}

// Arcade-physics style axis move: slides flush against walls
static void movePlayerBody(const RoomData& r, fx32 vxFx, fx32 vyFx) {
    auto step = [&](fx32& pos, fx32 delta, bool horizontal) {
        if (delta == 0) return;
        fx32 nx = horizontal ? pos + delta : s_player.xFx;
        fx32 ny = horizontal ? s_player.yFx : pos + delta;
        if (!playerBodyBlocked(r, nx, ny)) { pos += delta; return; }
        for (fx32 s = std::abs(delta) / 2; s >= 64; s /= 2) {
            fx32 d = delta > 0 ? s : -s;
            fx32 tx = horizontal ? pos + d : s_player.xFx;
            fx32 ty = horizontal ? s_player.yFx : pos + d;
            if (!playerBodyBlocked(r, tx, ty)) pos += d;
        }
    };
    step(s_player.xFx, vxFx, true);
    step(s_player.yFx, vyFx, false);
}

// GameScene.updatePlayerMovement: dodge, walking, animation frames and wall collision
static void updatePlayerMotion(RoomData& r) {
    const int DT_MS = frameDtMs();
    const int FRAME_MS = DT_MS;
    const uint32_t timeMs = s_frame * 50u / 3u;
    int mx = g_input.moveX(), my = g_input.moveY();
    const bool wantDodge = g_input.dodgeDown();
    if (s_giantStepShakeCooldownMs > 0) s_giantStepShakeCooldownMs -= DT_MS;

    // Grabbed / thrown by the Nyarlathotep arm: no walking or dodging
    if (bossPlayerLocked()) {
        fx32 bvx = 0, bvy = 0;
        bossPlayerMotion(bvx, bvy, DT_MS);
        movePlayerBody(r, bvx, bvy);
        return;
    }
    // Pinned by a spike trap: can't move; a dodge press frees the player
    if (s_spikePinnedMs > 0) {
        if (hasStatus(s_player, StatusId::giant) || (wantDodge && s_player.dodgeMs <= 0 && s_player.stamina >= 100)) {
            s_spikePinnedMs = 0;
        } else {
            return;
        }
    }

    const bool diagonal = (mx != 0 && my != 0);
    const int32_t dirX = diagonal ? mx * 2896 : mx * 4096;
    const int32_t dirY = diagonal ? my * 2896 : my * 4096;

    const bool lanceHeld = !s_player.inventory[s_player.activeSlot].empty() && std::string_view(s_player.inventory[s_player.activeSlot].id) == "umbral_lance";
    if (wantDodge && lanceHeld) {
        // The lance replaces the dash: the dash button charges with it
        tryLanceCharge(s_player.aimAngle);
    } else if (wantDodge && s_player.dodgeMs <= 0 && s_player.stamina >= 100) {
        s_player.stamina -= 100;
        s_player.dodgeMs = 200;
        int32_t ddx = dirX, ddy = dirY;
        if (mx == 0 && my == 0) {
            ddx = fxCos(s_player.aimAngle);
            ddy = fxSin(s_player.aimAngle);
        }
        int32_t dashSpd = applyDodgeDistance(s_player, 230);
        s_player.dodgeVxFx = (ddx * dashSpd) / 60;
        s_player.dodgeVyFx = (ddy * dashSpd) / 60;
        g_audio.playSfx(SfxId::dodge);
        spawnBurst(toInt(s_player.xFx), toInt(s_player.yFx), 0x66ffd9, 5);
        int cometIdx = hasArtifact(s_player, "tiny_comet");
        if (cometIdx >= 0) {
            consumeUse(s_player, cometIdx, 1);
            s_cometTrailActiveMs = 240;
            s_cometTrailAccumMs = 20;
            netBroadcastItemFx("tiny_comet");
            redrawSubScreen();
        }
    }

    fx32 vx = 0, vy = 0;
    if (s_player.dodgeMs > 0) {
        s_player.dodgeMs -= FRAME_MS;
        if (s_lanceMs > 0) {
            updateLanceCharge(r, DT_MS);
            if (s_player.dodgeMs <= 0 && s_lanceMs > 0) endLanceCharge(true);
        }
        vx = s_player.dodgeVxFx;
        vy = s_player.dodgeVyFx;
        s_player.animFrame = 4;
        if (s_cometTrailActiveMs > 0) {
            s_cometTrailActiveMs -= DT_MS;
            s_cometTrailAccumMs += DT_MS;
            while (s_cometTrailAccumMs >= 20) {
                s_cometTrailAccumMs -= 20;
                int jx = (int)((s_frame * 37) % 5u) - 2;
                int jy = (int)((s_frame * 53) % 5u) - 2;
                int cx = toInt(s_player.xFx) + jx;
                int cy = toInt(s_player.yFx) + jy;
                for (auto& cn : s_cometNodes) {
                    if (!cn.active) {
                        cn = { true, (int16_t)cx, (int16_t)cy, 1100, 0 };
                        break;
                    }
                }
            }
        }
    } else {
        if (s_lanceMs > 0) endLanceCharge(true);
        s_cometTrailActiveMs = 0;
        int32_t spd100 = 9600; // 96 px/s
        if (s_floor.modifier == Data::LevelModifierId::enchanted_floors) spd100 = (spd100 * 115) / 100;
        if (s_playerWindSlowMs > 0) spd100 /= 2;
        spd100 = applyStatusSpeed(s_player, spd100);
        vx = (dirX * spd100) / 6000;
        vy = (dirY * spd100) / 6000;
        const bool moving = (mx != 0 || my != 0);
        if (moving && hasStatus(s_player, Data::StatusEffectId::giant) && s_giantStepShakeCooldownMs <= 0) {
            triggerShake(65, 1);
            s_giantStepShakeCooldownMs = 240;
        }
        if (mx != 0) s_player.flipX = (mx < 0);
        if (moving && g_save.settings().autoFaceMove && !g_input.aimLeftHeld() && !g_input.aimRightHeld()) {
            s_player.aimAngle = fxAtan2(my, mx);
        }
        s_player.animFrame = moving ? (((timeMs / 160) % 2 == 0) ? 2 : 3) : (uint8_t)((timeMs / 380) % 2);
    }

    movePlayerBody(r, vx, vy);
}

static void gameSceneEnterImpl(bool tutorial, uint32_t seed, int levelIndex, bool multiplayer) {
    Gfx::invalidateTextCache();
    s_player = PlayerState{};
    s_mp = multiplayer;
    s_mpEnding = false;
    s_netHostLost = false;
    s_netWasAuthority = false;
    s_netContactCdMs = 0;
    s_netBossHitCdMs = 0;
    s_netLastX = 0;
    s_netLastY = 0;
    s_remote.clear();
    s_netLootUids.clear();
    netResetTargets();
    if (multiplayer) netSetupCallbacks();
    for (auto& p : s_projs) p = Projectile{};
    for (auto& pt : s_parts) pt = Particle{};
    s_isTutorial = tutorial;
    s_bossSupplyMs = 0;
    s_timeWarpMs = 0;
    s_warpVig = 0;
    s_paused = false;
    s_attackLatch = false;
    s_shopOpen = false;
    s_mapExpanded = false;
    s_player.hp = 16;
    s_player.maxHp = 16;
    s_player.stamina = 400;
    s_player.maxStamina = 400;
    s_runStartFrame = s_frame;
    s_camRoomKey = -1;
    s_staminaRegenMs = 0;
    s_burnFxMs = 0;
    s_prevShards = 0;
    s_totalShards = 0;
    s_roomsCompletedPrior = 0;
    s_runBought = s_runHealed = s_runSkippedRoom = false;
    s_runEnding = false;
    s_toastMs = 0;
    s_prompt[0] = '\0';
    s_shakeMs = 0;
    s_shakeMag = 0;
    s_playerHitFlashMs = 0;
    s_statusTickMs = 0;
    s_doorCooldownMs = 0;
    s_giantStepShakeCooldownMs = 0;
    s_giantStompCooldownMs = 0;
    s_consumableShot = false;
    s_pauseCursor = 0;
    s_shopCursor = 0;
    s_testWaveCount = 4;
    s_testSpawnCooldownMs = 0;
    for (auto& m : s_meteors) m.active = false;
    for (auto& d : s_decoyAgeMs) d = 0;
    for (auto& sk : s_skeletons) sk = SummonedSkeleton{};
    s_player.inventory[0] = createItemInstance("moonblade");
    s_player.inventory[1] = createItemInstance("heartdew_potion");
    g_save.discoverItem("moonblade");
    g_save.discoverItem("heartdew_potion");

    auto cm = g_save.settings().cheatMode;
    // The TESTER cheat (empty inventory + test floor) is solo only, as on 3DS
    bool testerOn = !multiplayer && (cm == CheatMode::tester || cm == CheatMode::immortal_tester);
    if (testerOn && !tutorial) {
        s_player.inventory[0] = InventoryItem{};
        s_player.inventory[1] = InventoryItem{};
    }
    s_runDateNum = getDailyDateNum();
    s_dailyRun = (seed == getSeedForDate(s_runDateNum, 0));
    bossOnNewFloor();
    s_tutorialReturnToMenu = tutorial && g_scenes.tutorialReturnToMenu();
    s_l7GateToastShown = false;
    if (tutorial) {
        generateTutorialFloor(s_floor, seed);
        initFloorWeather();
        enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
    } else if (testerOn) {
        generateTestFloor(s_floor, seed);
        initFloorWeather();
        enterRoom(0, 2, 10, 25);
    } else {
        const int players = multiplayer ? std::max(1, (int)Net::g_net.players.size()) : 1;
        generateFloor(s_floor, levelIndex, seed, players);
        if (multiplayer) {
            s_mpFloorSeed = seed;
            netAssignFloorLootUids();
        } else {
            initFloorWeather();
        }
        if (levelIndex == 6) enterRoomPx(s_floor.startGx, s_floor.startGy, 64, 72);
        else enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
    }
    showFloorToast();
}

void gameSceneEnter(bool tutorial, uint32_t seed) {
    gameSceneEnterImpl(tutorial, seed, 0, false);
}

void gameSceneEnterMp(uint32_t seed, int levelIndex) {
    gameSceneEnterImpl(false, seed, levelIndex, true);
}

void gameSceneUpdate() {
    // The floor's sprites and effects are loaded when it is first entered (no-ops otherwise)
    Gfx::g_renderer.setFloorSprites(s_floor.levelIndex);
    g_audio.setFloor(s_floor.levelIndex);
    s_frame++;
    const int DT_MS = frameDtMs();
    s_fxClockMs += (uint32_t)warpDt(DT_MS);
    if (s_paused && !netActive()) s_runStartFrame++; // the run timer does not advance while single player is paused
    s_player.runElapsedMs = (s_frame - s_runStartFrame) * 50u / 3u;

    // Pause toggle (START / ESC): with an overlay (pause/shop/map) open it closes everything, otherwise it pauses
    if (g_input.pauseDown()) {
        if (s_paused || s_shopOpen || s_mapExpanded) {
            if (s_shopOpen || s_mapExpanded) s_shopClosedFrame = s_frame;
            s_paused = false;
            s_shopOpen = false;
            s_mapExpanded = false;
        } else {
            s_paused = true;
            if (!netActive()) {
                g_save.flushIfDirty(); // pausing is a safe moment for the slow SD / EEPROM write
                // Held-weapon / ambient loops are only refreshed by the world update, which is skipped while paused
                g_audio.setLaserActive(false);
                g_audio.setFlamethrowerActive(false);
                g_audio.setGrappleReelActive(false);
                g_audio.updateAmbient(false, false);
            }
        }
        s_pauseCursor = 0;
        redrawSubScreen();
        if (!netActive()) return;
    }

    // The pause menu freezes single player; online the game runs on and the player's buttons go to the menu
    const bool menuOpen = s_paused;
    if (menuOpen) {
        if (handlePauseMenu() || !netActive()) return;
        if (s_player.downed) { // or LEFT / RIGHT in the menu would also switch the spectated teammate
            g_input.down = 0;
            g_input.held = 0;
            g_input.touchDown = false;
        }
    }

    if (netDownedFrame(DT_MS)) return;

    // Menu / shop / full map are overlays: the world keeps running but the player's own input is ignored
    const bool overlay = menuOpen || s_shopOpen || s_mapExpanded || s_frame <= s_shopClosedFrame + 1;
    if (overlay && (g_input.held & KEY_B)) s_attackLatch = true;
    if (!menuOpen) {
        if (s_shopOpen) handleShopInput();
        else if (s_mapExpanded) handleMapInput();
    }
    if (overlay) {
        g_input.down = 0;
        g_input.held = 0;
        g_input.touchDown = false;
    } else if (s_attackLatch) {
        // The B press that closed an overlay must not also fire the held item: ignore B until it is released
        if (g_input.held & KEY_B) {
            g_input.down &= ~KEY_B;
            g_input.held &= ~KEY_B;
        } else {
            s_attackLatch = false;
        }
    }

    // X button: cycle to next inventory slot (minimap stays visible on bottom half)
    if (g_input.mapToggleDown()) {
        s_player.activeSlot = (int8_t)((s_player.activeSlot + 1) % MAX_INV_SLOTS);
        redrawSubScreen();
    }

    // Bottom Screen 3-slot inventory touch selection, minimap tap and DROP hint
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        int rx, ry, rw, rh;
        if (GameHud::slotTouchRect(i, rx, ry, rw, rh) && g_input.touchInRect(rx, ry, rw, rh)) {
            if (s_player.activeSlot != i) g_audio.playSfx(SfxId::swing);
            s_player.activeSlot = (int8_t)i;
            redrawSubScreen();
        }
    }
    {
        int rx, ry, rw, rh;
        GameHud::mapTouchRect(rx, ry, rw, rh);
        if (g_input.touchInRect(rx, ry, rw, rh)) {
            s_mapExpanded = true;
            redrawSubScreen();
            return;
        }
        if (g_save.settings().showControlHints) {
            GameHud::dropTouchRect(rx, ry, rw, rh);
            if (g_input.touchInRect(rx, ry, rw, rh)) dropActiveItem();
        }
    }
    if (!netActive() && g_save.settings().cheatMode != CheatMode::off) {
        int rx, ry, rw, rh;
        GameHud::skipTouchRect(rx, ry, rw, rh);
        if (g_input.touchInRect(rx, ry, rw, rh)) {
            g_audio.playSfx(SfxId::pickup);
            if (curRoom().isTestRoom) {
                generateFloor(s_floor, 0, getSeedForDate(s_runDateNum, 0));
                enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
                showFloorToast();
            } else {
                advanceFloor();
            }
            return;
        }
    }

    // SELECT: drop current held item onto the floor
    if (g_input.miscDown()) {
        dropActiveItem();
    }

    if (s_player.shards > s_prevShards) s_totalShards += (uint32_t)(s_player.shards - s_prevShards);
    s_prevShards = s_player.shards;
    if (s_totalShards >= 50) Ach::unlock(Ach::HOARDER);

    if (s_toastMs > 0) s_toastMs -= DT_MS;
    if (s_toastMs <= 0) {
        Ach::Id achId;
        if (Ach::popPending(achId)) {
            char msg[64];
            std::snprintf(msg, sizeof(msg), "Achievement: %s", Ach::DEFS[achId].name);
            showToast(msg, Gfx::COL_YELLOW);
            g_audio.playSfx(SfxId::unlock);
        }
    }
    if (s_shakeMs > 0) {
        s_shakeMs -= DT_MS;
        if (s_shakeMs <= 0) {
            s_shakeMs = 0;
            s_shakeMag = 0;
        }
    }
    if (s_slashTimerMs > 0) {
        const int prevSlashMs = s_slashTimerMs;
        s_slashTimerMs -= DT_MS;
        if (s_slashWhip && prevSlashMs > 90 && s_slashTimerMs <= 90) {
            const int whipLen = s_slashRange + 12; // Phaser spawnThornWhipAnim: burst once the 85ms extension reaches its tip
            spawnBurst(toInt(s_player.xFx) + toInt(fxCos(s_slashAngle) * whipLen), toInt(s_player.yFx) + toInt(fxSin(s_slashAngle) * whipLen), 0x34d399, 3);
        }
    }
    if (s_frostShotDelayMs > 0) {
        s_frostShotDelayMs -= DT_MS;
        if (s_frostShotDelayMs <= 0) {
            s_frostShotDelayMs = 0;
            g_audio.playSfx(SfxId::magic_shoot);
            spawnBurst(s_frostTipX, s_frostTipY, 0xe0f2fe, 3);
            if (Projectile* sp = wNewProj(toFx(s_frostTipX), toFx(s_frostTipY), s_frostAngle, s_frostSpeed, s_frostDmgQ4, 1600, wProjSpr("proj_orb"), 0xe0f2fe)) {
                sp->freezes = true;
            }
        }
    }
    if (s_echoWaveTimerMs > 0) s_echoWaveTimerMs -= DT_MS;
    if (s_echoSlashDelayMs > 0) {
        s_echoSlashDelayMs -= DT_MS;
        if (s_echoSlashDelayMs <= 0) {
            RoomData& rm = curRoom();
            int ex = toInt(s_player.xFx) + toInt(fxCos(s_echoAngle) * 16);
            int ey = toInt(s_player.yFx) + toInt(fxSin(s_echoAngle) * 16);
            s_slashTimerMs = 140;
            s_slashAngle = s_echoAngle;
            s_slashRange = clampInt(s_echoRange, 18, 64);
            s_slash360 = false;
            s_slashWhip = false;
            s_slashThrust = false;
            s_slashAxeSlam = false;
            s_slashWeaponIcon = nullptr;
            s_slashColor24 = 0xc084fc;
            int rSq = s_echoRange * s_echoRange;
            for (int i = 0; i < rm.enemyCount; i++) {
                if (rm.enemies[i].alive && iDistSq(rm.enemies[i].x - ex, rm.enemies[i].y - ey) <= rSq) {
                    damageEnemy(rm, rm.enemies[i], s_echoDmgQ4);
                }
            }
        }
    }
    wUpdateTimers(curRoom());
    if (s_boltMs > 0) s_boltMs -= DT_MS;
    if (s_chaosDiceMs > 0) s_chaosDiceMs -= DT_MS;
    if (s_chaosRingMs > 0) s_chaosRingMs -= DT_MS;
    if (s_grappleLineMs > 0) s_grappleLineMs -= DT_MS;
    if (s_grapplePullMs > 0) {
        s_grapplePullMs -= DT_MS;
        int t = (s_grapplePullMs > 0) ? (s_grappleDurMs - s_grapplePullMs) : s_grappleDurMs;
        // Linear: constant pull speed
        int ease = (t * 256) / s_grappleDurMs;
        s_player.xFx = toFx(s_grappleStartX + ((s_grappleDestX - s_grappleStartX) * ease) / 256);
        s_player.yFx = toFx(s_grappleStartY + ((s_grappleDestY - s_grappleStartY) * ease) / 256);
        if (s_grappleTargetIdx < 0) { // flying along a line: enemies are hit, and flash, as the player passes through them
            RoomData& pr0 = curRoom();
            for (int i = 0; i < pr0.enemyCount; i++) {
                if (!pr0.enemies[i].alive || ((s_grapplePathHit >> i) & 1u)) continue;
                const int rad = pr0.enemies[i].isBoss ? 18 : 14;
                if (iDistSq(pr0.enemies[i].x - toInt(s_player.xFx), pr0.enemies[i].y - toInt(s_player.yFx)) <= rad * rad) {
                    s_grapplePathHit |= 1u << i;
                    damageEnemy(pr0, pr0.enemies[i], 8, s_grappleAng); // 2.0 dmg
                }
            }
        }
        if (s_grapplePullMs <= 0) {
            s_grapplePullMs = 0;
            RoomData& rm = curRoom();
            // Launched along a line (no enemy target): every enemy on or near that line is hit once
            uint32_t pathHit = s_grapplePathHit;
            if (s_grappleTargetIdx < 0) {
                const int sdx = s_grappleDestX - s_grappleStartX, sdy = s_grappleDestY - s_grappleStartY;
                const int segSq = sdx * sdx + sdy * sdy;
                for (int i = 0; i < rm.enemyCount; i++) {
                    if (!rm.enemies[i].alive || ((pathHit >> i) & 1u)) continue;
                    const int num = (rm.enemies[i].x - s_grappleStartX) * sdx + (rm.enemies[i].y - s_grappleStartY) * sdy;
                    int cx = s_grappleStartX, cy = s_grappleStartY;
                    if (segSq > 0 && num >= segSq) { cx = s_grappleDestX; cy = s_grappleDestY; }
                    else if (segSq > 0 && num > 0) { cx += (int)(((int64_t)sdx * num) / segSq); cy += (int)(((int64_t)sdy * num) / segSq); }
                    const int rad = rm.enemies[i].isBoss ? 18 : 14;
                    if (iDistSq(rm.enemies[i].x - cx, rm.enemies[i].y - cy) <= rad * rad) {
                        pathHit |= 1u << i;
                        damageEnemy(rm, rm.enemies[i], 8, s_grappleAng); // 2.0 dmg
                    }
                }
            }
            if (s_grappleTargetIdx >= 0 && s_grappleTargetIdx < rm.enemyCount && rm.enemies[s_grappleTargetIdx].alive) {
                g_audio.playSfx(SfxId::heavy_slam);
                auto& be = rm.enemies[s_grappleTargetIdx];
                int bx = be.x, by = be.y;
                damageEnemy(rm, be, 8, s_grappleAng); // 2.0 dmg
                for (int i = 0; i < rm.enemyCount; i++) {
                    if (i == s_grappleTargetIdx || !rm.enemies[i].alive) continue;
                    int dx = rm.enemies[i].x - bx, dy = rm.enemies[i].y - by;
                    if (iDistSq(dx, dy) <= 26 * 26) {
                        int16_t kb = iDistSq(dx, dy) > 4 ? fxAtan2(dy, dx) : s_grappleAng;
                        damageEnemy(rm, rm.enemies[i], 8, kb);
                    }
                }
            } else if (s_grappleTargetIdx < 0 && s_grappleWallHit) {
                bool slammedAny = false;
                for (int i = 0; i < rm.enemyCount; i++) {
                    if (!rm.enemies[i].alive || ((pathHit >> i) & 1u)) continue;
                    int dx = rm.enemies[i].x - s_grappleX2, dy = rm.enemies[i].y - s_grappleY2;
                    if (iDistSq(dx, dy) <= 28 * 28) {
                        int16_t kb = iDistSq(dx, dy) > 4 ? fxAtan2(dy, dx) : s_grappleAng;
                        damageEnemy(rm, rm.enemies[i], 8, kb);
                        slammedAny = true;
                    }
                }
                if (slammedAny) {
                    g_audio.playSfx(SfxId::heavy_slam);
                    spawnBurst(s_grappleDestX, s_grappleDestY, 0xcbd5e1, 6);
                }
            }
        }
    }
    if (s_voidRiftMs > 0) s_voidRiftMs -= DT_MS;
    for (auto& cb : s_cbSteps) {
        if (!cb.active) continue;
        if (cb.lifeMs > 0) {
            cb.lifeMs -= DT_MS;
            if (cb.lifeMs <= 0) cb.active = false;
        } else {
            cb.delayMs -= DT_MS;
            if (cb.delayMs <= 0) {
                cb.lifeMs = 280;
                wCloudbreakerStepHit(curRoom(), cb.x, cb.y);
            }
        }
    }
    for (auto& cn : s_cometNodes) {
        if (!cn.active) continue;
        cn.lifeMs -= DT_MS;
        if (cn.lifeMs <= 0) { cn.active = false; continue; }
        RoomData& crm = curRoom();
        for (int i = 0; i < crm.enemyCount; i++) {
            auto& e = crm.enemies[i];
            if (!e.alive || (cn.hitMask & (1u << i))) continue;
            int rad = e.isBoss ? 18 : 13;
            if (iDistSq(e.x - cn.x, e.y - cn.y) <= rad * rad) {
                cn.hitMask |= (1u << i);
                spawnBurst(e.x, e.y, 0xffe066, 3);
                damageEnemy(crm, e, 2 * 4); // 2.0 dmg
            }
        }
    }
    for (auto& d : s_decoys) {
        if (!d.active) continue;
        d.timerMs -= DT_MS;
        if (d.timerMs <= 0) {
            d.active = false;
            // The Decoy Plush blast hurts enemies and crates but must not open secret walls
            triggerStarBomb(d.x, d.y, false, d.visual);
        }
    }
    for (int mIdx = 0; mIdx < MAX_METEORS; mIdx++) {
        auto& m = s_meteors[mIdx];
        if (!m.active) continue;
        RoomData& rm = curRoom();
        if (m.blazeMs > 0) {
            m.blazeMs -= DT_MS;
            if (m.blazeMs <= 0) m.active = false;
        } else if (m.fallMs > 0) {
            m.fallMs -= DT_MS;
            if (m.fallMs <= 0) {
                m.fallMs = 0;
                m.blazeMs = 440;
                g_audio.playSfx(SfxId::meteor_crash);
                triggerShake(120, 4);
                spawnBurst(m.mx, m.my, 0xff6b35, 16);
                spawnFireParticles(m.mx, m.my, 5);
                for (int i = 0; i < rm.enemyCount && !m.visual; i++) {
                    if (rm.enemies[i].alive && iDistSq(rm.enemies[i].x - m.mx, rm.enemies[i].y - m.my) <= 44 * 44) {
                        damageEnemy(rm, rm.enemies[i], 6 * 4); // 6.0 dmg
                    }
                }
                if (!m.visual) {
                    int cIdx[16], cX[16], cY[16];
                    int nCrates = collectCrates(rm, cIdx, cX, cY);
                    for (int i = 0; i < nCrates; i++) {
                        if (iDistSq(cX[i] - m.mx, cY[i] - m.my) <= 44 * 44) smashCrateAt(rm, cIdx[i], cX[i], cY[i]);
                    }
                    if (nCrates > 0) buildRoomTilemap();
                }
            }
        } else {
            m.delayMs -= DT_MS;
            if (m.delayMs <= 0) {
                int aliveIdx[MAX_ROOM_ENEMIES];
                int aliveN = 0;
                for (int i = 0; i < rm.enemyCount; i++) {
                    if (rm.enemies[i].alive) aliveIdx[aliveN++] = i;
                }
                if (aliveN > 0) {
                    int pick = aliveIdx[(s_frame + (uint32_t)mIdx * 7) % (uint32_t)aliveN];
                    m.mx = rm.enemies[pick].x;
                    m.my = rm.enemies[pick].y;
                } else {
                    int maxX = std::max(32, rm.widthTiles * TILE_SIZE - 32);
                    int maxY = std::max(32, rm.heightTiles * TILE_SIZE - 32);
                    int ox = (int)((s_frame * 37 + mIdx * 73) % 129) - 64;
                    int oy = (int)((s_frame * 53 + mIdx * 41) % 129) - 64;
                    m.mx = (int16_t)clampInt(toInt(s_player.xFx) + ox, 32, maxX);
                    m.my = (int16_t)clampInt(toInt(s_player.yFx) + oy, 32, maxY);
                }
                m.fallMs = 260;
                netBroadcastItemFx("meteor_whistle", m.mx, m.my);
            }
        }
    }
    for (auto& s : s_slimeSplatters) {
        if (!s.active) continue;
        s.lifeMs -= warpDt(DT_MS);
        if (s.lifeMs <= 0) { s.active = false; continue; }
        RoomData& rm = curRoom();
        if (s.fromEnemy) {
            if (iDistSq(toInt(s_player.xFx) - s.x, toInt(s_player.yFx) - s.y) <= s.radius * s.radius) {
                addStatus(s_player, StatusId::sluggish, 800);
            }
        } else {
            for (int i = 0; i < rm.enemyCount; i++) {
                auto& e = rm.enemies[i];
                if (e.alive && iDistSq(e.x - s.x, e.y - s.y) <= s.radius * s.radius) {
                    if (e.slowMs < 600) e.slowMs = 600;
                }
            }
        }
    }
    // Floor Weather (Level 1 rain, Level 2 gusts of wind, Level 6 acid rain): gusts slow and acid rain hurts, online too
    {
        bool rainOn = worldUpdateWeather(warpDt(DT_MS));
        g_audio.updateAmbient(rainOn, s_hasBuzzingEnemy, isRoomAcidRainActive(s_player.gx, s_player.gy));
    }

    if (s_player.attackCooldownMs > 0) s_player.attackCooldownMs -= DT_MS;
    if (s_player.invulnMs > 0) s_player.invulnMs -= DT_MS;
    if (s_roomEntryGraceMs > 0) s_roomEntryGraceMs = std::max(0, s_roomEntryGraceMs - DT_MS);
    if (s_playerHitFlashMs > 0) s_playerHitFlashMs -= DT_MS;
    // Stamina: 1 pip (100) every 3s while not dodging
    if (s_player.dodgeMs <= 0 && s_player.stamina < s_player.maxStamina) {
        s_staminaRegenMs += DT_MS;
        if (s_staminaRegenMs >= 3000) {
            s_staminaRegenMs = 0;
            s_player.stamina = (int16_t)std::min((int)s_player.maxStamina, s_player.stamina + 100);
        }
    }

    // L / R Aim Rotation
    constexpr int16_t AIM_ROT_STEP = 512; // ~280 deg/sec at 60fps
    if (g_input.aimLeftHeld())  s_player.aimAngle = (s_player.aimAngle - AIM_ROT_STEP) & (BRAD_FULL - 1);
    if (g_input.aimRightHeld()) s_player.aimAngle = (s_player.aimAngle + AIM_ROT_STEP) & (BRAD_FULL - 1);

    // Dodge (Y) and movement (D-Pad)
    RoomData& r = curRoom();
    updatePlayerMotion(r);

    // Status effect timers, burning/poison/warmth ticks, giant stomp, item visuals (game_items.inc)
    updatePlayerStatusEffects(DT_MS);

    // Room door transitions (normal + revealed secret walls)
    checkDoorTransitions(r);
    if (s_player.gx != r.gx || s_player.gy != r.gy) return;

    // World: lava/spike hazards, shard/heart pickup + magnet, plates/blocks/simon (game_world.inc)
    worldUpdate(DT_MS);

    // Status ticks run in updatePlayerStatusEffects()

    // Attack (B - holding B auto-fires weapons, fists and consumables like Phaser's held attack) & Interact (A)
    bool holdFire = false;
    if (g_input.attackHeld() && s_player.dodgeMs <= 0) {
        holdFire = true;
    }
    if ((g_input.attackDown() || g_input.attackHeld() || holdFire) && s_player.dodgeMs <= 0) firePlayerAttack();
    if (g_input.interactDown()) {
        // Taking the exit portal swaps the whole floor: `r` (and everything else this frame still holds) now describes a room of the old floor
        const uint32_t floorSerial = s_floorSerial;
        handleInteract();
        if (floorSerial != s_floorSerial || s_player.gx != r.gx || s_player.gy != r.gy) return;
    }

    // Continuous weapons (Haunter's Eye beam, Flamethrower)
    wUpdateHeldWeapons(r);
    g_audio.setLaserActive(s_beamActive);
    g_audio.setGrappleReelActive(s_grapplePullMs > 0);

    // Update projectiles
    if (s_timeWarpMs > 0) s_timeWarpMs = std::max(0, s_timeWarpMs - DT_MS);
    const int PROJ_DT = warpDt(DT_MS);
    s_eDt = PROJ_DT;
    for (auto& pr : s_projs) {
        if (!pr.active) continue;
        if (!pr.fromPlayer && pr.frozenMs > 0) {
            // Time-frozen: hangs in place, keeps its remaining life, and still hurts on contact
            pr.frozenMs = (int16_t)std::max(0, pr.frozenMs - PROJ_DT);
            enemyProjContact(pr, r, toInt(pr.xFx), toInt(pr.yFx));
            continue;
        }
        pr.lifeMs -= PROJ_DT;
        if (pr.lifeMs <= 0) {
            if (pr.visualOnly) {
                if (pr.isBomb) triggerStarBomb(toInt(pr.xFx), toInt(pr.yFx), false, true);
            }
            else if (pr.isBomb) detonateBombAt(r, toInt(pr.xFx), toInt(pr.yFx));
            else if (!pr.fromPlayer && (pr.sporeBurst || pr.slimeSplatter)) enemyProjExpire(pr);
            else if (pr.bubbled) spawnBurst(toInt(pr.xFx), toInt(pr.yFx), 0x6ef3ff, 4);
            else if (pr.healAmount) spawnPersistentFloorItem("syringe", toInt(pr.xFx), toInt(pr.yFx), 1); // missed: keep it
            pr.active = false;
            continue;
        }
        if (pr.visualOnly) {
            netUpdateVisualProjectile(pr, r);
            continue;
        }
        if (pr.netSynced) {
            netUpdateSyncedProjectile(pr);
            continue;
        }
        if (!pr.fromPlayer) { updateEnemyProjectile(pr, r); continue; }

        updatePlayerProjectile(pr, r);
    }

    // Update enemies & check room clear (regular enemy AI lives in game_enemies.inc)
    int aliveCount = 0;
    if (netActive() && !netIsRoomAuthority()) {
        bossFrameUpdate(r, PROJ_DT); // the Nyarlathotep summon plays here too
        aliveCount = netUpdateFollowerEnemies(r, PROJ_DT);
    } else {
        if (r.isTestRoom) updateTestRoomEnemies(r);
        bossFrameUpdate(r, PROJ_DT);
        aliveCount = updateRoomEnemies(r);
        updateBossSupplyDrops(r, DT_MS);
    }
    netUpdate(DT_MS);

    // Update summoned skeletons (Black Staff)
    {
        int maxSkX = r.widthTiles * TILE_SIZE - 22;
        int maxSkY = r.heightTiles * TILE_SIZE - 22;
        int ppx = toInt(s_player.xFx), ppy = toInt(s_player.yFx);
        for (int sIdx = 0; sIdx < MAX_SKELETONS; sIdx++) {
            auto& sk = s_skeletons[sIdx];
            if (!sk.active) continue;
            if (sk.attackCooldownMs > 0) sk.attackCooldownMs -= DT_MS;
            if (sk.hitFlashMs > 0) sk.hitFlashMs -= DT_MS;

            int sx = toInt(sk.xFx), sy = toInt(sk.yFx);
            int nearestIdx = -1;
            int bestDistSq = 0x7FFFFFFF;
            for (int i = 0; i < r.enemyCount; i++) {
                if (!r.enemies[i].alive) continue;
                int dSq = iDistSq(r.enemies[i].x - sx, r.enemies[i].y - sy);
                if (dSq < bestDistSq) { bestDistSq = dSq; nearestIdx = i; }
            }

            fx32 vxFx = 0, vyFx = 0;
            if (nearestIdx >= 0) {
                auto& ne = r.enemies[nearestIdx];
                int16_t flankAng = (int16_t)(sk.formationIndex * (BRAD_FULL / 4));
                int desX = clampInt(ne.x + toInt(fxCos(flankAng) * 11), 22, maxSkX);
                int desY = clampInt(ne.y + toInt(fxSin(flankAng) * 11), 22, maxSkY);
                int16_t atkAng = fxAtan2(toFx(ne.y - sy), toFx(ne.x - sx));
                sk.flipX = (ne.x < sx);
                if (bestDistSq > 12 * 12 && iDistSq(desX - sx, desY - sy) > 2 * 2) {
                    int16_t moveAng = fxAtan2(toFx(desY - sy), toFx(desX - sx));
                    fx32 spdFx = (FX_ONE * 72) / 60;
                    vxFx = fxMul(fxCos(moveAng), spdFx);
                    vyFx = fxMul(fxSin(moveAng), spdFx);
                }
                int atkRange = ne.isBoss ? 22 : 17;
                if (bestDistSq <= atkRange * atkRange && sk.attackCooldownMs <= 0) {
                    sk.attackCooldownMs = 650;
                    damageEnemy(r, ne, 8, atkAng); // 2.0 dmg + 14px knockback
                    spawnBurst(ne.x, ne.y, 0xc084fc, 3);
                }
            } else {
                int16_t orbitAng = (int16_t)(sk.formationIndex * (BRAD_FULL / 4));
                int desX = clampInt(ppx + toInt(fxCos(orbitAng) * 18), 22, maxSkX);
                int desY = clampInt(ppy + toInt(fxSin(orbitAng) * 18), 22, maxSkY);
                int dSq = iDistSq(desX - sx, desY - sy);
                if (dSq > 6 * 6) {
                    int16_t moveAng = fxAtan2(toFx(desY - sy), toFx(desX - sx));
                    sk.flipX = (desX < sx);
                    int dist = iSqrt32(dSq);
                    int spd = 38 + (dist * 14) / 10;
                    if (spd > 86) spd = 86;
                    fx32 spdFx = (FX_ONE * spd) / 60;
                    vxFx = fxMul(fxCos(moveAng), spdFx);
                    vyFx = fxMul(fxSin(moveAng), spdFx);
                }
            }

            // Separation force so skeletons don't overlap
            for (int oIdx = 0; oIdx < MAX_SKELETONS; oIdx++) {
                if (oIdx == sIdx || !s_skeletons[oIdx].active) continue;
                int dx = sx - toInt(s_skeletons[oIdx].xFx);
                int dy = sy - toInt(s_skeletons[oIdx].yFx);
                int dSq = dx * dx + dy * dy;
                if (dSq < 14 * 14) {
                    int d = iSqrt32(dSq);
                    int16_t pushAng = (d > 0) ? fxAtan2(toFx(dy), toFx(dx)) : (int16_t)(sk.formationIndex * (BRAD_FULL / 4));
                    fx32 pushSpd = (FX_ONE * (((14 - d) * 58) / 14)) / 60;
                    vxFx += fxMul(fxCos(pushAng), pushSpd);
                    vyFx += fxMul(fxSin(pushAng), pushSpd);
                }
            }

            fx32 nxFx = sk.xFx + vxFx;
            fx32 nyFx = sk.yFx + vyFx;
            if (!isTileSolid(r, toInt(nxFx) / TILE_SIZE, toInt(sk.yFx) / TILE_SIZE)) sk.xFx = nxFx;
            if (!isTileSolid(r, toInt(sk.xFx) / TILE_SIZE, toInt(nyFx) / TILE_SIZE)) sk.yFx = nyFx;
        }
    }

    if (aliveCount == 0 && r.type != RoomType::puzzle && (!r.cleared || r.doorsLocked) && r.enemyCount > 0) {
        if (r.type != RoomType::boss) onRoomCleared(); // boss rooms are resolved by bossOnDeath
    }

    // Update particles
    updateParticles(DT_MS);

    // Update interaction prompt (Phaser getPromptForActor)
    worldBuildPrompt(s_prompt, sizeof(s_prompt));
}

static void fillBossHud(GameHud::View& v);
// Boss HP bar data (pushUIUpdate: first active boss entity)
static void fillBossHud(GameHud::View& v) {
    const RoomData& rm = curRoom();
    for (int i = 0; i < rm.enemyCount; i++) {
        const EnemySpawn& e = rm.enemies[i];
        if (!e.alive || !e.isBoss || e.hp <= 0) continue;
        const Data::BossDef* bd = Data::findBoss(e.defId);
        if (!bd) continue;
        v.bossActive = true;
        v.bossName = bd->name;
        v.bossHp = e.hp;
        v.bossMaxHp = e.maxHp > 0 ? e.maxHp : 1;
        v.bossAccent15 = bd->accent15;
        return;
    }
}

// Pocket Watch vignette: the DS has no per-pixel alpha or lines, so it is approximated with 50%-blended discs (OBJ blend over the BGs):
// a blue frame on the screen edges, a smaller light-cyan rim on top of it, and (when enough OAM is free) a ring of 12 hour-mark dots that
// turns counter-clockwise plus a sweeping hand of dots (one turn per 3 s). All of it scales with the fade (in ~0.25 s, out ~0.5 s) and
// sits at depth 6000+, under the actors and the HUD sprites/text. The spin and hand use frame time, not the Pocket Watch's slowed clock.
static void drawTimeWarpVignette() {
    const int dt = frameDtMs();
    if (s_timeWarpMs > 0) s_warpVig = std::min(256, s_warpVig + dt * 256 / 250);
    else s_warpVig = std::max(0, s_warpVig - dt * 256 / 500);
    if (s_warpVig < 12) return;
    const int sc = (512 * s_warpVig) >> 8;
    for (int x = 0; x <= 256; x += 43) {
        Gfx::g_renderer.drawTopFloorDisc(x, 0, sc, sc, 0x286eff, true, 6000);
        Gfx::g_renderer.drawTopFloorDisc(x, 192, sc, sc, 0x286eff, true, 6000);
    }
    for (int y = 48; y < 192; y += 48) {
        Gfx::g_renderer.drawTopFloorDisc(0, y, sc, sc, 0x286eff, true, 6000);
        Gfx::g_renderer.drawTopFloorDisc(256, y, sc, sc, 0x286eff, true, 6000);
    }
    if (Gfx::g_renderer.oamFree() < 44) return;
    const int rim = sc / 2;
    for (int x = 0; x <= 256; x += 64) {
        Gfx::g_renderer.drawTopFloorDisc(x, 0, rim, rim, 0x78c8ff, true, 6001);
        Gfx::g_renderer.drawTopFloorDisc(x, 192, rim, rim, 0x78c8ff, true, 6001);
    }
    for (int y = 64; y < 192; y += 64) {
        Gfx::g_renderer.drawTopFloorDisc(0, y, rim, rim, 0x78c8ff, true, 6001);
        Gfx::g_renderer.drawTopFloorDisc(256, y, rim, rim, 0x78c8ff, true, 6001);
    }
    if (Gfx::g_renderer.oamFree() < 20) return;
    const int R = 93, cx = 128, cy = 96;
    const int dot = (96 * s_warpVig) >> 8;
    const uint32_t tms = s_frame * 50u / 3u;
    const int spin = -(int)((tms * 12u / 100u) % 6283u) * 32768 / 6283; // -t * 0.12 rad
    for (int i = 0; i < 12; i++) {
        const int16_t a = (int16_t)(i * (BRAD_FULL / 12) + spin);
        Gfx::g_renderer.drawTopFloorDisc(cx + toInt(fxCos(a) * R), cy + toInt(fxSin(a) * R), dot, dot, 0xd6ecff, true, 6002);
    }
    const int16_t hand = (int16_t)((int)(tms % 3000u) * BRAD_FULL / 3000 - BRAD_FULL / 4);
    for (int r = R - 22; r <= R - 2; r += 5) {
        Gfx::g_renderer.drawTopFloorDisc(cx + toInt(fxCos(hand) * r), cy + toInt(fxSin(hand) * r), dot, dot, 0x9bd0ff, true, 6002);
    }
}

void gameSceneRender() {
    // Heavy online-mode optimization: render at 30 Hz (every 2nd frame) so the 67 MHz ARM9 gives
    // more CPU time to Wiistero's TLS/DTLS/ICE/SCTP cothreads. Singleplayer renders every frame.
    if (netActive() && (s_frame & 1u)) return;
    RoomData& r = curRoom();
    int roomW = r.widthTiles * TILE_SIZE;
    int roomH = r.heightTiles * TILE_SIZE;
    int px = toInt(s_player.xFx);
    int py = toInt(s_player.yFx);
    int focusX = px, focusY = py;
    netSpectateFocus(focusX, focusY);

    // Rooms that fit on screen are centred; larger rooms follow the player (GameScene: startFollow lerp 0.16,
    // bounds padded 64px horizontally / 18px vertically beyond the room)
    auto camAxis = [](int roomPx, int viewPx, int pad, int playerPx, int& stateQ8, bool snap) {
        if (roomPx <= viewPx) { stateQ8 = (-(viewPx - roomPx) / 2) * 256; return; }
        int target = clampInt(playerPx - viewPx / 2, -pad, roomPx + pad - viewPx) * 256;
        if (snap) stateQ8 = target;
        else stateQ8 += ((target - stateQ8) * 41) >> 8;
    };
    const int roomKey = (s_player.gy << 8) | s_player.gx | (s_floor.levelIndex << 16);
    const bool camSnap = (roomKey != s_camRoomKey);
    s_camRoomKey = roomKey;
    camAxis(roomW, 256, 64, focusX, s_camXQ8, camSnap);
    camAxis(roomH, 192, 18, focusY, s_camYQ8, camSnap);
    int camX = s_camXQ8 >> 8;
    int camY = s_camYQ8 >> 8;
    if (s_shakeMs > 0 && s_shakeMag > 0) {
        uint32_t h = (uint32_t)s_frame * 2654435761u;
        int range = s_shakeMag * 2 + 1;
        camX += (int)(h % (uint32_t)range) - s_shakeMag;
        camY += (int)((h >> 16) % (uint32_t)range) - s_shakeMag;
    }
    Gfx::g_renderer.setCameraScroll(camX, camY);

    Gfx::g_renderer.beginFrame();
    worldRenderStartPlatform(camX, camY);

    GameHud::View hudView = makeHudView();
    fillBossHud(hudView);
    GameHud::drawTopSprites(hudView);
    GameHud::drawSubIcons(hudView);

    // Phaser only tints the player for burning (slight orange), wind slow (0x7dd3fc) and Sluggish (0x55ff88); the Giant scale is applied by the renderer
    uint32_t pTint = 0;
    if (hasStatus(s_player, StatusId::acid_burning)) {
        pTint = 0xc3f58a;
    } else if (hasStatus(s_player, StatusId::burning)) {
        pTint = 0xffbe85;
    } else if (s_playerWindSlowMs > 0) {
        pTint = 0x7dd3fc;
    } else if (hasStatus(s_player, StatusId::sluggish)) {
        pTint = 0x55ff88;
    }
    Gfx::g_renderer.setPlayerTintRgb(pTint);
    bool isGiant = hasStatus(s_player, StatusId::giant);

    // Top Screen OAM: Remote co-op players + Local Player + Aim Reticle + Melee Slash Arc
    netDrawRemotePlayers(camX, camY);
    Gfx::g_renderer.setPlayerTintRgb(pTint);
    int sx = px - camX;
    int sy = py - camY;
    if (!(netActive() && s_spectating)) { // spectating another room: the body isn't in this one
        Gfx::g_renderer.drawTopPlayer(sx, sy, s_player.downed ? 5 : s_player.animFrame, s_player.flipX, (s_playerHitFlashMs > 0), isGiant);
        if (!s_player.downed) {
            int rx = sx + toInt(fxCos(s_player.aimAngle) * 18);
            int ry = sy + toInt(fxSin(s_player.aimAngle) * 18);
            Gfx::g_renderer.drawTopReticle(rx, ry);
        }
        if (hasStatus(s_player, StatusId::starward)) Gfx::g_renderer.drawTopWardRing(sx, sy);
    }
    if (s_chaosDiceMs > 0) {
        int elapsed = 420 - s_chaosDiceMs;
        int u = (elapsed * 256) / 420;
        int inv = 256 - u;
        int ease = 256 - (inv * inv) / 256; // Quad.Out
        int dy = 12 + (12 * ease) / 256;
        int16_t rot = (int16_t)((elapsed * BRAD_FULL) / 420);
        Gfx::g_renderer.drawTopItem(s_chaosDiceX - camX, s_chaosDiceY - dy - camY, Assets::findItemIcon("item_chaos_dice"), rot, true);
    }
    if (s_chaosRingMs > 0 && s_chaosRingMaxMs > 0) {
        int elapsed = s_chaosRingMaxMs - s_chaosRingMs;
        int u = (elapsed * 256) / s_chaosRingMaxMs;
        int inv = 256 - u;
        int ease = 256 - (inv * inv) / 256;
        int rad = s_chaosRingStartR + ((s_chaosRingEndR - s_chaosRingStartR) * ease) / 256;
        int rx0 = s_chaosRingX - camX, ry0 = s_chaosRingY - camY;
        for (int k = 0; k < 8; k++) {
            int16_t a = (int16_t)((k * BRAD_FULL) / 8 + s_frame * 256);
            Gfx::g_renderer.drawTopProj(rx0 + toInt(fxCos(a) * rad), ry0 + toInt(fxSin(a) * rad), (k & 1) ? 1 : 0);
        }
    }

    if (s_boltMs > 0) {
        int dx = s_boltX2 - s_boltX1;
        int dy = s_boltY2 - s_boltY1;
        int16_t boltAng = fxAtan2(toFx(dy), toFx(dx));
        int16_t perpAng = (int16_t)(boltAng + (BRAD_FULL / 4));
        fx32 nx = fxCos(perpAng), ny = fxSin(perpAng);
        int ptsX[6], ptsY[6];
        ptsX[0] = s_boltX1; ptsY[0] = s_boltY1;
        ptsX[5] = s_boltX2; ptsY[5] = s_boltY2;
        for (int i = 1; i < 5; i++) {
            uint32_t h = s_boltSeed ^ (uint32_t)(i * 2654435761u);
            int jitter = (int)(h % 11u) - 5; // [-5, +5] px perpendicular jitter
            ptsX[i] = s_boltX1 + (dx * i) / 5 + toInt(nx * jitter);
            ptsY[i] = s_boltY1 + (dy * i) / 5 + toInt(ny * jitter);
        }
        int sparkSpr = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);
        int shardSpr = (int)(Assets::findProjSprite("proj_shard") - Assets::PROJ_BASE);
        for (int seg = 0; seg < 5; seg++) {
            int sx0 = ptsX[seg], sy0 = ptsY[seg];
            int sx1 = ptsX[seg + 1], sy1 = ptsY[seg + 1];
            int16_t segAng = fxAtan2(toFx(sy1 - sy0), toFx(sx1 - sx0));
            for (int sub = 0; sub < 3; sub++) {
                int bx = sx0 + ((sx1 - sx0) * (sub * 2 + 1)) / 6;
                int by = sy0 + ((sy1 - sy0) * (sub * 2 + 1)) / 6;
                Gfx::g_renderer.drawTopProj(bx - camX, by - camY, (sub & 1) ? shardSpr : sparkSpr, segAng, true);
            }
        }
    }

    if (s_grappleLineMs > 0) {
        int dx = s_grappleX2 - s_grappleX1;
        int dy = s_grappleY2 - s_grappleY1;
        int dist = iSqrt32(dx * dx + dy * dy);
        int16_t gAng = fxAtan2(toFx(dy), toFx(dx));
        int sparkSpr = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);
        int shardSpr = (int)(Assets::findProjSprite("proj_shard") - Assets::PROJ_BASE);
        int steps = dist / 10;
        if (steps < 1) steps = 1;
        for (int s = 1; s <= steps; s++) {
            int gx = s_grappleX1 + (dx * s) / steps - camX;
            int gy = s_grappleY1 + (dy * s) / steps - camY;
            Gfx::g_renderer.drawTopProj(gx, gy, (s == steps) ? shardSpr : sparkSpr, gAng, s == steps);
        }
    }

    if (s_beamActive) wDrawLaser(px - camX, py - camY, s_beamEndX - camX, s_beamEndY - camY);

    renderWeaponFx(camX, camY, px, py);

    if (s_echoWaveTimerMs > 0) wDrawEchoWaves(s_echoOriginX - camX, s_echoOriginY - camY, s_echoAngle, 660 - s_echoWaveTimerMs);

    if (s_lanceMs > 0) {
        // Umbral Lance: the rotated lance icon with a violet glow and speed streaks behind it
        const fx32 lc = fxCos(s_lanceAngle), ls = fxSin(s_lanceAngle);
        const int sparkSpr = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);
        for (int d = -8; d >= -24; d -= 8) {
            Gfx::g_renderer.drawTopProj(sx + toInt(lc * d), sy + toInt(ls * d), sparkSpr, s_lanceAngle, true);
        }
        Gfx::g_renderer.drawTopGlow(sx + toInt(lc * 30), sy + toInt(ls * 30), 256, 0x8b5cf6);
        Gfx::g_renderer.drawTopItem(sx + toInt(lc * 24), sy + toInt(ls * 24), Assets::findItemIcon("item_umbral_lance"), (int16_t)(s_lanceAngle + 4096), true, 512);
    }

    if (s_slashTimerMs > 0) {
        SlashFx lf;
        lf.timerMs = s_slashTimerMs; lf.angle = s_slashAngle; lf.range = s_slashRange; lf.is360 = s_slash360; lf.whip = s_slashWhip;
        lf.thrust = s_slashThrust; lf.axe = s_slashAxeSlam; lf.icon = s_slashWeaponIcon; lf.color = s_slashColor24; lf.thrustSpr = s_thrustSpr;
        renderSlashFx(lf, sx, sy);
    }
    netRenderRemoteSlashes(camX, camY);

    // Tiny Comet Damaging Trail Nodes (drawn beneath entities)
    int cometStarSpr = (int)(Assets::findProjSprite("particle_star") - Assets::PROJ_BASE);
    for (const auto& cn : s_cometNodes) {
        if (!cn.active) continue;
        if (cn.lifeMs < 400 && (s_frame & 2)) continue;
        Gfx::g_renderer.drawTopProj(cn.x - camX, cn.y - camY, cometStarSpr);
    }

    // Cloudbreaker Growing Tremor Circles (drawn beneath entities)
    for (const auto& cb : s_cbSteps) wDrawTremorStep(cb, camX, camY);
    netRenderRemoteFx(camX, camY);

    // Falling Meteors & Impact Blazes (Meteor Whistle: Phaser-exact rocky meteor + diagonal trail + shadow/warning ring + 52px ground blaze)
    for (const auto& m : s_meteors) {
        if (!m.active) continue;
        int sx = m.mx - camX, sy = m.my - camY;
        if (m.fallMs > 0) {
            int t = 260 - m.fallMs;
            int u = (t * 256) / 260;
            int quad = (u * u) / 256; // Quad.In
            int curX = (m.mx - 44) + (44 * quad) / 256 - camX;
            int curY = (m.my - 115) + (115 * quad) / 256 - camY;
            Gfx::g_renderer.drawTopMeteorTrail(curX, curY);
            Gfx::g_renderer.drawTopMeteor(curX, curY);
            int ringScale = 77 + (230 * quad) / 256; // 0.30x -> 1.20x (36px warning ring + shadow)
            Gfx::g_renderer.drawTopMeteorRing(sx, sy, ringScale);
        } else if (m.blazeMs > 0) {
            int scale256 = 443; // ~52px diameter (1.73x of 30px)
            if (m.blazeMs < 220) {
                int u = ((220 - m.blazeMs) * 256) / 220;
                int inv = 256 - u;
                int ease = 256 - (inv * inv) / 256; // Quad.Out
                scale256 = 443 - (67 * ease) / 256; // 1.0x -> 0.85x
            }
            Gfx::g_renderer.drawTopMeteorBlaze(sx, sy, scale256);
        }
    }

    // Armed Decoy Plushes
    int decoyIcon = Assets::findItemIcon("item_decoy_plush");
    for (int di = 0; di < MAX_DECOYS; di++) {
        const auto& d = s_decoys[di];
        if (!d.active) continue;
        // Phaser: scale 1 -> 1.25 yoyo, 250ms each way
        int ph = s_decoyAgeMs[di] % 500;
        int tri = ph < 250 ? ph : 500 - ph;
        int scale256 = 256 + (64 * tri) / 250;
        Gfx::g_renderer.drawTopItem(d.x - camX, d.y - camY, decoyIcon, 0, true, scale256);
    }
    renderItemEffects(camX, camY);

    // Summoned Skeletons (Black Staff)
    int skBase = Assets::findEnemySprite("ally_skeleton");
    for (const auto& sk : s_skeletons) {
        if (!sk.active) continue;
        int skx = toInt(sk.xFx) - camX, sky = toInt(sk.yFx) - camY;
        if (skx < -16 || skx > 272 || sky < -16 || sky > 208) continue;
        Gfx::g_renderer.drawTopEnemy(skx, sky, skBase, (s_frame >> 4) & 1, sk.flipX, sk.hitFlashMs > 0);
    }

    // Enemies / Bosses
    for (int i = 0; i < r.enemyCount; i++) {
        const auto& e = r.enemies[i];
        if (!e.alive) continue;
        int ex = e.x - camX, ey = e.y - camY;
        if (ex < -32 || ex > 288 || ey < -32 || ey > 224) continue;
        if (e.frozenMs > 0) {
            Gfx::g_renderer.drawTopIceCube(ex, ey, e.isBoss, e.iceHits >= 1);
        } else if (e.bubbledMs > 0) {
            Gfx::g_renderer.drawTopBubble(ex, ey, e.isBoss ? 512 : 352); // Phaser bubble radius 11 (boss 16)
        }
        if (e.isBoss) {
            bossDrawEntity(r, e, ex, ey);
        } else {
            const auto* edef = Data::findEnemy(e.defId);
            const char* sk = edef ? edef->spriteKey : e.defId;
            drawEnemyEntity(e, edef, ex, ey, Assets::findEnemySprite(sk));
        }
    }

    bossDrawEffects(r, camX, camY);

    // Projectiles & Particles (drawn before floor hazards/spikes so lower OAM index keeps them in foreground)
    int sparkProjIdx = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);
    for (const auto& pr : s_projs) {
        if (!pr.active) continue;
        int rx0 = toInt(pr.xFx) - camX, ry0 = toInt(pr.yFx) - camY;
        if (pr.bubbled) {
            Gfx::g_renderer.drawTopBubble(rx0, ry0, 224); // ~14px transparent bubble around trapped bullet
        }
        if (pr.tint24 != 0 || pr.scale256 != 256) {
            drawEnemyProj(pr, rx0, ry0);
            continue;
        }
        if (pr.isBomb) {
            Gfx::g_renderer.drawTopItem(rx0, ry0, Assets::findItemIcon("item_star_bomb"), pr.angle, true, 269); // Phaser scale 1.05
            continue;
        }
        Gfx::g_renderer.drawTopProj(rx0, ry0, pr.projSpriteIdx, pr.angle, !pr.isMusicNote && pr.projSpriteIdx != sparkProjIdx, pr.pal, pr.smallScale);
    }
    int pi = 0;
    for (const auto& pt : s_parts) {
        pi++;
        if (!pt.active || !particleVisible(pt.lifeMs, pt.lifeMaxMs, pi)) continue;
        Gfx::g_renderer.drawTopParticle(toInt(pt.xFx) - camX, toInt(pt.yFx) - camY, pt.star, pt.color, pt.shrink && pt.lifeMs < pt.lifeMaxMs / 2);
    }

    if (s_voidRiftMs > 0) {
        int elapsed = 430 - s_voidRiftMs;
        int baseScale = (s_voidRiftRadius >= 20) ? 680 : 480; // ~2.65x for boss, ~1.88x for normal
        int scale256 = baseScale;
        if (elapsed < 110) {
            scale256 = 64 + ((baseScale - 64) * elapsed) / 110;
        } else if (elapsed > 270) {
            scale256 = (baseScale * (430 - elapsed)) / 160;
            if (scale256 < 64) scale256 = 64;
        } else {
            // Subtle inner pulse
            scale256 = baseScale - ((elapsed & 64) ? 40 : 0);
        }
        Gfx::g_renderer.drawTopBlackhole(s_voidRiftX - camX, s_voidRiftY - camY, scale256);
    }

    // Floor Slime Splatters (organic green puddle matching Phaser spawnSlimeSplatter)
    for (const auto& s : s_slimeSplatters) {
        if (!s.active) continue;
        if (s.lifeMs < 1000 && (s_frame & 2)) continue;
        int sx0 = s.x - camX, sy0 = s.y - camY;
        if (sx0 < -24 || sx0 > 280 || sy0 < -24 || sy0 > 216) continue;
        Gfx::g_renderer.drawTopSlimePuddle(sx0, sy0, s.fromEnemy);
    }

    for (int i = 0; i < r.healingPillarCount; i++) {
        // Level 7 boss-room marble pillars (Phaser drawPillarVisual): 32x32, intact until their revive is used
        int hx = r.healingPillars[i].tx * TILE_SIZE + 16 - camX;
        int hy = r.healingPillars[i].ty * TILE_SIZE + 16 - camY;
        if (hx >= -32 && hx <= 288 && hy >= -32 && hy <= 224) {
            Gfx::g_renderer.drawTopEnv(hx, hy, Assets::findEnvSprite(r.healingPillars[i].used ? "prop_pillar_broken" : "prop_pillar"));
        }
    }

    // Crates sit in front of the Wandering Eye trail, which in turn sits in front of loot, NPCs and floor hazards (lower OAM index = in front)
    {
        int crateIdx = Assets::findEnvSprite("obj_crate");
        forEachRoomCrate(r, [&](int i, int tx, int ty) {
            if ((r.brokenCratesMask & (1u << i)) == 0) {
                Gfx::g_renderer.drawTopEnv(tx * TILE_SIZE + 8 - camX, ty * TILE_SIZE + 8 - camY, crateIdx);
            }
            return false;
        });
    }
    worldRenderEyeTrail(camX, camY);

    // Loot & Chests (cull off-screen items so Test Room's 68 items fit easily in OAM)
    static int s_heartIcon = -1, s_shardIcon = -1, s_chestOpenSpr = -1, s_chestClosedSpr = -1;
    if (s_heartIcon < 0) {
        s_heartIcon = Assets::findItemIcon("item_heart");
        s_shardIcon = Assets::findItemIcon("item_shard");
        s_chestOpenSpr = Assets::findEnvSprite("obj_chest_open");
        s_chestClosedSpr = Assets::findEnvSprite("obj_chest_closed");
    }
    for (int i = 0; i < r.lootCount; i++) {
        auto& l = r.loot[i];
        int lx = l.x - camX, ly = l.y - camY;
        if (lx < -16 || lx > 272 || ly < -16 || ly > 208) continue;
        if (l.kind == LootKind::chest) {
            Gfx::g_renderer.drawTopEnv(lx, ly, l.collected ? s_chestOpenSpr : s_chestClosedSpr);
            continue;
        }
        if (l.collected) continue;
        if (l.kind == LootKind::heart) {
            Gfx::g_renderer.drawTopItem(lx, ly, s_heartIcon);
        } else if (l.kind == LootKind::item && l.itemId) {
            if (l.iconIdx < 0) {
                InventoryItem tmp = createItemInstance(l.itemId);
                l.iconIdx = (int16_t)Assets::findItemIcon(tmp.iconKey ? tmp.iconKey : "item_shard");
            }
            Gfx::g_renderer.drawTopItem(lx, ly, l.iconIdx);
        } else {
            Gfx::g_renderer.drawTopItem(lx, ly, s_shardIcon);
        }
    }

    // Room NPCs / Shrines / Altars / Exit Portal (game_world.inc)
    worldRenderNpcs(camX, camY);

    // Tutorial crates are drawn with the generic room crate pass below (lava moat / spikes by worldRenderHazardsAndSpikes)
    worldRenderHazardsAndSpikes(camX, camY);
    // Props (lanterns/mushrooms) appear in every regular room; Level 7 has no mushrooms. Skipped online to save CPU and OAM slots.
    if (!netActive() && roomHasProps(r)) {
        const auto& tpl = roomTemplate(r);
        int lanternSpr = Assets::findEnvSprite("prop_lantern");
        int mushSpr = Assets::findEnvSprite("prop_mushroom");
        for (int i = 0; i < tpl.propCount; i++) {
            const auto& pr = tpl.props[i];
            if (s_floor.levelIndex == 6 && !pr.isLantern) continue;
            if (!pr.isLantern && s_floor.levelIndex >= 1 && s_floor.levelIndex <= 5) {
                Gfx::g_renderer.drawTopDeco(pr.tx * TILE_SIZE + 8 - camX, pr.ty * TILE_SIZE + 8 - camY, s_floor.levelIndex);
            } else {
                Gfx::g_renderer.drawTopEnv(pr.tx * TILE_SIZE + 8 - camX, pr.ty * TILE_SIZE + 8 - camY, pr.isLantern ? lanternSpr : mushSpr);
            }
        }
    }
    // Room Puzzle Sprites (game_world.inc)
    worldRenderPuzzle(camX, camY);

    // Weather streaks are drawn last so they are the first sprites dropped when the 128-entry OAM fills up
    {
        bool isAcid = isRoomAcidRainActive(s_player.gx, s_player.gy);
        for (const auto& d : s_rainDrops) {
            if (!d.active) continue;
            Gfx::g_renderer.drawTopWeather(toInt(d.xFx) - camX, toInt(d.yFx) - camY, isAcid ? 1 : 0);
        }
        for (const auto& ws : s_windStreaks) {
            if (!ws.active) continue;
            Gfx::g_renderer.drawTopWeather(toInt(ws.xFx) - camX, ws.y - camY, 2);
        }
    }

    // Must be submitted before endFrame(): sprites added afterwards are never sorted/uploaded and never hidden again
    drawTimeWarpVignette();
    Gfx::g_renderer.endFrame();

    // Top Screen Text HUD
    Gfx::clearText(false);
    GameHud::drawTopText(hudView);
    netDrawSpectateBanner();

    // Puzzle plate numbers, tutorial / test-room labels (game_world.inc)
    {
        // Labels are static per room/camera, so compose them once and replay the tiles afterwards
        const RoomData& tr = curRoom();
        uint32_t key = 2166136261u;
        auto mix = [&](uint32_t v) { key = (key ^ v) * 16777619u; };
        mix(s_floor.seed); mix((uint32_t)s_floor.levelIndex); mix((uint32_t)(tr.gx + 8 * tr.gy));
        mix((uint32_t)(camX + 4096)); mix((uint32_t)(camY + 4096));
        mix((s_isTutorial ? 1u : 0u) | (tr.isTestRoom ? 2u : 0u) | (s_tutorialReturnToMenu ? 4u : 0u));
        if (!Gfx::beginTextCache(key | 1u)) {
            worldRenderText(camX, camY);
            Gfx::endTextCache();
        }
    }
}
