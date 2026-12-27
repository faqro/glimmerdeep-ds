#pragma once
#include <cstdint>
#include "../data/biomes.hpp"
#include "../data/weapons.hpp"
#include "../data/items.hpp"
#include "../data/enemies.hpp"

namespace Game {

inline constexpr int TILE_SIZE = 16;
inline constexpr int GRID_SIZE = 6;
inline constexpr int MAX_INV_SLOTS = 3;
inline constexpr int MAX_ROOM_ENEMIES = 12;
inline constexpr int MAX_ROOM_LOOT = 128;
inline constexpr int MAX_PROJECTILES = 64;
inline constexpr int MAX_PARTICLES = 24;
inline constexpr int ROOM_ENTRY_GRACE_MS = 500; // damage immunity (spikes and lava included) on every room entry
inline constexpr int ENEMY_SPAWN_IN_MS = 500;   // inert grow-in/flicker of the enemies of a room's first visit
inline constexpr int BOSS_SPAWN_IN_MS = 1600;   // floor 1-6 bosses play their own longer entrance instead (never Nyarlathotep)

enum class RoomType : uint8_t {
    start = 0,
    combat,
    hazard,
    treasure,
    puzzle,
    merchant,
    healing,
    event,
    elite,
    boss,
    secret,
    maze,
    anvil
};

enum class PuzzleKind : uint8_t {
    plates = 0,
    mirror_beam,
    block_push,
    lights_out,
    memory_simon
};

enum class EventKind : uint8_t {
    fairy_circle = 0,
    wishing_well,
    cursed_altar,
    lore_stone
};

enum class ItemCategory : uint8_t {
    none = 0,
    weapon,
    consumable,
    artifact
};

struct InventoryItem {
    ItemCategory category = ItemCategory::none;
    const char* id = nullptr;
    const char* name = nullptr;
    const char* description = nullptr;
    const char* iconKey = nullptr;
    Data::Rarity rarity = Data::Rarity::common;
    int16_t uses = 0;
    int16_t maxUses = 0;

    bool empty() const { return category == ItemCategory::none || id == nullptr; }
    void clear() { category = ItemCategory::none; id = nullptr; uses = 0; maxUses = 0; }
};

struct ActiveStatus {
    Data::StatusEffectId id = Data::StatusEffectId::moonblessed;
    int32_t remainingMs = 0;
    bool isPositive = true;
};

struct EnemySpawn {
    const char* defId = nullptr;
    int16_t x = 0;
    int16_t y = 0;
    int32_t xFx = 0;
    int32_t yFx = 0;
    int16_t hp = 0;
    int16_t maxHp = 0;
    bool alive = false;
    bool isElite = false;
    bool isBoss = false;
    int16_t aiTimerMs = 0;
    int16_t attackTimerMs = 0;
    int16_t dashTimerMs = 0;
    int16_t vx = 0;
    int16_t vy = 0;
    int16_t hitFlashMs = 0;
    int16_t spawnInMs = 0; // > 0: first-visit spawn-in, the enemy is inert and cannot be damaged
    int16_t slowMs = 0;
    int16_t windSlowMs = 0;
    int16_t poisonMs = 0;
    int16_t poisonTickMs = 0;
    int16_t burnMs = 0;
    int16_t burnTickMs = 0;
    int16_t bubbledMs = 0;
    int16_t timeFrozenMs = 0; // Chrono Hourglass: frozen in place, no bubble, damage does not release it
    int32_t bubbleDriftVxFx = 0;
    int32_t bubbleDriftVyFx = 0;
    int16_t frozenMs = 0;
    uint8_t iceHits = 0;
    bool flipX = false;
    // Regular-enemy AI runtime state (enemy_ai: mirrors Phaser ActiveEnemy; aiCdMs counts down)
    int16_t aiCdMs = 0;
    int16_t windupMs = 0;
    int16_t dashingMs = 0;
    int16_t telegraphMs = 0;
    int16_t repositionMs = 0;
    int16_t frostSlowMs = 0;
    int16_t slowFxMs = 0;
    int16_t burnFxMs = 0;
    int16_t oozeTrailMs = 0;
    int16_t burstTimerMs = 0;
    int32_t dashVxQ = 0; // Q12 px/s
    int32_t dashVyQ = 0;
    int32_t velXQ = 0;   // Q12 px/s, integrated after all enemies chose their velocity
    int32_t velYQ = 0;
    int8_t repositionDir = 0;
    uint8_t blockedShots = 0;
    uint8_t burstLeft = 0;
    uint8_t attackPhase = 0;
    uint8_t uidCh = '0';
    bool dashRingOnEnd = false;
    bool blockedMove = false;
    // Co-op multiplayer fields (keep compact: 36 * 12 = 432 enemies)
    char uid[16] = {};
    int16_t netHitGuardMs = 0;
    uint32_t netTint = 0;
};

enum class LootKind : uint8_t { shard = 0, item, heart, chest };

struct LootSpawn {
    LootKind kind = LootKind::shard;
    int16_t x = 0;
    int16_t y = 0;
    const char* itemId = nullptr;
    int16_t amount = 1;
    bool collected = false;
    const char* bonusItemId = nullptr; // chest-only extra item dropped beside the main reward
    int16_t uses = 0;                  // item loot: remaining uses (0 = full)
    int16_t iconIdx = -1;              // render cache of the item icon cell (-1 = not resolved yet)
};

struct ShopStockItem {
    const char* itemId = nullptr;
    int16_t price = 0;
    bool sold = false;
};

// Phaser RoomData.puzzle* fields (plates / mirror beam / block push / lights out / memory simon)
struct PuzzleTilePos { int8_t tx = 0, ty = 0; };
struct PuzzlePlate { int8_t tx = 0, ty = 0; uint8_t order = 0; bool activated = false; };
struct PuzzleMirror { int8_t tx = 0, ty = 0; bool slash = true; };
struct PuzzleBlock { int8_t tx = 0, ty = 0, initialTx = 0, initialTy = 0; };
struct PuzzleLight { int8_t tx = 0, ty = 0, gx = 0, gy = 0; bool lit = false; };

struct PuzzleLayout {
    PuzzleTilePos obstacles[32]; // maze rooms always carry 32 wall tiles (puzzle/secret rooms use at most 10)
    uint8_t obstacleCount = 0;
    PuzzlePlate plates[8];
    uint8_t plateCount = 0;
    // beam
    int8_t emitterTx = 0, emitterTy = 0;
    uint8_t emitterDir = 2; // 0 = north, 1 = south, 2 = east, 3 = west
    int8_t targetTx = 0, targetTy = 0;
    PuzzleMirror mirrors[10];
    uint8_t mirrorCount = 0;
    // block push
    PuzzleBlock blocks[3];
    uint8_t blockCount = 0;
    PuzzleTilePos goals[3];
    uint8_t goalCount = 0;
    int8_t resetTx = 0, resetTy = 0;
    // lights out (3x3)
    PuzzleLight lights[9];
    uint8_t lightCount = 0;
    // memory simon
    uint8_t simonSeq[6];
    uint8_t simonLen = 0;
    uint8_t simonProgress = 0;
};

struct HallwayDoor {
    uint8_t tx = 0;
    uint8_t ty = 0;
    uint8_t targetGx = 0;
    uint8_t targetGy = 0;
    bool isBossGate = false;
    uint8_t dir = 0; // 0 = north, 1 = south, 2 = east, 3 = west
    int16_t spawnX = 0; // pixel spawn position inside the target room
    int16_t spawnY = 0;
    int16_t returnX = 0; // pixel position used when coming back through the paired door
    int16_t returnY = 0;
};

struct HealingPillar {
    uint8_t tx = 0;
    uint8_t ty = 0;
    bool used = false;
};

struct RoomData {
    int8_t gx = 0;
    int8_t gy = 0;
    RoomType type = RoomType::combat;
    uint32_t seed = 0;
    uint8_t templateId = 0;
    uint8_t widthTiles = 11;
    uint8_t heightTiles = 11;

    bool connN = false, connS = false, connE = false, connW = false;
    bool secretN = false, secretS = false, secretE = false, secretW = false;
    bool exists = false;
    bool visited = false;
    bool cleared = false;
    bool doorsLocked = false;
    bool secretRevealed = false;
    bool anvilWall = false; // secret doorway leading to the anvil room: sealed by a reinforced block until the floor boss falls
    bool anvilUsed = false;
    bool bossDefeated = false;
    bool engaged = false;   // a teammate has already had these enemies moving, so they don't spawn in again
    bool bossFought = false; // the boss entry holds real health and position: re-entering must not rebuild it
    bool healingUsed = false;
    bool chamberShrine = false; // floor 7 chest chambers also hold a healing shrine (uses healingUsed)
    uint8_t merchantId = 0; // which of the 5 merchants (Mimi, Bram, Odette, Gus, Pip) runs this shop
    bool eventUsed = false;
    bool isTutorial = false;
    bool isTestRoom = false;
    bool tutorialSkipDoor = false;
    bool tutorialExitDoor = false;
    uint8_t tutorialStep = 0;

    EventKind eventKind = EventKind::fairy_circle;
    PuzzleKind puzzleKind = PuzzleKind::plates;
    bool puzzleSolved = false;
    PuzzleLayout puzzle;

    uint16_t brokenCratesMask = 0;
    HallwayDoor hallwayDoors[10];
    uint8_t hallwayDoorCount = 0;
    HealingPillar healingPillars[4];
    uint8_t healingPillarCount = 0;
    EnemySpawn enemies[MAX_ROOM_ENEMIES];
    uint8_t enemyCount = 0;
    LootSpawn loot[MAX_ROOM_LOOT];
    uint8_t lootCount = 0;
    ShopStockItem shopStock[3];
    bool nyarSummonPending = false; // Level 7 boss room: Nyarlathotep appears only once the player steps inward
};

struct FloorData {
    int levelIndex = 0;
    uint32_t seed = 0;
    Data::LevelModifierId modifier = Data::LevelModifierId::none;
    RoomData rooms[GRID_SIZE][GRID_SIZE];
    int8_t startGx = 2;
    int8_t startGy = 2;
    int8_t bossGx = 0;
    int8_t bossGy = 0;
};

struct Projectile {
    bool active = false;
    bool fromPlayer = true;
    int32_t xFx = 0;
    int32_t yFx = 0;
    int32_t vxFx = 0;
    int32_t vyFx = 0;
    int16_t damage = 4; // Q4 (4 = 1.0 dmg)
    int16_t lifeMs = 0;
    int16_t bounces = 0;
    bool boomerang = false;
    bool homing = false;
    bool explosive = false;
    bool isBomb = false;
    bool isBubble = false;
    bool freezes = false;
    bool starShatter = false;
    bool splitSpore = false;
    bool isMusicNote = false;
    bool voidRift = false;
    bool cometBoost = false;
    bool slows = false;
    bool slimeSplatter = false;
    int8_t ignoreEnemyIdx = -1;
    int16_t startX = 0;
    int16_t startY = 0;
    int16_t floatPhase = 0;
    int16_t angle = 0;
    int16_t projSpriteIdx = 0;
    uint8_t pal = 0;
    bool smallScale = false;
    bool bubbled = false;
    int16_t frozenMs = 0; // Chrono Hourglass: enemy projectile hangs in place (still hurts on contact) until this runs out
    // Enemy-projectile extras (Phaser createEnemyProjectile opts); damage stays raw HP units while !fromPlayer
    int8_t shooterIdx = -1;
    bool burns = false;
    bool sporeBurst = false;
    bool rotToVel = false;
    uint8_t inflictFx = 0; // StatusEffectId + 1, 0 = none
    int16_t inflictMs = 0;
    int16_t spinQ = 0;      // Phaser spinSpeed * 1000 (deg/ms)
    int16_t wobbleAmpQ = 0; // amp * 10
    int16_t wobbleFreq16 = 0; // brad/ms * 16
    int32_t wobblePhase16 = 0;
    int16_t accel = 0;      // px/s^2
    int16_t curveQ = 0;     // rad/s * 1000
    int16_t scale256 = 256;
    uint32_t tint24 = 0;
    // Player-weapon projectile extras (hitMask = Phaser hitUids by enemy index)
    uint16_t hitMask = 0;
    bool returning = false;
    bool lunarDisc = false;
    int16_t lunarSliceMs = 0;
    bool shockBlast = false;
    bool arrow = false;
    // Co-op multiplayer fields
    uint32_t netId = 0;
    int32_t netTxFx = 0;
    int32_t netTyFx = 0;
    bool netSynced = false;
    bool visualOnly = false; // a teammate's shot: drawn only, their game applies its damage
    uint32_t netOwner = 0;   // hash of that teammate's peer id
    int8_t healAmount = 0;   // co-op syringe: heals the first teammate it reaches
};

struct Particle {
    bool active = false;
    int32_t xFx = 0;
    int32_t yFx = 0;
    int32_t vxFx = 0;
    int32_t vyFx = 0;
    int16_t lifeMs = 0;
    int16_t lifeMaxMs = 1;
    bool star = false;   // particle_star (5x5) vs particle_spark (3x3)
    bool shrink = false; // drawn at 0.65x (Phaser scales the drop/fire particles down while they fade)
    uint32_t color = 0xffffff;
};

struct PlayerState {
    int8_t gx = 2;
    int8_t gy = 2;
    int32_t xFx = 0;
    int32_t yFx = 0;
    int16_t aimAngle = 0; // 0..32767 brads
    int16_t hp = 16;      // half-hearts (16 = 8 full hearts)
    uint8_t hpQuarter = 0; // 1 = the last half-heart of `hp` is only half full (a quarter heart); only Easy damage can cause it
    int16_t maxHp = 16;
    int16_t shield = 0;
    int16_t stamina = 300; // 100 per pip, max 300..600
    int16_t maxStamina = 300;
    int16_t shards = 0;

    int8_t activeSlot = 0;
    InventoryItem inventory[MAX_INV_SLOTS];
    ActiveStatus statuses[static_cast<int>(Data::StatusEffectId::COUNT)];
    uint8_t statusOrder[static_cast<int>(Data::StatusEffectId::COUNT)] = {}; // active effect ids in the order they were applied (HUD shows the first 4)
    uint8_t statusOrderCount = 0;
    int16_t attackCooldownMs = 0;
    int16_t invulnMs = 0;
    int16_t dodgeMs = 0;
    int32_t dodgeVxFx = 0;
    int32_t dodgeVyFx = 0;
    int16_t animTimerMs = 0;
    uint8_t animFrame = 0;
    bool flipX = false;

    uint32_t kills = 0;
    uint32_t runElapsedMs = 0;
    bool downed = false;
};

} // namespace Game
