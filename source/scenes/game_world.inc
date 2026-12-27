// World systems for GameScene: in-room interactions, shop rules, puzzles, hazards, loot pickup, weather, ambience.
// Textually included by game_scene.cpp (shares its file-local state) right before solvePuzzle/handleInteract.
// Phaser source of truth: GameScene.handleInteract / updateHazardsAndLoot / updatePuzzle* / updateFloorWeather.

#include "../game/puzzles.hpp"
#include "../gfx/merchant_art.hpp"

// colorId: 1 yellow, 3 pink, 7 purple, 8 mint (default), 9 rose
static void worldToast(const char* msg, int colorId = 8) {
    Gfx::TextColor c = Gfx::COL_MINT;
    if (colorId == 1) c = Gfx::COL_YELLOW;
    else if (colorId == 3) c = Gfx::COL_PINK;
    else if (colorId == 7) c = Gfx::COL_PURPLE;
    else if (colorId == 9) c = Gfx::COL_ROSE;
    showToast(msg, c);
}

static bool modIs(Data::LevelModifierId m) { return s_floor.modifier == m; }
static bool isAcidLavaFloor() { return s_floor.levelIndex == 2 || s_floor.levelIndex == 3; }
// Floors 2-6: the start room has a decorative stone platform under the spawn point with a healing shrine standing on it. Floor 7: the same
// at the left end of the spawn hallway (64, 72).
static bool worldHasStartPlatform(const RoomData& r) {
    if (r.type != RoomType::start || r.isTutorial || r.isTestRoom) return false;
    return (s_floor.levelIndex >= 1 && s_floor.levelIndex <= 5) || (s_floor.levelIndex == 6 && r.hallwayDoorCount > 0);
}
static int worldStartPlatformX() { return s_floor.levelIndex == 6 ? 64 : 88; }
static int worldStartPlatformY() { return s_floor.levelIndex == 6 ? 72 : 88; }
// Floor 7 chest chambers: a healing shrine beside the chest (also available while enemies live).
static bool worldChamberShrine(const RoomData& r) { return r.chamberShrine && !r.isTutorial && !r.isTestRoom; }
static int worldChamberShrineY(const RoomData& r) { return r.gy == 0 ? 52 : 124; }

// ---------------------------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------------------------
struct WorldHazard { int16_t x, y; int16_t tickMs; uint8_t rimMask; }; // rimMask: hazard-region edges not shared with another hazard tile (1 top, 2 bottom, 4 left, 8 right)
static constexpr int MAX_WORLD_HAZARDS = 32;
static WorldHazard s_wHazards[MAX_WORLD_HAZARDS];
static int s_wHazardCount = 0;

struct WorldSpike { int16_t x, y; uint8_t state; int16_t standMs, activeMs; bool hit; }; // state 0 idle, 1 armed, 2 extended
static constexpr int MAX_WORLD_SPIKES = 16;
static WorldSpike s_wSpikes[MAX_WORLD_SPIKES];
static int s_wSpikeCount = 0;
static int s_spikePinnedMs = 0;

static int s_plateCooldownMs = 0;
static int s_plateHeld = -1;
static int s_blockPushCooldownMs = 0;
struct BlockAnim { int16_t fromX, fromY; int16_t ms; };
static BlockAnim s_blockAnim[3];
static bool s_simonPlaying = false;
static int s_simonElapsedMs = 0;
static int s_simonRuneLitMs[4];
static int s_testCrateTimerMs[3];
static int s_testHealPadCooldownMs = 0;

static uint32_t s_worldRng = 0x1234567u;
static uint32_t wRand() {
    s_worldRng = s_worldRng * 1664525u + 1013904223u;
    return s_worldRng >> 8;
}
static int wRange(int lo, int hi) { return lo + (int)(wRand() % (uint32_t)(hi - lo + 1)); }
static SeededRandom makeWorldRng() { return SeededRandom((uint32_t)(s_frame * 2654435761u) ^ s_player.runElapsedMs ^ wRand()); }

// Env sprite indices (cached; Assets::find* are string-compare chains)
struct WorldAssets {
    int plate, plateLit, emitter, mirrorSlash, mirrorBackslash, beamTarget, beamTargetLit, pushBlock, blockGoal, blockGoalLit,
        resetRune, spikeIdle, spikeMid, spikeActive, lava[3], acid[3], shrine, altar, anvil, merchant, portal, spark;
    bool ready;
};
static WorldAssets s_wa = {};
static const WorldAssets& wa() {
    if (!s_wa.ready) {
        s_wa.plate = Assets::findEnvSprite("obj_plate");
        s_wa.plateLit = Assets::findEnvSprite("obj_plate_lit");
        s_wa.emitter = Assets::findEnvSprite("obj_emitter");
        s_wa.mirrorSlash = Assets::findEnvSprite("obj_mirror_slash");
        s_wa.mirrorBackslash = Assets::findEnvSprite("obj_mirror_backslash");
        s_wa.beamTarget = Assets::findEnvSprite("obj_beam_target");
        s_wa.beamTargetLit = Assets::findEnvSprite("obj_beam_target_lit");
        s_wa.pushBlock = Assets::findEnvSprite("obj_push_block");
        s_wa.blockGoal = Assets::findEnvSprite("obj_block_goal");
        s_wa.blockGoalLit = Assets::findEnvSprite("obj_block_goal_lit");
        s_wa.resetRune = Assets::findEnvSprite("obj_reset_rune");
        s_wa.spikeIdle = Assets::findEnvSprite("obj_spike_idle");
        s_wa.spikeMid = Assets::findEnvSprite("obj_spike_mid");
        s_wa.spikeActive = Assets::findEnvSprite("obj_spike_active");
        s_wa.lava[0] = Assets::findEnvSprite("tile_lava_0");
        s_wa.lava[1] = Assets::findEnvSprite("tile_lava_1");
        s_wa.lava[2] = Assets::findEnvSprite("tile_lava_2");
        s_wa.acid[0] = Assets::findEnvSprite("tile_acid_0");
        s_wa.acid[1] = Assets::findEnvSprite("tile_acid_1");
        s_wa.acid[2] = Assets::findEnvSprite("tile_acid_2");
        s_wa.shrine = Assets::findEnvSprite("obj_shrine");
        s_wa.altar = Assets::findEnvSprite("obj_altar");
        s_wa.anvil = Assets::findEnvSprite("obj_anvil");
        s_wa.merchant = Assets::findEnvSprite("obj_merchant");
        s_wa.portal = Assets::findEnvSprite("obj_portal");
        s_wa.spark = Assets::findProjSprite("particle_spark");
        s_wa.ready = true;
    }
    return s_wa;
}

// Memory Simon rune tint palettes (renderer slots 12..15) + rune tile positions/colors
static constexpr int8_t kSimonRuneTx[4] = { 5, 7, 5, 3 };
static constexpr int8_t kSimonRuneTy[4] = { 3, 5, 7, 5 };
static constexpr uint8_t kSimonRunePal[4] = { 12, 13, 14, 15 };
static constexpr uint32_t kSimonRuneColor[4] = { 0xff5d8f, 0x66ffd9, 0xffe066, 0xc084fc }; // same colours as the palette rows above

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
static int worldRoomCenterX(const RoomData& r) { return (r.widthTiles * TILE_SIZE) / 2; }
static int worldRoomCenterY(const RoomData& r) { return (r.heightTiles * TILE_SIZE) / 2; }

// RoomData loot insertion (Phaser spawnRoomLoot): position is clamped 24px inside the walls.
static void worldSpawnLoot(LootKind kind, int x, int y, const char* itemId, int amount) {
    RoomData& r = curRoom();
    int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    int cx = clampInt(x, 24, roomW - 24 > 24 ? roomW - 24 : 24);
    int cy = clampInt(y, 24, roomH - 24 > 24 ? roomH - 24 : 24);
    LootSpawn ls;
    ls.kind = kind;
    ls.x = (int16_t)cx;
    ls.y = (int16_t)cy;
    ls.itemId = itemId;
    ls.amount = (int16_t)amount;
    ls.collected = false;
    ls.bonusItemId = nullptr;
    for (int i = 0; i < r.lootCount; i++) {
        if (r.loot[i].collected && r.loot[i].kind != LootKind::chest) { r.loot[i] = ls; netTagLoot(r, i); return; }
    }
    if (r.lootCount < MAX_ROOM_LOOT) {
        r.loot[r.lootCount++] = ls;
        netTagLoot(r, r.lootCount - 1);
    }
}

static void worldSpawnRandomItem(int x, int y) {
    SeededRandom rng = makeWorldRng();
    worldSpawnLoot(LootKind::item, x, y, rollRandomItemId(rng, true), 0);
}

static bool worldNearClosedSecretWall(const RoomData& r, int x, int y) {
    if (r.secretRevealed || r.anvilWall) return false;
    return (r.secretN && y < 44) || (r.secretS && y > 132) || (r.secretW && x < 44) || (r.secretE && x > 132);
}

static void worldHealParticles(int x, int y, uint32_t color, int count) { spawnBurst(x, y, color, count); }

// ---------------------------------------------------------------------------------------------
// Room entry: collect hazards / spike traps and reset transient puzzle state
// ---------------------------------------------------------------------------------------------
static void worldAddHazard(int tx, int ty) {
    if (s_wHazardCount >= MAX_WORLD_HAZARDS) return;
    s_wHazards[s_wHazardCount++] = { (int16_t)(tx * TILE_SIZE + 8), (int16_t)(ty * TILE_SIZE + 8), 0, 0 };
}
// Hazards are static for the whole room visit, so the crust rim masks are resolved once instead of every frame
static void worldComputeHazardRims() {
    auto hasHaz = [&](int x, int y) {
        for (int k = 0; k < s_wHazardCount; k++) if (s_wHazards[k].x == x && s_wHazards[k].y == y) return true;
        return false;
    };
    for (int i = 0; i < s_wHazardCount; i++) {
        int hx = s_wHazards[i].x, hy = s_wHazards[i].y;
        s_wHazards[i].rimMask = (uint8_t)((hasHaz(hx, hy - 16) ? 0 : 1) | (hasHaz(hx, hy + 16) ? 0 : 2) | (hasHaz(hx - 16, hy) ? 0 : 4) | (hasHaz(hx + 16, hy) ? 0 : 8));
    }
}
static void worldAddSpike(int tx, int ty) {
    if (s_wSpikeCount >= MAX_WORLD_SPIKES) return;
    s_wSpikes[s_wSpikeCount++] = { (int16_t)(tx * TILE_SIZE + 8), (int16_t)(ty * TILE_SIZE + 8), 0, 0, 0, false };
}

static void worldOnEnterRoom() {
    RoomData& r = curRoom();
    s_wHazardCount = 0;
    s_wSpikeCount = 0;
    s_spikePinnedMs = 0;
    s_plateCooldownMs = 0;
    s_plateHeld = -1;
    s_blockPushCooldownMs = 0;
    s_simonPlaying = false;
    s_simonElapsedMs = 0;
    for (auto& v : s_simonRuneLitMs) v = 0;
    for (auto& t : s_testCrateTimerMs) t = 0;
    s_testHealPadCooldownMs = 0;
    for (auto& b : s_blockAnim) b = { 0, 0, 0 };
    s_worldRng ^= (uint32_t)(s_frame * 7919u) + 0x9e3779b9u;

    if (r.isTestRoom) {
        static constexpr int8_t kTestLava[8][2] = { {25,11},{26,11},{25,12},{26,12},{25,20},{26,20},{25,21},{26,21} };
        for (const auto& t : kTestLava) worldAddHazard(t[0], t[1]);
        static constexpr int8_t kTestSpikes[4][2] = { {23,16},{29,16},{26,5},{26,27} };
        for (const auto& t : kTestSpikes) worldAddSpike(t[0], t[1]);
    } else if (r.isTutorial) {
        if (r.tutorialStep == 3) {
            for (int ty = 1; ty <= 9; ty++) { worldAddHazard(6, ty); worldAddHazard(7, ty); }
        } else if (r.tutorialStep == 4) {
            worldAddSpike(7, 4);
            worldAddSpike(7, 6);
            worldAddHazard(7, 2);
            worldAddHazard(7, 8);
        }
    } else {
        const auto& tpl = Data::ROOM_TEMPLATES[r.templateId % Data::ROOM_TEMPLATES.size()];
        if (r.type == RoomType::hazard) {
            for (int i = 0; i < tpl.hazardCount; i++) worldAddHazard(tpl.hazards[i].tx, tpl.hazards[i].ty);
        }
        if (r.type == RoomType::hazard || r.type == RoomType::combat) {
            for (int i = 0; i < tpl.spikeCount; i++) worldAddSpike(tpl.spikes[i].tx, tpl.spikes[i].ty);
        }
    }
    worldComputeHazardRims();
}


// ---------------------------------------------------------------------------------------------
// Room cleared / puzzle solved / shop
// ---------------------------------------------------------------------------------------------
static void onRoomCleared() {
    RoomData& r = curRoom();
    r.cleared = true;
    r.doorsLocked = (s_floor.levelIndex == 6 && r.type == RoomType::boss);
    buildRoomTilemap();
    g_audio.playSfx(SfxId::unlock);
    if (s_isTutorial && r.tutorialExitDoor) {
        g_save.settings().tutorialCompleted = true;
        g_save.markDirty();
        worldToast(s_tutorialReturnToMenu ? "Tutorial Complete! Enter East Door for Menu!" : "Tutorial Complete! Enter East Door for Level 1!", 1);
    }
    onRoomClearedArtifacts();
    redrawSubScreen();
}

// Shared by the local solver and a teammate's "puzzle" message. Online only the host spawns the reward, and the DS is never
// the host.
static void markPuzzleSolved(RoomData& r, const char* message) {
    if (r.puzzleSolved) return;
    r.puzzleSolved = true;
    r.cleared = true;
    if (&r == &curRoom()) {
        g_audio.playSfx(SfxId::puzzle_success);
        worldToast(message);
    }
    if (netActive()) return;
    SeededRandom rng = makeWorldRng();
    if (r.type == RoomType::secret) {
        worldSpawnLoot(LootKind::chest, 88, 88, rollSecretChestItemId(rng), 0);
        worldSpawnLoot(LootKind::shard, 64, 88, nullptr, scaleShardAmount(5));
        worldSpawnLoot(LootKind::shard, 112, 88, nullptr, scaleShardAmount(5));
    } else {
        const char* itemId = (s_isTutorial && r.tutorialStep == 6) ? "star_bomb" : rollRandomItemId(rng, true);
        worldSpawnLoot(LootKind::item, 88, 88, itemId, 0);
    }
}

static void solvePuzzle(RoomData& r, const char* message) {
    if (r.puzzleSolved) return;
    netOnPuzzle(r, "solved", 0);
    markPuzzleSolved(r, message);
}

static void worldBuyShopItem(int idx) {
    RoomData& r = curRoom();
    if (idx < 0 || idx >= 3) return;
    ShopStockItem& entry = r.shopStock[idx];
    if (entry.sold || !entry.itemId) return;
    if (s_player.shards < entry.price) {
        worldToast("Not enough shards!", 9);
        return;
    }
    InventoryItem item = createItemInstance(entry.itemId);
    if (item.empty()) return;
    s_player.shards = (int16_t)(s_player.shards - entry.price);
    entry.sold = true;
    netOnShopBuy(r, idx);
    s_runBought = true;
    g_save.discoverItem(entry.itemId);
    SlotAddResult res = addItemToSlots(s_player, item);
    if (res.replaced) {
        spawnPersistentFloorItem(res.item.id, toInt(s_player.xFx), toInt(s_player.yFx) + 12, res.item.uses);
    }
    g_audio.playSfx(SfxId::merchant_buy);
    char msg[48];
    std::snprintf(msg, sizeof(msg), "Bought %s!", item.name ? item.name : entry.itemId);
    worldToast(msg, 8);
    if (s_isTutorial && r.isTutorial && std::string_view(entry.itemId) == "starstring_bow") {
        r.doorsLocked = false;
        r.cleared = true;
        buildRoomTilemap();
        g_audio.playSfx(SfxId::unlock);
        worldToast("Bought Starstring Bow! Head East!", 8);
    }
    redrawSubScreen();
}

// ---------------------------------------------------------------------------------------------
// Mirror beam
// ---------------------------------------------------------------------------------------------
struct BeamPath {
    int16_t x[72], y[72];
    int n;
    bool hit;
};

static void computeBeam(const RoomData& r, BeamPath& out) {
    const PuzzleLayout& p = r.puzzle;
    static constexpr int8_t kDirX[4] = { 0, 0, 1, -1 };
    static constexpr int8_t kDirY[4] = { -1, 1, 0, 0 };
    int tx = p.emitterTx, ty = p.emitterTy;
    int dx = kDirX[p.emitterDir & 3], dy = kDirY[p.emitterDir & 3];
    out.n = 0;
    out.hit = false;
    out.x[out.n] = (int16_t)(tx * 16 + 8);
    out.y[out.n++] = (int16_t)(ty * 16 + 8);
    for (int step = 0; step < 64; step++) {
        tx += dx;
        ty += dy;
        if (tx <= 0 || tx >= 10 || ty <= 0 || ty >= 10) {
            out.x[out.n] = (int16_t)(tx * 16 + 8 - dx * 6);
            out.y[out.n++] = (int16_t)(ty * 16 + 8 - dy * 6);
            break;
        }
        bool blocked = (tx == p.emitterTx && ty == p.emitterTy);
        for (int i = 0; i < p.obstacleCount && !blocked; i++) {
            if (p.obstacles[i].tx == tx && p.obstacles[i].ty == ty) blocked = true;
        }
        if (blocked) {
            out.x[out.n] = (int16_t)(tx * 16 + 8 - dx * 6);
            out.y[out.n++] = (int16_t)(ty * 16 + 8 - dy * 6);
            break;
        }
        out.x[out.n] = (int16_t)(tx * 16 + 8);
        out.y[out.n++] = (int16_t)(ty * 16 + 8);
        if (tx == p.targetTx && ty == p.targetTy) { out.hit = true; break; }
        for (int i = 0; i < p.mirrorCount; i++) {
            if (p.mirrors[i].tx == tx && p.mirrors[i].ty == ty) {
                int ndx, ndy;
                if (p.mirrors[i].slash) { ndx = -dy; ndy = -dx; }
                else { ndx = dy; ndy = dx; }
                dx = ndx;
                dy = ndy;
                break;
            }
        }
    }
}

static void updateMirrorBeam(RoomData& r, bool checkSolve) {
    BeamPath bp;
    computeBeam(r, bp);
    if (bp.hit && checkSolve && !r.puzzleSolved) solvePuzzle(r, "Beam aligned! Puzzle solved!");
}

// ---------------------------------------------------------------------------------------------
// Block push
// ---------------------------------------------------------------------------------------------
static void resetPuzzleBlocks(RoomData& r, bool playSound) {
    PuzzleLayout& p = r.puzzle;
    for (int i = 0; i < p.blockCount; i++) {
        p.blocks[i].tx = p.blocks[i].initialTx;
        p.blocks[i].ty = p.blocks[i].initialTy;
        s_blockAnim[i].ms = 0;
    }
    if (playSound) {
        netOnBlocksReset();
        g_audio.playSfx(SfxId::pickup);
        worldToast("Blocks reset!", 3);
    }
}

static void checkBlockPuzzleSolved(RoomData& r) {
    PuzzleLayout& p = r.puzzle;
    if (r.puzzleSolved || p.goalCount == 0) return;
    for (int g = 0; g < p.goalCount; g++) {
        bool covered = false;
        for (int b = 0; b < p.blockCount; b++) {
            if (p.blocks[b].tx == p.goals[g].tx && p.blocks[b].ty == p.goals[g].ty) covered = true;
        }
        if (!covered) return;
    }
    solvePuzzle(r, "Blocks aligned! Puzzle solved!");
}

static void updatePuzzleBlocks(RoomData& r) {
    if ((r.type != RoomType::puzzle && r.type != RoomType::secret) || r.puzzleKind != PuzzleKind::block_push || r.puzzleSolved || s_blockPushCooldownMs > 0) return;
    PuzzleLayout& p = r.puzzle;
    int moveX = g_input.moveX(), moveY = g_input.moveY();
    if (moveX == 0 && moveY == 0) return;
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    for (int bi = 0; bi < p.blockCount; bi++) {
        PuzzleBlock& b = p.blocks[bi];
        int bx = b.tx * 16 + 8, by = b.ty * 16 + 8;
        int dx = bx - px, dy = by - py;
        if (iDistSq(dx, dy) > 19 * 19) continue;
        int stepX = 0, stepY = 0;
        if (std::abs(dx) >= std::abs(dy)) {
            stepX = dx > 0 ? 1 : -1;
            if (moveX != stepX) continue;
        } else {
            stepY = dy > 0 ? 1 : -1;
            if (moveY != stepY) continue;
        }
        int ntx = b.tx + stepX, nty = b.ty + stepY;
        if (ntx < 1 || ntx > 9 || nty < 1 || nty > 9) continue;
        if (ntx == p.resetTx && nty == p.resetTy) continue;
        bool blocked = false;
        for (int i = 0; i < p.obstacleCount; i++) if (p.obstacles[i].tx == ntx && p.obstacles[i].ty == nty) blocked = true;
        for (int i = 0; i < p.blockCount; i++) if (i != bi && p.blocks[i].tx == ntx && p.blocks[i].ty == nty) blocked = true;
        if (blocked) continue;

        s_blockAnim[bi] = { (int16_t)bx, (int16_t)by, 110 };
        b.tx = (int8_t)ntx;
        b.ty = (int8_t)nty;
        netOnBlockMoved(bi, ntx, nty);
        s_blockPushCooldownMs = 210;
        g_audio.playSfx(SfxId::swing);
        checkBlockPuzzleSolved(r);
        return;
    }
}

// ---------------------------------------------------------------------------------------------
// Pressure plates
// ---------------------------------------------------------------------------------------------
static int plateAt(const PuzzleLayout& p, int px, int py) {
    for (int i = 0; i < p.plateCount; i++) {
        if (iDistSq(px - (p.plates[i].tx * 16 + 8), py - (p.plates[i].ty * 16 + 8)) < 12 * 12) return i;
    }
    return -1;
}

static int plateMask(const PuzzleLayout& p) {
    int mask = 0;
    for (int i = 0; i < p.plateCount; i++) if (p.plates[i].activated) mask |= 1 << (p.plates[i].order - 1);
    return mask;
}

static int lightMask(const PuzzleLayout& p) {
    int mask = 0;
    for (int i = 0; i < p.lightCount; i++) if (p.lights[i].lit) mask |= 1 << (p.lights[i].gy * 3 + p.lights[i].gx);
    return mask;
}

static void updatePuzzlePlates(RoomData& r) {
    if ((r.type != RoomType::puzzle && r.type != RoomType::secret) || r.puzzleSolved || s_plateCooldownMs > 0) return;
    if (r.puzzleKind != PuzzleKind::plates) return;
    PuzzleLayout& p = r.puzzle;
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    // A teammate reset the plates under this player: ignore that plate until they step off it
    if (s_plateHeld >= 0 && plateAt(p, px, py) != s_plateHeld) s_plateHeld = -1;
    for (int i = 0; i < p.plateCount; i++) {
        PuzzlePlate& pl = p.plates[i];
        if (i == s_plateHeld || iDistSq(px - (pl.tx * 16 + 8), py - (pl.ty * 16 + 8)) >= 12 * 12) continue;
        if (pl.activated) continue;
        int nextOrder = 1;
        for (int j = 0; j < p.plateCount; j++) if (p.plates[j].activated) nextOrder++;
        s_plateCooldownMs = 350;
        if (pl.order == nextOrder) {
            pl.activated = true;
            g_audio.playSfx(SfxId::pickup);
            netOnPuzzle(r, "plates", plateMask(p));
            bool all = true;
            for (int j = 0; j < p.plateCount; j++) if (!p.plates[j].activated) all = false;
            if (all) solvePuzzle(r, "Puzzle solved!");
        } else {
            for (int j = 0; j < p.plateCount; j++) p.plates[j].activated = false;
            g_audio.playSfx(SfxId::hit);
            char msg[48];
            std::snprintf(msg, sizeof(msg), "Wrong order! Step 1 -> ... -> %d", p.plateCount);
            worldToast(msg, 9);
            // Online, a player left standing there mustn't keep resetting everyone's progress
            if (netActive()) s_plateHeld = i;
            netOnPuzzle(r, "plates", 0);
        }
        break;
    }
}

// ---------------------------------------------------------------------------------------------
// Memory Simon playback
// ---------------------------------------------------------------------------------------------
static void playSimonSequence(RoomData& r) {
    if (r.puzzle.simonLen == 0 || s_simonPlaying) return;
    s_simonPlaying = true;
    s_simonElapsedMs = 0;
    r.puzzle.simonProgress = 0;
    worldToast("Watch & remember the 6-rune sequence!", 1);
}

static void updateSimonPlayback(RoomData& r, int dt) {
    for (auto& v : s_simonRuneLitMs) if (v > 0) v -= dt;
    if (!s_simonPlaying) return;
    const PuzzleLayout& p = r.puzzle;
    int prev = s_simonElapsedMs;
    s_simonElapsedMs += dt;
    constexpr int stepMs = 460;
    for (int i = 0; i < p.simonLen; i++) {
        int t = i * stepMs + 120;
        if (prev < t && s_simonElapsedMs >= t) {
            int idx = p.simonSeq[i] & 3;
            s_simonRuneLitMs[idx] = 260;
            g_audio.playSfx(SfxId::pickup);
            spawnBurst(kSimonRuneTx[idx] * 16 + 8, kSimonRuneTy[idx] * 16 + 8, kSimonRuneColor[idx], 6);
        }
    }
    int endT = (p.simonLen - 1) * stepMs + 120 + 300;
    if (s_simonElapsedMs >= endT) s_simonPlaying = false;
}

// ---------------------------------------------------------------------------------------------
// Event altar
// ---------------------------------------------------------------------------------------------
static void triggerEventAltar(RoomData& r) {
    r.eventUsed = true;
    if (r.eventKind == EventKind::fairy_circle) {
        addStatus(s_player, Data::StatusEffectId::moonblessed, 25000);
        addStatus(s_player, Data::StatusEffectId::sparkling, 25000);
        g_audio.playSfx(SfxId::heal);
        worldToast("Fairy Blessing: Moonblessed & Sparkling!", 8);
    } else if (r.eventKind == EventKind::wishing_well) {
        if (s_player.shards >= 5) {
            s_player.shards -= 5;
            worldSpawnRandomItem(88, 102);
            g_audio.playSfx(SfxId::pickup);
            worldToast("Wishing Well granted a gift!", 1);
        } else {
            r.eventUsed = false;
            worldToast("Need 5 shards for Wishing Well", 7);
        }
    } else if (r.eventKind == EventKind::cursed_altar) {
        s_player.hp = (int16_t)std::max(1, s_player.hp - 2);
        worldSpawnRandomItem(88, 102);
        g_audio.playSfx(SfxId::hit);
        worldToast("Sacrificed 2 HP for an item!", 3);
    } else {
        const auto& biome = Data::BIOMES[std::min(s_floor.levelIndex, (int)Data::BIOMES.size() - 1)];
        s_player.shards += (int16_t)scaleShardAmount(4);
        g_audio.playSfx(SfxId::pickup);
        worldToast(biome.loreSnippet, 7);
    }
    redrawSubScreen();
}

// ---------------------------------------------------------------------------------------------
// Interaction (A button). Runs after the loot/chest block and before the Wandering Eye / consumable fallbacks.
// ---------------------------------------------------------------------------------------------

// Fully restores the held item's durability. The anvil can only be used once per room.
static void worldUseAnvil(RoomData& r) {
    if (r.anvilUsed) return;
    InventoryItem& item = s_player.inventory[s_player.activeSlot];
    if (item.empty()) {
        showToast("Hold an item to repair it", Gfx::COL_YELLOW);
        return;
    }
    char msg[96];
    if (item.uses >= item.maxUses) {
        std::snprintf(msg, sizeof(msg), "%.40s is already in perfect shape", item.name ? item.name : "Item");
        showToast(msg, Gfx::COL_YELLOW);
        return;
    }
    item.uses = item.maxUses;
    r.anvilUsed = true;
    netOnAnvilUsed(r);
    g_audio.playSfx(SfxId::unlock);
    spawnBurst(88, 84, 0xffd275, 14);
    std::snprintf(msg, sizeof(msg), "%.40s fully repaired!", item.name ? item.name : "Item");
    showToast(msg, Gfx::COL_MINT);
    redrawSubScreen();
}

static bool worldInteract() {
    RoomData& r = curRoom();
    PuzzleLayout& pz = r.puzzle;
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    const bool tutShop = r.isTutorial && r.tutorialStep == 2;

    // 3. Merchant
    if (r.type == RoomType::merchant) {
        int mx = r.isTutorial ? 64 : 88, my = 76;
        if (iDistSq(px - mx, py - my) < 34 * 34) {
            s_shopOpen = true;
            s_shopCursor = 0;
            redrawSubScreen();
            return true;
        }
    }

    // 4. Healing Shrine (healing room, or tutorial shop room)
    {
        bool hasShrine = (r.type == RoomType::healing) || (r.type == RoomType::merchant && tutShop) || worldHasStartPlatform(r);
        int sx = tutShop ? 116 : 88, sy = tutShop ? 108 : 84;
        if (worldHasStartPlatform(r)) { sx = worldStartPlatformX(); sy = worldStartPlatformY() - 4; }
        if (worldChamberShrine(r)) { hasShrine = true; sx = 140; sy = worldChamberShrineY(r); }
        if (hasShrine && !r.healingUsed && iDistSq(px - sx, py - sy) < 32 * 32) {
            r.healingUsed = true;
            int heal = (worldHasStartPlatform(r) || worldChamberShrine(r) || modIs(Data::LevelModifierId::lunar_bloom)) ? 6 : 4;
            healHp(heal);
            g_audio.playSfx(SfxId::heal);
            worldHealParticles(sx, sy, 0xff5d8f, 10);
            char msg[40];
            std::snprintf(msg, sizeof(msg), "Shrine restored +%d HP!", heal);
            // A shrine also revives the teammate who has been down the longest (Phaser)
            if (netReviveAlly("revive_totem", -1, false)) std::snprintf(msg, sizeof(msg), "Shrine +%d HP & teammate revived!", heal);
            worldToast(msg, 8);
            return true;
        }
    }

    // 5. Event Altar
    if (r.type == RoomType::event && !r.eventUsed && iDistSq(px - 88, py - 84) < 32 * 32) {
        triggerEventAltar(r);
        return true;
    }

    // 5a. Anvil
    if (r.type == RoomType::anvil && iDistSq(px - 88, py - 84) < 32 * 32) {
        worldUseAnvil(r);
        return true;
    }

    // 6. Exit Portal (spawned once the boss is defeated, room center)
    if (r.type == RoomType::boss && r.bossDefeated) {
        if (iDistSq(px - worldRoomCenterX(r), py - worldRoomCenterY(r)) < 32 * 32) {
            if (!netMayAdvance()) return true;
            g_audio.playSfx(SfxId::unlock);
            advanceFloor();
            return true;
        }
    }

    // 6a. Level 7 Boss Room Pillars (one-time 2-heart heal)
    for (int i = 0; i < r.healingPillarCount; i++) {
        HealingPillar& hp = r.healingPillars[i];
        if (hp.used) continue;
        int hx = hp.tx * TILE_SIZE + 16, hy = hp.ty * TILE_SIZE + 16;
        if (iDistSq(px - hx, py - hy) < 32 * 32) {
            if (netActive()) {
                // Online the pillar revives a downed teammate (Phaser), it doesn't heal
                if (!netReviveAlly("revive_totem", 0, false)) {
                    worldToast("No downed allies to revive!", 1);
                    return true;
                }
                hp.used = true;
                netOnPillarUsed(r, i);
                buildRoomTilemap();
                worldHealParticles(hx, hy, 0xffe066, 12);
                worldHealParticles(hx, hy, 0x94a3b8, 8);
                worldToast("Pillar revived your teammate!", 8);
                return true;
            }
            if (playerAtFullHp()) {
                worldToast("Already at full HP!", 1);
                return true;
            }
            hp.used = true;
            netOnPillarUsed(r, i);
            buildRoomTilemap();
            healHp(5);
            g_audio.playSfx(SfxId::heal);
            worldHealParticles(hx, hy, 0x66ffd9, 10);
            worldHealParticles(hx, hy, 0x94a3b8, 8);
            worldToast("Pillar restored 2.5 Hearts!", 8);
            return true;
        }
    }

    const bool puzzleRoom = (r.type == RoomType::puzzle || r.type == RoomType::secret) && !r.puzzleSolved;
    if (!puzzleRoom) return false;

    // 6b. Mirror rotation
    if (r.puzzleKind == PuzzleKind::mirror_beam) {
        for (int i = 0; i < pz.mirrorCount; i++) {
            PuzzleMirror& m = pz.mirrors[i];
            if (iDistSq(px - (m.tx * 16 + 8), py - (m.ty * 16 + 8)) < 24 * 24) {
                m.slash = !m.slash;
                netOnMirrorTurned(r, i);
                g_audio.playSfx(SfxId::pickup);
                updateMirrorBeam(r, true);
                return true;
            }
        }
    }

    // 6c. Reset Blocks rune
    if (r.puzzleKind == PuzzleKind::block_push && pz.blockCount > 0 &&
        iDistSq(px - (pz.resetTx * 16 + 8), py - (pz.resetTy * 16 + 8)) < 26 * 26) {
        resetPuzzleBlocks(r, true);
        return true;
    }

    // 6d. Lights-Out rune grid
    if (r.puzzleKind == PuzzleKind::lights_out) {
        for (int i = 0; i < pz.lightCount; i++) {
            const PuzzleLight& l = pz.lights[i];
            if (iDistSq(px - (l.tx * 16 + 8), py - (l.ty * 16 + 8)) < 16 * 16) {
                for (int j = 0; j < pz.lightCount; j++) {
                    int d = std::abs(pz.lights[j].gx - l.gx) + std::abs(pz.lights[j].gy - l.gy);
                    if (d <= 1) pz.lights[j].lit = !pz.lights[j].lit;
                }
                g_audio.playSfx(SfxId::pickup);
                netOnPuzzle(r, "lights", lightMask(pz));
                bool all = true;
                for (int j = 0; j < pz.lightCount; j++) if (!pz.lights[j].lit) all = false;
                if (all) solvePuzzle(r, "Runes aligned! Secret unlocked!");
                return true;
            }
        }
    }

    // 6e. Arcane Memory (Simon) runes
    if (r.puzzleKind == PuzzleKind::memory_simon && pz.simonLen > 0 && !s_simonPlaying) {
        if (iDistSq(px - (5 * 16 + 8), py - (5 * 16 + 8)) < 20 * 20) {
            netOnPuzzle(r, "simon_play", 0);
            playSimonSequence(r);
            return true;
        }
        for (int i = 0; i < 4; i++) {
            if (iDistSq(px - (kSimonRuneTx[i] * 16 + 8), py - (kSimonRuneTy[i] * 16 + 8)) < 20 * 20) {
                s_simonRuneLitMs[i] = 220;
                if (pz.simonSeq[pz.simonProgress] == i) {
                    pz.simonProgress++;
                    netOnPuzzle(r, "simon", pz.simonProgress);
                    g_audio.playSfx(SfxId::pickup);
                    spawnBurst(kSimonRuneTx[i] * 16 + 8, kSimonRuneTy[i] * 16 + 8, kSimonRuneColor[i], 6);
                    if (pz.simonProgress >= pz.simonLen) {
                        solvePuzzle(r, "Arcane echo mastered!");
                    } else {
                        char msg[24];
                        std::snprintf(msg, sizeof(msg), "Echo %d/%d", pz.simonProgress, pz.simonLen);
                        worldToast(msg, 8);
                    }
                } else {
                    pz.simonProgress = 0;
                    netOnPuzzle(r, "simon", 0);
                    g_audio.playSfx(SfxId::hit);
                    worldToast("Wrong rune! Center [A] to replay", 9);
                }
                return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Interaction prompt (Phaser getPromptForActor)
// ---------------------------------------------------------------------------------------------
static void worldBuildPrompt(char* out, size_t cap) {
    out[0] = '\0';
    if (!g_save.settings().showControlHints) return;
    RoomData& r = curRoom();
    const PuzzleLayout& pz = r.puzzle;
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    const bool tutShop = r.isTutorial && r.tutorialStep == 2;

    if (r.type == RoomType::merchant && iDistSq(px - (r.isTutorial ? 64 : 88), py - 76) < 34 * 34) {
        std::snprintf(out, cap, "A: Talk to %s", Gfx::MERCHANT_NAMES[r.merchantId % Gfx::MERCHANT_COUNT]);
        return;
    }
    {
        bool hasShrine = (r.type == RoomType::healing) || (r.type == RoomType::merchant && tutShop) || worldHasStartPlatform(r);
        int sx = tutShop ? 116 : 88, sy = tutShop ? 108 : 84;
        if (worldHasStartPlatform(r)) { sx = worldStartPlatformX(); sy = worldStartPlatformY() - 4; }
        if (worldChamberShrine(r)) { hasShrine = true; sx = 140; sy = worldChamberShrineY(r); }
        if (hasShrine && iDistSq(px - sx, py - sy) < 32 * 32 && !r.healingUsed) {
            std::snprintf(out, cap, "A: Drink from Healing Shrine");
            return;
        }
    }
    if (r.type == RoomType::event && iDistSq(px - 88, py - 84) < 32 * 32 && !r.eventUsed) {
        std::snprintf(out, cap, "A: Inspect Altar");
        return;
    }
    if (r.type == RoomType::anvil && !r.anvilUsed && iDistSq(px - 88, py - 84) < 32 * 32) {
        std::snprintf(out, cap, "A: Repair held item at Anvil");
        return;
    }
    if (r.type == RoomType::boss && r.bossDefeated &&
        iDistSq(px - worldRoomCenterX(r), py - worldRoomCenterY(r)) < 32 * 32) {
        std::snprintf(out, cap, "A: Enter Portal");
        return;
    }
    for (int i = 0; i < r.healingPillarCount; i++) {
        if (!r.healingPillars[i].used &&
            iDistSq(px - (r.healingPillars[i].tx * TILE_SIZE + 16), py - (r.healingPillars[i].ty * TILE_SIZE + 16)) < 32 * 32) {
            std::snprintf(out, cap, "A: Pillar Blessing (+2.5 Hearts)");
            return;
        }
    }
    if ((r.type == RoomType::puzzle || r.type == RoomType::secret) && !r.puzzleSolved) {
        if (r.puzzleKind == PuzzleKind::block_push && pz.blockCount > 0 &&
            iDistSq(px - (pz.resetTx * 16 + 8), py - (pz.resetTy * 16 + 8)) < 26 * 26) {
            std::snprintf(out, cap, "A: Reset Blocks");
            return;
        }
        if (r.puzzleKind == PuzzleKind::mirror_beam) {
            for (int i = 0; i < pz.mirrorCount; i++) {
                if (iDistSq(px - (pz.mirrors[i].tx * 16 + 8), py - (pz.mirrors[i].ty * 16 + 8)) < 24 * 24) {
                    std::snprintf(out, cap, "A: Rotate Mirror");
                    return;
                }
            }
        }
        if (r.puzzleKind == PuzzleKind::lights_out) {
            for (int i = 0; i < pz.lightCount; i++) {
                if (iDistSq(px - (pz.lights[i].tx * 16 + 8), py - (pz.lights[i].ty * 16 + 8)) < 16 * 16) {
                    std::snprintf(out, cap, "A: Toggle Rune");
                    return;
                }
            }
        }
        if (r.puzzleKind == PuzzleKind::memory_simon && pz.simonLen > 0) {
            if (iDistSq(px - (5 * 16 + 8), py - (5 * 16 + 8)) < 20 * 20) {
                std::snprintf(out, cap, "A: Play Sequence");
                return;
            }
            for (int i = 0; i < 4; i++) {
                if (iDistSq(px - (kSimonRuneTx[i] * 16 + 8), py - (kSimonRuneTy[i] * 16 + 8)) < 20 * 20) {
                    std::snprintf(out, cap, "A: Activate Rune");
                    return;
                }
            }
        }
    }
    if (hasArtifact(s_player, "wandering_eye") == s_player.activeSlot && worldNearClosedSecretWall(r, px, py)) {
        std::snprintf(out, cap, "A: Open Secret Wall (Eye)");
        return;
    }
    for (int i = 0; i < r.lootCount; i++) {
        const LootSpawn& l = r.loot[i];
        if (l.collected || (l.kind != LootKind::chest && l.kind != LootKind::item)) continue;
        if (iDistSq(px - l.x, py - l.y) >= 26 * 26) continue;
        if (l.kind == LootKind::chest) {
            std::snprintf(out, cap, "A: Open Chest");
        } else {
            char name[28];
            std::snprintf(name, sizeof(name), "%s", l.itemId ? l.itemId : "item");
            for (char* c = name; *c; c++) if (*c == '_') *c = ' ';
            std::snprintf(out, cap, "A: Pick up %s", name);
        }
        return;
    }
}

// Test room: broken crates respawn after 3.5s; healing pad fully heals
static constexpr int TEST_HEAL_PAD_X = 15 * 16 + 8, TEST_HEAL_PAD_Y = 26 * 16 + 8;

static void updateTestRoomWorld(RoomData& r, int dt, int px, int py) {
    for (int i = 0; i < 3; i++) {
        if ((r.brokenCratesMask & (1u << i)) == 0) { s_testCrateTimerMs[i] = 0; continue; }
        if (s_testCrateTimerMs[i] == 0) { s_testCrateTimerMs[i] = 3500; continue; }
        s_testCrateTimerMs[i] -= dt;
        if (s_testCrateTimerMs[i] <= 0) {
            s_testCrateTimerMs[i] = 0;
            r.brokenCratesMask &= (uint16_t)~(1u << i);
            spawnBurst((3 + i) * 16 + 8, 26 * 16 + 8, 0xb08968, 4);
        }
    }
    if (s_testHealPadCooldownMs > 0) s_testHealPadCooldownMs -= dt;
    if (iDistSq(px - TEST_HEAL_PAD_X, py - TEST_HEAL_PAD_Y) <= 14 * 14 && !playerAtFullHp()) {
        setFullHp();
        if (s_testHealPadCooldownMs <= 0) {
            s_testHealPadCooldownMs = 800;
            g_audio.playSfx(SfxId::heal);
            spawnBurst(px, py, 0x66ffd9, 10);
            worldToast("Fully healed!", 8);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Per-frame world update: hazards, spike traps, loot magnet/pickup, puzzles, ambience
// ---------------------------------------------------------------------------------------------
static void worldUpdate(int dt) {
    RoomData& r = curRoom();
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);

    if (s_plateCooldownMs > 0) s_plateCooldownMs -= dt;
    if (s_blockPushCooldownMs > 0) s_blockPushCooldownMs -= dt;

    // Tutorial step 3: the lava moat keeps the player on the west bank
    if (s_isTutorial && r.tutorialStep == 3 && px >= 94) {
        s_player.dodgeMs = 0;
        int safeY = clampInt(py, 28, 148);
        s_player.xFx = toFx(76);
        s_player.yFx = toFx(safeY);
        s_player.statuses[(int)Data::StatusEffectId::burning].remainingMs = 0;
        s_player.statuses[(int)Data::StatusEffectId::acid_burning].remainingMs = 0;
        spawnBurst(76, safeY, 0xffe066, 6);
        worldToast("Use your Bow to shoot across the lava!", 1);
        px = 76;
        py = safeY;
    }

    // Lava / acid pools: burning for 3s + 1 damage every 900ms while touching
    for (int i = 0; i < s_wHazardCount; i++) {
        WorldHazard& h = s_wHazards[i];
        h.tickMs = (int16_t)std::max(0, h.tickMs - dt);
        bool shouldDmg = h.tickMs <= 0;
        if (s_roomEntryGraceMs <= 0 && s_grapplePullMs <= 0 && s_lanceMs <= 0 && iDistSq(px - h.x, py - h.y) < 8 * 8) { // mid-grapple flight passes over lava / acid
            addStatus(s_player, isAcidLavaFloor() ? Data::StatusEffectId::acid_burning : Data::StatusEffectId::burning, 3000);
            if (shouldDmg && !hasStatus(s_player, StatusId::fireproof)) {
                damagePlayer(1);
                h.tickMs = 900;
            }
        }
    }

    // Spike traps
    if (s_spikePinnedMs > 0) s_spikePinnedMs = std::max(0, s_spikePinnedMs - dt);
    for (int i = 0; i < s_wSpikeCount; i++) {
        WorldSpike& s = s_wSpikes[i];
        bool onGrate = s_roomEntryGraceMs <= 0 && s_player.dodgeMs <= 0 && s_grapplePullMs <= 0 && iDistSq(px - s.x, py - s.y) < 10 * 10;
        auto stab = [&](int pinMs) {
            if (hasStatus(s_player, StatusId::giant)) return;
            Ach::recordSpikeStab();
            s_spikePinnedMs = std::max(s_spikePinnedMs, std::min(pinMs, 250)); // brief hold; spikes stay out longer
            s_player.dodgeMs = 0;
            damagePlayer(1);
            worldToast("Stabbed by spikes!", 9);
        };
        if (s.state == 0) {
            if (onGrate) { s.state = 1; s.standMs = 500; netOnSpikeArmed(i); }
        } else if (s.state == 1) {
            s.standMs = (int16_t)(s.standMs - dt);
            if (s.standMs <= 0) {
                s.state = 2;
                s.activeMs = 1000;
                s.hit = false;
                if (onGrate) { s.hit = true; stab(1000); }
            }
        } else {
            s.activeMs = (int16_t)(s.activeMs - dt);
            if (onGrate && !s.hit) { s.hit = true; stab(s.activeMs); }
            if (s.activeMs <= 0) { s.state = 0; s.standMs = 0; s.hit = false; }
        }
    }

    // Shard / heart attraction (Moth Crown) and walk-over pickup
    bool attract = hasArtifact(s_player, "moth_crown") != -1;
    static int16_t s_lootFracX[MAX_ROOM_LOOT], s_lootFracY[MAX_ROOM_LOOT];
    for (int i = 0; i < r.lootCount; i++) {
        LootSpawn& l = r.loot[i];
        if (l.collected) continue;
        if (l.kind != LootKind::shard && l.kind != LootKind::heart) continue;
        if (attract) {
            int dx = px - l.x, dy = py - l.y;
            int dSq = iDistSq(dx, dy);
            if (dSq < 80 * 80 && dSq > 0) {
                int d = iSqrt(dSq);
                // 1.8 px per frame toward the player, with sub-pixel accumulation
                s_lootFracX[i] = (int16_t)(s_lootFracX[i] + (dx * 461) / d);
                s_lootFracY[i] = (int16_t)(s_lootFracY[i] + (dy * 461) / d);
                l.x = (int16_t)(l.x + s_lootFracX[i] / 256);
                l.y = (int16_t)(l.y + s_lootFracY[i] / 256);
                s_lootFracX[i] = (int16_t)(s_lootFracX[i] % 256);
                s_lootFracY[i] = (int16_t)(s_lootFracY[i] % 256);
            }
        }
        if (iDistSq(px - l.x, py - l.y) < 14 * 14) {
            l.collected = true;
            netOnLootPickup(r, l);
            if (l.kind == LootKind::shard) {
                s_player.shards = (int16_t)(s_player.shards + (l.amount > 0 ? l.amount : 1));
                g_audio.playSfx(SfxId::pickup);
            } else {
                healHp(2);
                g_audio.playSfx(SfxId::heal);
            }
        }
    }

    updatePuzzlePlates(r);
    updatePuzzleBlocks(r);
    updateSimonPlayback(r, dt);
    for (auto& b : s_blockAnim) if (b.ms > 0) b.ms = (int16_t)std::max(0, b.ms - dt);

    if (r.isTestRoom) updateTestRoomWorld(r, dt, px, py);
}

// ---------------------------------------------------------------------------------------------
// Floor weather (Level 1 rain, Level 2 wind gusts, Level 6 acid rain)
// ---------------------------------------------------------------------------------------------
static void worldApplyWindGust() {
    RoomData& r = curRoom();
    const int w = std::max(176, r.widthTiles * TILE_SIZE);
    const int h = std::max(176, r.heightTiles * TILE_SIZE);
    for (int ws = 0; ws < MAX_WIND_STREAKS; ws++) {
        s_windStreaks[ws].active = true;
        s_windStreaks[ws].xFx = toFx(wRange(-24, (w * 6) / 10));
        s_windStreaks[ws].y = (int16_t)wRange(12, h - 12);
        s_windStreaks[ws].vxPxPerSec = (int16_t)wRange(240, 340);
        s_windStreaks[ws].lifeMs = 0;
        s_windStreaks[ws].maxLifeMs = (int16_t)wRange(550, 900);
    }
    g_audio.playSfx(SfxId::wind_gust);
    if (!s_player.downed) s_playerWindSlowMs = std::max(s_playerWindSlowMs, 4000);
    for (int i = 0; i < r.enemyCount; i++) {
        if (r.enemies[i].alive) r.enemies[i].windSlowMs = (int16_t)std::max((int)r.enemies[i].windSlowMs, 4000);
    }
}

static bool worldUpdateWeather(int dt) {
    s_floorWeatherElapsedMs += dt;
    if (s_playerWindSlowMs > 0) s_playerWindSlowMs = std::max(0, s_playerWindSlowMs - dt);
    RoomData& r = curRoom();
    int w = std::max(176, r.widthTiles * TILE_SIZE);
    int h = std::max(176, r.heightTiles * TILE_SIZE);

    if (s_floor.levelIndex == 1) {
        for (int y = 0; y < GRID_SIZE; y++) {
            for (int x = 0; x < GRID_SIZE; x++) {
                if (!s_floor.rooms[y][x].exists) continue;
                s_roomWindTimers[y][x] -= dt;
                if (s_roomWindTimers[y][x] > 0) continue;
                s_roomWindTimers[y][x] = wRange(20000, 40000);
                if (netActive()) continue; // online, the host says when each room gusts
                if (x != s_player.gx || y != s_player.gy) continue;
                worldApplyWindGust();
            }
        }
    }

    bool isNormalRain = (s_floor.levelIndex == 0);
    bool isAcidRain = isRoomAcidRainActive(s_player.gx, s_player.gy);
    if (isAcidRain) {
        s_acidRainDmgTimerMs -= dt;
        if (s_acidRainDmgTimerMs <= 0) {
            s_acidRainDmgTimerMs = 7000;
            if (s_player.hp > 2 && !hasStatus(s_player, StatusId::fireproof)) damagePlayer(1);
        }
    } else {
        s_acidRainDmgTimerMs = 7000;
    }

    bool showRain = isNormalRain || isAcidRain;
    if (showRain) {
        auto pickTargetY = [&]() { return (wRand() % 100 < 55) ? wRange(22, h - 18) : h + 10; };
        int vyPxS = isAcidRain ? 185 : 165;
        // Online: half the drops, moved every 4th frame (every 2nd drawn frame, as online draws at 30 Hz)
        const bool online = netActive();
        const int drops = online ? RAIN_DROPS_ACTIVE / 2 : RAIN_DROPS_ACTIVE;
        s_rainStepMs += dt;
        if (!online || (s_frame & 3u) == 0) {
            for (int i = 0; i < drops; i++) {
                RainDrop& d = s_rainDrops[i];
                if (!d.active) {
                    int ty = pickTargetY();
                    d.active = true;
                    d.targetY = (int16_t)ty;
                    d.xFx = toFx(wRange(0, w));
                    d.yFx = toFx(wRange(-12, std::min(h, ty)));
                }
                d.xFx -= (FX_ONE * 26 * s_rainStepMs) / 1000;
                d.yFx += (FX_ONE * vyPxS * s_rainStepMs) / 1000;
                if (toInt(d.yFx) >= d.targetY) {
                    d.yFx = toFx(wRange(-14, -2));
                    d.xFx = toFx(wRange(0, w + 16));
                    d.targetY = (int16_t)pickTargetY();
                }
                if (toInt(d.xFx) < -8) d.xFx += toFx(w + 12);
            }
            s_rainStepMs = 0;
        }
    } else {
        for (auto& d : s_rainDrops) d.active = false;
        s_rainStepMs = 0;
    }
    for (auto& ws : s_windStreaks) {
        if (!ws.active) continue;
        ws.lifeMs = (int16_t)(ws.lifeMs + dt);
        if (ws.lifeMs >= ws.maxLifeMs) { ws.active = false; continue; }
        ws.xFx += (FX_ONE * ws.vxPxPerSec * dt) / 1000;
    }
    return showRain;
}

// ---------------------------------------------------------------------------------------------
// Rendering (top-screen sprites)
// ---------------------------------------------------------------------------------------------
// Wandering Eye: nearest closed hidden room (BFS over opened passages), otherwise the floor's boss room.
// Returns false when there is nothing to point at; dirOut is 0 north, 1 south, 2 east, 3 west.
static bool worldFindEyeGoal(int gx, int gy, int& dirOut, bool& wallOut, int& nextGx, int& nextGy) {
    static const int8_t kDx[4] = { 0, 0, 1, -1 };
    static const int8_t kDy[4] = { -1, 1, 0, 0 };
    auto conn = [](const RoomData& r, int i) { return i == 0 ? r.connN : i == 1 ? r.connS : i == 2 ? r.connE : r.connW; };
    auto sec = [](const RoomData& r, int i) { return i == 0 ? r.secretN : i == 1 ? r.secretS : i == 2 ? r.secretE : r.secretW; };
    auto closedSecret = [&](const RoomData& r) -> int {
        if (r.type == RoomType::secret || r.secretRevealed || r.anvilWall) return -1;
        for (int i = 0; i < 4; i++) if (sec(r, i)) return i;
        return -1;
    };
    struct Node { int8_t gx, gy, first, nx, ny; };
    for (int pass = 0; pass < 2; pass++) {
        bool seen[GRID_SIZE][GRID_SIZE] = {};
        Node queue[GRID_SIZE * GRID_SIZE];
        int qn = 0;
        queue[qn++] = { (int8_t)gx, (int8_t)gy, -1, 0, 0 };
        seen[gy][gx] = true;
        for (int qi = 0; qi < qn; qi++) {
            const Node cur = queue[qi];
            const RoomData& r = s_floor.rooms[cur.gy][cur.gx];
            const bool goal = pass == 0 ? closedSecret(r) >= 0 : r.type == RoomType::boss;
            if (goal) {
                if (pass == 0 && cur.first < 0) { dirOut = closedSecret(r); wallOut = true; return true; }
                if (cur.first < 0) return false;
                dirOut = cur.first; wallOut = false; nextGx = cur.nx; nextGy = cur.ny;
                return true;
            }
            for (int i = 0; i < 4; i++) {
                if (!(conn(r, i) || (sec(r, i) && r.secretRevealed))) continue;
                const int nx = cur.gx + kDx[i], ny = cur.gy + kDy[i];
                if (nx < 0 || nx >= GRID_SIZE || ny < 0 || ny >= GRID_SIZE || seen[ny][nx] || !s_floor.rooms[ny][nx].exists) continue;
                seen[ny][nx] = true;
                queue[qn++] = { (int8_t)nx, (int8_t)ny, (int8_t)(cur.first < 0 ? i : cur.first), (int8_t)(cur.first < 0 ? nx : cur.nx), (int8_t)(cur.first < 0 ? ny : cur.ny) };
            }
        }
    }
    return false;
}

// Soft purple glowing trail on the floor from the holder of a Wandering Eye towards the exit (or cracked wall) of the route
static void worldRenderEyeTrail(int camX, int camY) {
    if (curRoom().isTutorial || s_player.activeSlot < 0 || s_player.activeSlot >= MAX_INV_SLOTS) return;
    const InventoryItem& held = s_player.inventory[s_player.activeSlot];
    if (held.empty() || std::string_view(held.id) != "wandering_eye") return;
    RoomData& r = curRoom();
    int dir = 0, nextGx = -1, nextGy = -1;
    bool wall = false;
    if (!worldFindEyeGoal(s_player.gx, s_player.gy, dir, wall, nextGx, nextGy)) return;
    const int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    // Stops just inside the floor so the trail never draws over the wall row
    int tx = dir == 2 ? roomW - 20 : dir == 3 ? 20 : roomW / 2;
    int ty = dir == 1 ? roomH - 20 : dir == 0 ? 20 : roomH / 2;
    if (!wall) {
        // Hallway rooms can have several doors on one side: prefer the one that leads to the next room on the route
        int pick = -1;
        for (int i = 0; i < r.hallwayDoorCount && pick < 0; i++) {
            if (r.hallwayDoors[i].targetGx == nextGx && r.hallwayDoors[i].targetGy == nextGy) pick = i;
        }
        for (int i = 0; i < r.hallwayDoorCount && pick < 0; i++) {
            if (r.hallwayDoors[i].dir == dir) pick = i;
        }
        if (pick >= 0) { tx = r.hallwayDoors[pick].tx * TILE_SIZE + 8; ty = r.hallwayDoors[pick].ty * TILE_SIZE + 8; }
    }
    const int sx = toInt(s_player.xFx), sy = toInt(s_player.yFx);
    const int dist = iSqrt32(iDistSq(tx - sx, ty - sy));
    if (dist < 12) return;
    const float ux = (float)(tx - sx) / (float)dist, uy = (float)(ty - sy) / (float)dist;
    const float nowMs = (float)s_fxClockMs;
    const int spacing = 14;
    const int phase = (int)(nowMs * 0.02f) % spacing;
    int dots = 0;
    for (int d = 16 + phase; d < dist && dots < 12; d += spacing) {
        const int x = sx + (int)(ux * (float)d) - camX, y = sy + (int)(uy * (float)d) - camY;
        if (x < -8 || x > 264 || y < -8 || y > 200) continue;
        const int16_t pulseAng = (int16_t)((int)((nowMs * 0.006f - (float)d * 0.12f) * 2608.0f) & 0x3FFF); // brads: 16384 per turn
        Gfx::g_renderer.drawTopGlow(x, y, 160, fxSin(pulseAng) > FX_ONE / 2 ? 0xd8bfff : 0x8b5cf6);
        dots++;
    }
}
static void worldRenderHazardsAndSpikes(int camX, int camY) {
    if (curRoom().isTestRoom) {
        Gfx::g_renderer.drawTopItem(TEST_HEAL_PAD_X - camX, TEST_HEAL_PAD_Y - camY, Assets::findItemIcon("item_heart"));
    }
    const WorldAssets& a = wa();
    int f3 = (int)((s_fxClockMs / 260u) % 3u); // Phaser: floor(now / 260) % 3
    int lavaIdx = isAcidLavaFloor() && !curRoom().isTutorial && !curRoom().isTestRoom ? a.acid[f3] : a.lava[f3];
    for (int i = 0; i < s_wHazardCount; i++) {
        Gfx::g_renderer.drawTopEnv(s_wHazards[i].x - camX, s_wHazards[i].y - camY, lavaIdx);
    }
    // Crust rim on hazard-region edges not shared with another hazard tile (Phaser rimGfx); masks resolved on room entry
    {
        const bool acidRim = isAcidLavaFloor() && !curRoom().isTutorial && !curRoom().isTestRoom;
        for (int i = 0; i < s_wHazardCount; i++) {
            Gfx::g_renderer.drawTopRim(s_wHazards[i].x - camX, s_wHazards[i].y - camY, s_wHazards[i].rimMask, acidRim);
        }
    }
    for (int i = 0; i < s_wSpikeCount; i++) {
        const WorldSpike& s = s_wSpikes[i];
        int sx = s.x - camX, sy = s.y - camY;
        if (s.state == 0) {
            Gfx::g_renderer.drawTopEnv(sx, sy, a.spikeIdle);
        } else if (s.state == 1) {
            if (s.standMs <= 160 && s.standMs > 0) Gfx::g_renderer.drawTopEnv(sx, sy, a.spikeMid);
            else Gfx::g_renderer.drawTopEnvPal(sx, sy, a.spikeIdle, 14);
        } else {
            Gfx::g_renderer.drawTopEnv(sx, sy, (s.activeMs <= 140 && s.activeMs > 0) ? a.spikeMid : a.spikeActive);
        }
    }
}

// Start-room platform: purely decorative floor, drawn under everything else
static void worldRenderStartPlatform(int camX, int camY) {
    const RoomData& r = curRoom();
    if (!worldHasStartPlatform(r)) return;
    Gfx::g_renderer.drawTopSpawnPlatform(worldStartPlatformX() - camX, worldStartPlatformY() - camY, s_floor.levelIndex);
}

static void worldRenderNpcs(int camX, int camY) {
    const WorldAssets& a = wa();
    RoomData& r = curRoom();
    const bool tutShop = r.isTutorial && r.tutorialStep == 2;
    if (r.type == RoomType::merchant) {
        Gfx::g_renderer.drawTopMerchant((r.isTutorial ? 64 : 88) - camX, 76 - camY, a.merchant, r.merchantId);
        if (tutShop) {
            Gfx::g_renderer.drawTopStone(116 - camX, 108 - camY, false, s_floor.levelIndex, r.healingUsed);
        }
    } else if (r.type == RoomType::healing || worldHasStartPlatform(r)) {
        const int shx = worldHasStartPlatform(r) ? worldStartPlatformX() : 88, shy = worldHasStartPlatform(r) ? worldStartPlatformY() - 4 : 84;
        Gfx::g_renderer.drawTopStone(shx - camX, shy - camY, false, s_floor.levelIndex, r.healingUsed);
    } else if (r.type == RoomType::event) {
        Gfx::g_renderer.drawTopStone(88 - camX, 84 - camY, true, s_floor.levelIndex, r.eventUsed);
    } else if (r.type == RoomType::anvil) {
        if (r.anvilUsed) Gfx::g_renderer.drawTopEnvBlend(88 - camX, 84 - camY, a.anvil);
        else Gfx::g_renderer.drawTopEnv(88 - camX, 84 - camY, a.anvil);
    }
    if (worldChamberShrine(r)) {
        Gfx::g_renderer.drawTopStone(140 - camX, worldChamberShrineY(r) - camY, false, s_floor.levelIndex, r.healingUsed);
    }
    if (r.type == RoomType::boss && r.bossDefeated) {
        int16_t ang = (int16_t)(((((s_fxClockMs * 24u) / 25u) % 4000u) * 8192u) / 1000u);
        Gfx::g_renderer.drawTopEnvRot(worldRoomCenterX(r) - camX, worldRoomCenterY(r) - camY, a.portal, ang);
        Gfx::g_renderer.drawTopGlow(worldRoomCenterX(r) - camX, worldRoomCenterY(r) - camY, 512, 0x66ffd9);
    }
}

static void worldRenderPuzzle(int camX, int camY) {
    RoomData& r = curRoom();
    if (r.type != RoomType::puzzle && r.type != RoomType::secret) return;
    const WorldAssets& a = wa();
    const PuzzleLayout& p = r.puzzle;
    auto& rd = Gfx::g_renderer;

    if (r.puzzleKind == PuzzleKind::plates) {
        for (int i = 0; i < p.plateCount; i++) {
            rd.drawTopEnv(p.plates[i].tx * 16 + 8 - camX, p.plates[i].ty * 16 + 8 - camY, p.plates[i].activated ? a.plateLit : a.plate);
        }
    } else if (r.puzzleKind == PuzzleKind::mirror_beam) {
        BeamPath bp;
        computeBeam(r, bp);
        for (int i = 0; i < p.mirrorCount; i++) {
            rd.drawTopEnv(p.mirrors[i].tx * 16 + 8 - camX, p.mirrors[i].ty * 16 + 8 - camY, p.mirrors[i].slash ? a.mirrorSlash : a.mirrorBackslash);
        }
        rd.drawTopEnv(p.emitterTx * 16 + 8 - camX, p.emitterTy * 16 + 8 - camY, a.emitter);
        rd.drawTopEnv(p.targetTx * 16 + 8 - camX, p.targetTy * 16 + 8 - camY, bp.hit ? a.beamTargetLit : a.beamTarget);
        // Beam line (Phaser: 4px glow alpha .35 + 1.5px white core): 16px strips along the orthogonal path
        int drawn = 0;
        uint32_t glow = bp.hit ? 0x66ffd9 : 0x6ef3ff;
        for (int i = 0; i + 1 < bp.n && drawn < 28; i++) {
            int x0 = bp.x[i], y0 = bp.y[i], x1 = bp.x[i + 1], y1 = bp.y[i + 1];
            bool vert = (x0 == x1);
            int len = std::max(std::abs(x1 - x0), std::abs(y1 - y0));
            if (len == 0) continue;
            int stepsN = (len + 15) / 16;
            for (int k = 0; k < stepsN && drawn < 28; k++) {
                int d = std::min(len, k * 16 + 8);
                int bx = x0 + (x1 > x0 ? d : (x1 < x0 ? -d : 0));
                int by = y0 + (y1 > y0 ? d : (y1 < y0 ? -d : 0));
                rd.drawTopBeamLine(bx - camX, by - camY, vert ? (int16_t)8192 : (int16_t)0, glow);
                drawn++;
            }
        }
    } else if (r.puzzleKind == PuzzleKind::block_push) {
        for (int i = 0; i < p.blockCount; i++) {
            int bx = p.blocks[i].tx * 16 + 8, by = p.blocks[i].ty * 16 + 8;
            if (s_blockAnim[i].ms > 0) {
                int t = ((110 - s_blockAnim[i].ms) * 256) / 110;
                int inv = 256 - t;
                int ease = 256 - (inv * inv) / 256; // Quad.easeOut
                bx = s_blockAnim[i].fromX + ((bx - s_blockAnim[i].fromX) * ease) / 256;
                by = s_blockAnim[i].fromY + ((by - s_blockAnim[i].fromY) * ease) / 256;
            }
            rd.drawTopEnv(bx - camX, by - camY, a.pushBlock);
        }
        for (int g = 0; g < p.goalCount; g++) {
            bool occupied = false;
            for (int b = 0; b < p.blockCount; b++) if (p.blocks[b].tx == p.goals[g].tx && p.blocks[b].ty == p.goals[g].ty) occupied = true;
            rd.drawTopEnv(p.goals[g].tx * 16 + 8 - camX, p.goals[g].ty * 16 + 8 - camY, occupied ? a.blockGoalLit : a.blockGoal);
        }
        rd.drawTopEnv(p.resetTx * 16 + 8 - camX, p.resetTy * 16 + 8 - camY, a.resetRune);
    } else if (r.puzzleKind == PuzzleKind::lights_out) {
        for (int i = 0; i < p.lightCount; i++) {
            rd.drawTopEnv(p.lights[i].tx * 16 + 8 - camX, p.lights[i].ty * 16 + 8 - camY, p.lights[i].lit ? a.plateLit : a.plate);
        }
    } else if (r.puzzleKind == PuzzleKind::memory_simon) {
        rd.drawTopEnvPal(5 * 16 + 8 - camX, 5 * 16 + 8 - camY, a.resetRune, 13);
        for (int i = 0; i < 4; i++) {
            rd.drawTopEnvPal(kSimonRuneTx[i] * 16 + 8 - camX, kSimonRuneTy[i] * 16 + 8 - camY,
                             s_simonRuneLitMs[i] > 0 ? a.plateLit : a.plate, kSimonRunePal[i]);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Rendering (top-screen text layer): puzzle labels, tutorial labels, test-room labels
// ---------------------------------------------------------------------------------------------
static void wText(int camX, int camY, int x, int y, const char* text, Gfx::TextColor col, int align /*0 left,1 center,2 right*/, int adv = 8) {
    int w = (int)std::strlen(text) * adv;
    int left = (align == 1) ? x - w / 2 : (align == 2 ? x - w : x);
    // Phaser centres the label on y: its 5x7 glyph box starts ~5px above it
    Gfx::drawTextPx(left - camX, y - 5 - camY, text, col, adv);
}

static void worldRenderText(int camX, int camY) {
    RoomData& r = curRoom();
    if (r.type == RoomType::puzzle || r.type == RoomType::secret) {
        const PuzzleLayout& p = r.puzzle;
        if (r.puzzleKind == PuzzleKind::plates) {
            for (int i = 0; i < p.plateCount; i++) {
                char nb[4];
                std::snprintf(nb, sizeof(nb), "%d", p.plates[i].order);
                wText(camX, camY, p.plates[i].tx * 16 + 8, p.plates[i].ty * 16 + 8 - 12, nb, Gfx::COL_YELLOW, 1);
            }
        } else if (r.puzzleKind == PuzzleKind::block_push) {
            wText(camX, camY, p.resetTx * 16 + 8, p.resetTy * 16 + 8 - 12, "RST", Gfx::COL_PINK, 1);
        } else if (r.puzzleKind == PuzzleKind::memory_simon) {
            wText(camX, camY, 5 * 16 + 8, 5 * 16 + 8 - 12, "PLAY", Gfx::COL_CYAN, 1);
        }
    }
    if (r.isTestRoom) {
        wText(camX, camY, 22, 16 * 16 + 8, "EXIT", Gfx::COL_CYAN, 0);
        wText(camX, camY, 21 * 16 + 8, 16 * 16 + 8, "DUNGEON ->", Gfx::COL_PINK, 0);
        wText(camX, camY, 15 * 16 + 8, 26 * 16 + 8 - 16, "HEAL", Gfx::COL_CYAN, 1);
    }
    if (r.isTutorial) {
        using Gfx::TextColor;
        const TextColor CY = Gfx::COL_CYAN, YL = Gfx::COL_YELLOW, WH = Gfx::COL_WHITE, PU = Gfx::COL_PURPLE, PK = Gfx::COL_PINK;
        auto L = [&](int x, int y, const char* t, TextColor c) { wText(camX, camY, x, y, t, c, 1, 6); };
        if (r.tutorialSkipDoor) wText(camX, camY, 24, 74, s_tutorialReturnToMenu ? "<- SKIP (MENU)" : "<- SKIP", PK, 0, 6);
        if (r.tutorialExitDoor) wText(camX, camY, 152, 74, s_tutorialReturnToMenu ? "MENU ->" : "LEVEL 1 ->", YL, 2, 6);
        switch (r.tutorialStep) {
            case 0:
                L(88, 24, "1. MOVEMENT", CY);
                L(88, 38, "MOVE: D-PAD", WH);
                L(88, 128, "MAP: X  |  PAUSE: START", PU);
                L(88, 142, "WALK EAST TO CONTINUE ->", YL);
                break;
            case 1:
                L(88, 24, "2. MELEE COMBAT", CY);
                L(88, 38, "ATTACK DUMMY: B", YL);
                L(88, 142, "DEFEAT FOES TO UNLOCK DOORS", WH);
                break;
            case 2:
                L(88, 24, "3. SHOP & SHRINE", CY);
                L(64, 54, "SHOP [A]", YL);
                L(116, 86, "HEAL [A]", CY);
                L(88, 144, "BUY THE BOW FROM MIMI!", PU);
                break;
            case 3:
                L(56, 24, "4. RANGED COMBAT", CY);
                L(56, 36, "EQUIP BOW: X / TAP SLOT", YL);
                L(56, 144, "SHOOT ACROSS LAVA!", PU);
                break;
            case 4:
                L(88, 24, "5. CRATES, DODGE & TRAPS", CY);
                L(88, 36, "SMASH CRATES (B) FOR SHARDS", YL);
                L(88, 132, "DODGE: Y  |  DROP: SELECT", WH);
                L(88, 144, "AVOID LAVA & SPIKES!", PK);
                break;
            case 5:
                L(88, 24, "6. REAL COMBAT", CY);
                L(88, 36, "DODGE SHOTS & DEFEAT FOES!", YL);
                L(88, 144, "USE POTION IN SLOT 2: B", PU);
                break;
            case 6:
                L(88, 24, "7. DUNGEON PUZZLES", CY);
                L(88, 36, "STEP PLATES: 1 -> 2 -> 3", YL);
                L(88, 142, "SOLVE PUZZLES FOR LOOT!", PU);
                break;
            case 7:
                L(88, 24, "8. SECRET PASSAGES", CY);
                L(88, 38, "EQUIP STAR BOMB & THROW AT", YL);
                L(88, 50, "THE CRACKED EAST WALL ->", YL);
                break;
            case 8:
                L(88, 24, "9. FINAL TRIAL", CY);
                L(88, 36, "DEFEAT FOES TO OPEN EXIT!", YL);
                break;
            default: break;
        }
    }
}
