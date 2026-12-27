// Co-op multiplayer of the DS game scene (included by game_scene.cpp).
//
// Wire-compatible with the Phaser version (GameScene.ts / MultiplayerSystem.ts) and the console ports through Wiistero:
//   pstate  every 180 ms    the local player
//   rsync   every 200 ms    room authority state (DS only runs AI if no non-DS peer is alive in the room)
//   wsync   (host -> DS)    floor state; different levelIndex switches floors
//   attack / interact       discrete events (drop, pickup, crate, buy, spike, block, mirror, pillar, anvil, enemy_hit,
//                           enemy_move, revive, heal, boss_summon, game_over); attacks are replayed as visuals only
// The DS asks for the lite feed (net/lite_feed.hpp): its room's states and attacks, other rooms at most 1/s when changed.
//
// DS-specific memory & performance optimizations:
// - Loot UIDs live in an online-only side map keyed by (gx, gy, slot), saving ~110 KB of static BSS vs putting char uid[24] in LootSpawn.
// - Capped shot lists (8 max); synced enemies, shots and players are predicted on the real clock between updates.
// - DS is strictly join-only and NEVER becomes host during host migration.

#include <cmath>
#include <map>
#include <string>

using NJson = Net::Json;

extern "C" uint64_t wiistero_nds_now_ms(void);

namespace {

struct RemotePlayer {
    std::string id, name;
    int gx = 0, gy = 0;
    float tx = 0, ty = 0, vx = 0, vy = 0;
    float x = 0, y = 0;
    bool downed = false, dodging = false, flipX = false, placed = false;
    int hp = 16, maxHp = 16, shield = 0;
    int animState = 0;
    int downedTimerMs = 0;
    int hitFlashMs = 0;
    int burnFxMs = 0;
    int cometMs = 0, cometAccumMs = 0; // Tiny Comet dash: a spark trail behind them
    int heldItems = 0;
    bool sluggish = false, burning = false, acidBurning = false, giant = false, warded = false, chilled = false;
    int64_t lastRecvMs = 0;
    // Their held / timed weapon effects, replayed for show
    PrismBeam prism;              // Prism Wand charge + beam
    int laserMs = 0;              // Haunter's Eye: held while their attacks keep arriving
    int16_t laserAngle = 0, laserRange = 0;
    int echoMs = 0;               // Echo Dagger sonic waves
    int16_t echoX = 0, echoY = 0, echoAngle = 0;
    uint8_t nSkels = 0;           // Black Staff skeletons
    int16_t skTx[MAX_SKELETONS] = {}, skTy[MAX_SKELETONS] = {};
    float skX[MAX_SKELETONS] = {}, skY[MAX_SKELETONS] = {};
    bool skFlip[MAX_SKELETONS] = {};
};

} // namespace

static std::map<std::string, RemotePlayer> s_remote;
// Online-only loot UID side table: key = (gx << 16) | (gy << 8) | lootSlotIndex
static std::map<uint32_t, std::string> s_netLootUids;
static bool s_mp = false;
static uint32_t s_mpFloorSeed = 0;
static uint32_t s_netLootSerial = 0;
static uint32_t s_netProjSerial = 0;
static int s_netTgtX[MAX_ROOM_ENEMIES], s_netTgtY[MAX_ROOM_ENEMIES];
static int16_t s_netVx[MAX_ROOM_ENEMIES], s_netVy[MAX_ROOM_ENEMIES]; // px/s, for prediction
static int64_t s_netTgtAt[MAX_ROOM_ENEMIES];
static bool s_netTgtValid[MAX_ROOM_ENEMIES];
static int s_netSyncedHp[MAX_ROOM_ENEMIES];
static float s_netLastX = 0, s_netLastY = 0;
static int64_t s_netSentAt = 0, s_netRsyncSentAt = 0, s_netFrameAt = 0, s_netRsyncAt = 0;
static int s_netFrameMs = 16; // real length of the last frame
static int s_netSentGx = -1, s_netSentGy = -1;
static bool s_netSentDowned = false;
// Downed in co-op, the player spectates a teammate: s_player.gx/gy (and so the world, HUD and lite feed) follow the watched
// room, while the body stays in s_bodyGx/Gy at s_player.xFx/yFx
static std::string s_spectateId;
static bool s_spectating = false; // a room other than the body's is on screen
static int s_bodyGx = 0, s_bodyGy = 0;
static bool s_netWasAuthority = false;
static bool s_mpEnding = false;
static bool s_netHostLost = false;
static int s_netContactCdMs = 0;
static int64_t s_netBossFxAtMs = 0;
static int s_netBossHitCdMs = 0;

// DS send cadence (real time) and how far received motion is predicted ahead
static constexpr int NET_PSTATE_INTERVAL_MS = 100;
static constexpr int NET_BEAM_HOLD_MS = 300; // held attacks are repeated every 100 ms
static constexpr int NET_RSYNC_INTERVAL_MS = 200;
static constexpr int NET_PREDICT_MS = 250;
static constexpr int NET_MAX_SHOTS_IN_PSTATE = 16;

static bool netActive() { return s_mp && Net::g_net.mode != Net::Mode::solo; }
static int64_t netNowMs() { return (int64_t)wiistero_nds_now_ms(); }
static float bradToRad(int a) { return (float)(a & (BRAD_FULL - 1)) * (6.2831853f / (float)BRAD_FULL); }
static int radToBrad(double r) {
    int a = (int)(r * ((double)BRAD_FULL / 6.283185307179586));
    return a & (BRAD_FULL - 1);
}

static const char* kNetStatusNames[(int)Data::StatusEffectId::COUNT] = {
    "moonblessed", "starlit", "featherlight", "warmth", "sparkling", "starward", "vitality",
    "giant", "burning", "poisoned", "sluggish", "fragile", "blinded", "acid_burning"
};

static uint32_t netLootKey(const RoomData& r, int slot) {
    return ((uint32_t)(r.gx & 0xFF) << 16) | ((uint32_t)(r.gy & 0xFF) << 8) | (uint32_t)(slot & 0xFF);
}

static const char* netGetLootUid(const RoomData& r, int slot) {
    auto it = s_netLootUids.find(netLootKey(r, slot));
    return it == s_netLootUids.end() ? nullptr : it->second.c_str();
}

static void netSetLootUid(const RoomData& r, int slot, const char* uid) {
    if (!uid || !uid[0]) s_netLootUids.erase(netLootKey(r, slot));
    else s_netLootUids[netLootKey(r, slot)] = uid;
}

static void netResetTargets() {
    for (auto& v : s_netTgtValid) v = false;
    for (auto& v : s_netSyncedHp) v = -1;
    s_netRsyncAt = 0;
}

// DS avoids running enemy AI whenever any other alive peer is in the room (and especially any non-DS peer).
static bool netIsRoomAuthority() {
    if (!netActive()) return true;
    if (s_player.downed) return false;
    for (const auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (rp.downed || rp.gx != s_player.gx || rp.gy != s_player.gy) continue;
        const Net::LobbyPlayer* lp = Net::g_net.findPlayer(kv.first);
        if (!lp) continue;
        if (!lp->noHost) return false; // non-DS peer always takes authority over DS
        if (kv.first < Net::g_net.localPeerId) return false;
    }
    return true;
}

static NJson netInteractBase(const char* kind, int gx, int gy) {
    NJson j = NJson::object();
    j.set("peerId", Net::g_net.localPeerId);
    j.set("gx", gx);
    j.set("gy", gy);
    j.set("kind", kind);
    return j;
}

static const char* netLootKindName(LootKind k) {
    switch (k) {
        case LootKind::shard: return "shard";
        case LootKind::item: return "item";
        case LootKind::heart: return "heart";
        case LootKind::chest: return "chest";
    }
    return "shard";
}

static RoomData* netRoomAt(int gx, int gy) {
    if (gx < 0 || gy < 0 || gx >= GRID_SIZE || gy >= GRID_SIZE) return nullptr;
    RoomData& r = s_floor.rooms[gy][gx];
    return r.exists ? &r : nullptr;
}

static EnemySpawn* netFindEnemy(RoomData& r, const std::string& uid) {
    for (int i = 0; i < r.enemyCount; i++) {
        if (uid == r.enemies[i].uid) return &r.enemies[i];
    }
    return nullptr;
}

static int netFindLootSlotByUid(const RoomData& r, const std::string& uid) {
    if (uid.empty()) return -1;
    for (int i = 0; i < r.lootCount; i++) {
        const char* u = netGetLootUid(r, i);
        if (u && uid == u) return i;
    }
    return -1;
}

static int netFindLootSlot(const RoomData& r, const LootSpawn& l) {
    const int idx = (int)(&l - &r.loot[0]);
    if (idx < 0 || idx >= r.lootCount) return -1;
    return idx;
}

// ---------------------------------------------------------------------------------------------
// Loot & world interaction events
// ---------------------------------------------------------------------------------------------
static void netAssignFloorLootUids() {
    s_netLootUids.clear();
    const bool chambers = s_floor.levelIndex == 6; // floor 7 chest chambers: Phaser names their loot l7_*
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = s_floor.rooms[y][x];
            if (!r.exists) continue;
            for (int i = 0; i < r.lootCount; i++) {
                char buf[24];
                const LootKind k = r.loot[i].kind;
                const char* l7 = k == LootKind::chest ? "ch" : k == LootKind::shard ? "sh" : k == LootKind::heart ? "ht" : nullptr;
                if (chambers && l7) std::snprintf(buf, sizeof(buf), "l7_%s_%d_%d", l7, x, y);
                else if (k == LootKind::chest) std::snprintf(buf, sizeof(buf), "chest_%d_%d", x, y);
                else std::snprintf(buf, sizeof(buf), "loot_%d_%d_%d", x, y, i);
                netSetLootUid(r, i, buf);
            }
        }
    }
}

static void netTagLoot(RoomData& r, int slot) {
    if (!netActive() || slot < 0 || slot >= r.lootCount) return;
    LootSpawn& l = r.loot[slot];
    const char* pfx = l.kind == LootKind::shard ? "sh" : l.kind == LootKind::item ? "drop" : l.kind == LootKind::heart ? "ht" : "ch";
    char uid[24];
    std::snprintf(uid, sizeof(uid), "%s_%.4s_%u", pfx, Net::g_net.localPeerId.c_str(), (unsigned)++s_netLootSerial);
    netSetLootUid(r, slot, uid);
    NJson j = netInteractBase("drop", r.gx, r.gy);
    j.set("targetId", uid);
    j.set("lootKind", netLootKindName(l.kind));
    if (l.itemId) j.set("itemId", l.itemId);
    j.set("amount", (int)l.amount);
    if (l.uses > 0) j.set("uses", (int)l.uses);
    j.set("x", (int)l.x);
    j.set("y", (int)l.y);
    Net::g_net.broadcastInteract(j);
}

static void netOnLootPickup(RoomData& r, const LootSpawn& l) {
    if (!netActive()) return;
    const int slot = netFindLootSlot(r, l);
    if (slot < 0) return;
    const char* uid = netGetLootUid(r, slot);
    if (!uid) return;
    NJson j = netInteractBase("pickup", r.gx, r.gy);
    j.set("targetId", uid);
    Net::g_net.broadcastInteract(j);
}

static void netAddRemoteLoot(RoomData& r, const std::string& uid, LootKind kind, int x, int y, const std::string& itemId, int amount, int uses) {
    if (uid.empty() || netFindLootSlotByUid(r, uid) >= 0) return;
    const char* itemPtr = nullptr;
    if (!itemId.empty()) {
        InventoryItem it = createItemInstance(itemId.c_str());
        if (it.empty()) return;
        itemPtr = it.id;
    }
    if (kind == LootKind::item && !itemPtr) return;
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
    l.x = (int16_t)x;
    l.y = (int16_t)y;
    l.itemId = itemPtr;
    l.amount = (int16_t)amount;
    l.uses = (int16_t)uses;
    netSetLootUid(r, slot, uid.c_str());
}

static void netMarkLootCollected(RoomData& r, const std::string& uid) {
    if (uid.empty()) return;
    int slot = netFindLootSlotByUid(r, uid);
    if (slot >= 0) {
        r.loot[slot].collected = true;
        return;
    }
    netAddRemoteLoot(r, uid, LootKind::shard, 0, 0, "", 0, 0);
    slot = netFindLootSlotByUid(r, uid);
    if (slot >= 0) r.loot[slot].collected = true;
}

static int netCrateIndexAt(const RoomData& r, int tx, int ty) {
    int found = -1;
    forEachRoomCrate(r, [&](int i, int cx, int cy) {
        if (cx == tx && cy == ty) { found = i; return true; }
        return false;
    });
    return found;
}

static void netOnCrateBroken(RoomData& r, int cx, int cy) {
    if (!netActive()) return;
    char key[16];
    std::snprintf(key, sizeof(key), "%u,%u", (unsigned)(cx / TILE_SIZE) & 0xFFu, (unsigned)(cy / TILE_SIZE) & 0xFFu);
    NJson j = netInteractBase("crate", r.gx, r.gy);
    j.set("targetId", key);
    Net::g_net.broadcastInteract(j);
}

static void netBreakCrateByKey(RoomData& r, const std::string& key) {
    int tx = 0, ty = 0;
    if (std::sscanf(key.c_str(), "%d,%d", &tx, &ty) != 2) return;
    int idx = netCrateIndexAt(r, tx, ty);
    if (idx < 0 || (r.brokenCratesMask & (1u << idx))) return;
    r.brokenCratesMask |= (uint16_t)(1u << idx);
    if (&r == &curRoom()) {
        s_solidRoom = nullptr;
        buildRoomTilemap();
    }
}

static void netOnPuzzle(const RoomData& r, const char* part, int value) {
    if (!netActive()) return;
    NJson j = netInteractBase("puzzle", r.gx, r.gy);
    j.set("targetId", part);
    j.set("uses", value);
    Net::g_net.broadcastInteract(j);
}

static void netOnSecret(const RoomData& r, const char* what) {
    if (!netActive()) return;
    NJson j = netInteractBase("secret", r.gx, r.gy);
    j.set("targetId", what);
    Net::g_net.broadcastInteract(j);
}

// A teammate's puzzle progress. Values are the full state, so a missed step is repaired by the next one.
static void netApplyPuzzle(RoomData& r, const std::string& part, int value) {
    if (r.puzzleSolved) return;
    PuzzleLayout& p = r.puzzle;
    const bool here = &r == &curRoom();
    if (part == "solved") {
        for (int i = 0; i < p.plateCount; i++) p.plates[i].activated = true;
        for (int i = 0; i < p.lightCount; i++) p.lights[i].lit = true;
        markPuzzleSolved(r, "A teammate solved the puzzle!");
    } else if (part == "plates") {
        for (int i = 0; i < p.plateCount; i++) p.plates[i].activated = (value >> (p.plates[i].order - 1)) & 1;
        if (here && value == 0) s_plateHeld = plateAt(p, toInt(s_player.xFx), toInt(s_player.yFx));
    } else if (part == "lights") {
        for (int i = 0; i < p.lightCount; i++) p.lights[i].lit = (value >> (p.lights[i].gy * 3 + p.lights[i].gx)) & 1;
    } else if (part == "simon" && p.simonLen > 0) {
        p.simonProgress = (uint8_t)clampInt(value, 0, p.simonLen - 1);
    } else if (part == "simon_play") {
        if (here) playSimonSequence(r);
        else p.simonProgress = 0;
    }
}

static void netOnShopBuy(RoomData& r, int idx) {
    if (!netActive()) return;
    NJson j = netInteractBase("buy", r.gx, r.gy);
    j.set("uses", idx);
    Net::g_net.broadcastInteract(j);
}

static void netOnSpikeArmed(int idx) {
    if (!netActive()) return;
    RoomData& r = curRoom();
    NJson j = netInteractBase("spike", r.gx, r.gy);
    char key[8];
    std::snprintf(key, sizeof(key), "%d", idx);
    j.set("targetId", key);
    Net::g_net.broadcastInteract(j);
}

static void netOnBlockMoved(int idx, int ntx, int nty) {
    if (!netActive()) return;
    RoomData& r = curRoom();
    NJson j = netInteractBase("block", r.gx, r.gy);
    char key[8];
    std::snprintf(key, sizeof(key), "%s%d", r.type == RoomType::secret ? "sb" : "b", idx);
    j.set("targetId", key);
    j.set("x", ntx);
    j.set("y", nty);
    Net::g_net.broadcastInteract(j);
}

static void netOnBlocksReset() {
    if (!netActive()) return;
    RoomData& r = curRoom();
    Net::g_net.broadcastInteract(netInteractBase("block_reset", r.gx, r.gy));
}

static void netOnPillarUsed(RoomData& r, int idx) {
    if (!netActive()) return;
    NJson j = netInteractBase("pillar_use", r.gx, r.gy);
    j.set("uses", idx);
    Net::g_net.broadcastInteract(j);
}

static void netOnAnvilUsed(RoomData& r) {
    if (!netActive()) return;
    Net::g_net.broadcastInteract(netInteractBase("anvil_use", r.gx, r.gy));
}

// ---------------------------------------------------------------------------------------------
// Local player -> pstate
// ---------------------------------------------------------------------------------------------
static const char* netRarityName(Data::Rarity r) {
    switch (r) {
        case Data::Rarity::common: return "common";
        case Data::Rarity::uncommon: return "uncommon";
        case Data::Rarity::rare: return "rare";
        case Data::Rarity::super_rare: return "super_rare";
        default: return "secret";
    }
}

static NJson netItemJson(const InventoryItem& it, int slot) {
    if (it.empty()) return NJson();
    NJson j = NJson::object();
    char inst[40];
    std::snprintf(inst, sizeof(inst), "%s_ds_%d", it.id, slot);
    j.set("instanceId", inst);
    j.set("id", it.id);
    j.set("name", it.name ? it.name : it.id);
    j.set("category", it.category == ItemCategory::weapon ? "weapon" : it.category == ItemCategory::consumable ? "consumable" : "artifact");
    j.set("rarity", netRarityName(it.rarity));
    j.set("description", it.description ? it.description : "");
    j.set("uses", (int)it.uses);
    j.set("maxUses", (int)it.maxUses);
    j.set("iconKey", it.iconKey ? it.iconKey : "");
    return j;
}

static uint32_t netPalColor(uint8_t pal) {
    switch (pal) {
        case 3: return 0xFFC83C;
        case 4: return 0xC08CFF;
        case 5: return 0xA8FF50;
        case 6: return 0xFF47B6;
        case 12: return 0xFF5D8F;
        case 13: return 0x66FFD9;
        case 14: return 0xFFE066;
        case 15: return 0xC084FC;
        default: return 0xFFFFFF;
    }
}

static uint32_t netHash(const std::string& s) {
    uint32_t h = 2166136261u;
    for (char c : s) h = (h ^ (uint8_t)c) * 16777619u;
    return h;
}

// ---- shot looks: Phaser texture keys <-> DS sprites ----
static constexpr const char* kProjKeys[Assets::PROJ_COUNT] = {
    "particle_spark", "particle_star", "proj_arrow", "proj_gear", "proj_glob", "proj_lunar_chakram", "proj_needle", "proj_note_0",
    "proj_note_1", "proj_note_2", "proj_note_3", "proj_orb", "proj_shadow_wisp", "proj_shard", "proj_spore", "proj_star", "proj_void_bolt"
};

// The *Scan lookups, not the memoised finds: those cache by string address, which a received std::string reuses
static int16_t netSpriteFor(const std::string& key) {
    if (key.rfind("item_", 0) == 0) return (int16_t)(Assets::findItemIconScan(key) - Assets::PROJ_BASE);
    for (int i = 0; i < Assets::PROJ_COUNT; i++) {
        if (key == kProjKeys[i]) return (int16_t)i;
    }
    return (int16_t)(Assets::findProjSpriteScan("proj_orb") - Assets::PROJ_BASE);
}

static const char* netShotTexture(const Projectile& pr) {
    if (pr.isBomb) return "item_star_bomb";
    if (pr.projSpriteIdx >= 0 && pr.projSpriteIdx < Assets::PROJ_COUNT) return kProjKeys[pr.projSpriteIdx];
    const int cell = Assets::PROJ_BASE + pr.projSpriteIdx;
    if (cell == Assets::findItemIconScan("item_dream_reaper")) return "item_dream_reaper";
    if (cell == Assets::findItemIconScan("item_syringe")) return "item_syringe";
    return "proj_orb";
}

static void netPutShotLook(NJson& o, const Projectile& pr) {
    o.set("textureKey", netShotTexture(pr));
    const int scale = pr.smallScale ? 166 : pr.scale256;
    if (scale != 256) o.set("scale", std::round(scale / 2.56) / 100.0);
    const double spin = pr.boomerang ? 1.1 : (pr.starShatter || pr.isBomb) ? 0.6 : pr.spinQ / 1000.0;
    if (spin != 0) o.set("spinSpeed", spin);
    if (pr.rotToVel) o.set("rotateToVelocity", true);
}

static void netSetShotLook(Projectile& pr, const NJson& sp) {
    const std::string tex = sp.get("textureKey").asString("proj_orb");
    pr.projSpriteIdx = netSpriteFor(tex);
    pr.isBomb = tex == "item_star_bomb";
    const uint32_t color = (uint32_t)sp.get("color").asInt(0xffffff);
    pr.tint24 = color == 0xffffff ? 0 : color;
    pr.scale256 = (int16_t)std::lround(sp.get("scale").asNumber(1.0) * 256.0);
    pr.spinQ = (int16_t)std::lround(sp.get("spinSpeed").asNumber(0) * 1000.0); // Phaser deg/ms
    pr.rotToVel = sp.get("rotateToVelocity").asBool(false);
}

static void netOrientShot(Projectile& pr, int dtMs) {
    const int spin = pr.spinQ ? pr.spinQ : pr.boomerang ? 1100 : 0; // a locally replayed boomerang carries no spinQ
    if (spin) pr.angle = (int16_t)(pr.angle + (int)((int64_t)spin * dtMs * BRAD_FULL / 360000));
    else if (pr.rotToVel && (pr.vxFx || pr.vyFx)) pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
}

static NJson netBuildOwnShots() {
    NJson shots = NJson::array();
    int n = 0;
    for (auto& pr : s_projs) {
        if (!pr.active || !pr.fromPlayer || pr.netSynced || pr.visualOnly || n >= NET_MAX_SHOTS_IN_PSTATE) continue;
        if (!pr.netId) pr.netId = ++s_netProjSerial;
        char uid[32];
        std::snprintf(uid, sizeof(uid), "%.4s_%u", Net::g_net.localPeerId.c_str(), (unsigned)pr.netId);
        NJson o = NJson::object();
        o.set("uid", uid);
        o.set("gx", (int)s_player.gx);
        o.set("gy", (int)s_player.gy);
        o.set("x", toInt(pr.xFx));
        o.set("y", toInt(pr.yFx));
        o.set("vx", (int)((int64_t)pr.vxFx * 60 / FX_ONE));
        o.set("vy", (int)((int64_t)pr.vyFx * 60 / FX_ONE));
        o.set("color", (int)(pr.tint24 ? pr.tint24 : netPalColor(pr.pal)));
        o.set("fromPlayer", true);
        o.set("ownerId", Net::g_net.localPeerId);
        o.set("damage", std::max(1, (int)pr.damage / 4));
        netPutShotLook(o, pr);
        if (pr.isBomb) o.set("starBomb", true);
        shots.push(o);
        n++;
    }
    return shots;
}

static NJson netBuildPlayerState(float vx, float vy) {
    NJson j = NJson::object();
    j.set("id", Net::g_net.localPeerId);
    j.set("name", Net::g_net.localName);
    j.set("paletteId", Net::DS_PALETTE_ID);
    j.set("petId", NJson());
    j.set("gx", s_spectating ? s_bodyGx : (int)s_player.gx);
    j.set("gy", s_spectating ? s_bodyGy : (int)s_player.gy);
    if (s_spectating) { // the watched room, so lite senders feed it instead of the body's room
        j.set("vgx", (int)s_player.gx);
        j.set("vgy", (int)s_player.gy);
    }
    j.set("x", toInt(s_player.xFx));
    j.set("y", toInt(s_player.yFx));
    j.set("vx", (int)std::lround(vx));
    j.set("vy", (int)std::lround(vy));
    j.set("aimAngle", std::round((double)bradToRad(s_player.aimAngle) * 100.0) / 100.0);
    j.set("hp", (int)s_player.hp);
    j.set("maxHp", (int)s_player.maxHp);
    j.set("shield", (int)s_player.shield);
    j.set("stamina", (double)s_player.stamina / 100.0);
    j.set("maxStamina", (double)s_player.maxStamina / 100.0);
    j.set("shards", (int)s_player.shards);
    j.set("downed", s_player.downed);
    j.set("downedTimerMs", s_player.downed ? 20000 : 0);
    j.set("dodging", s_player.dodgeMs > 0);
    j.set("activeSlot", (int)s_player.activeSlot);
    NJson inv = NJson::array();
    for (int i = 0; i < MAX_INV_SLOTS; i++) inv.push(netItemJson(s_player.inventory[i], i));
    j.set("inventory", inv);
    NJson st = NJson::array();
    for (int i = 0; i < (int)Data::StatusEffectId::COUNT; i++) {
        const ActiveStatus& a = s_player.statuses[i];
        if (a.remainingMs <= 0) continue;
        NJson s = NJson::object();
        s.set("id", kNetStatusNames[i]);
        s.set("remainingMs", (int)a.remainingMs);
        s.set("isPositive", a.isPositive);
        st.push(s);
    }
    j.set("statusEffects", st);
    if (s_playerWindSlowMs > 0) j.set("chilled", true);
    j.set("inExitReady", false);
    const bool moving = vx * vx + vy * vy > 25.0f;
    j.set("animState", s_player.downed ? "downed" : s_player.dodgeMs > 0 ? "dodge" : moving ? "walk" : "idle");
    j.set("flipX", s_player.flipX);
    // Always listed, so peers drop the shots and skeletons that are gone
    j.set("projectiles", netBuildOwnShots());
    NJson skels = NJson::array(); // flat x, y pairs
    for (const auto& sk : s_skeletons) {
        if (!sk.active) continue;
        skels.push(toInt(sk.xFx));
        skels.push(toInt(sk.yFx));
    }
    j.set("skeletons", skels);
    return j;
}

static void netApplyPeerProjectiles(const std::string& peer, int gx, int gy, const NJson& list);

static void netApplyPlayerState(const NJson& st, const std::string& peer) {
    const Net::LobbyPlayer* lp = Net::g_net.findPlayer(peer);
    if (!lp || peer == Net::g_net.localPeerId) return;
    RemotePlayer& rp = s_remote[peer];
    rp.id = peer;
    rp.name = lp->name;
    const int gx = (int)st.get("gx").asInt(0), gy = (int)st.get("gy").asInt(0);
    if (gx != rp.gx || gy != rp.gy) { // entered another room: don't glide across it
        rp.placed = false;
        rp.nSkels = 0;
        rp.laserMs = rp.echoMs = 0;
        rp.prism.active = false;
    }
    rp.gx = gx;
    rp.gy = gy;
    rp.tx = (float)st.get("x").asNumber(88);
    rp.ty = (float)st.get("y").asNumber(88);
    rp.vx = (float)st.get("vx").asNumber(0);
    rp.vy = (float)st.get("vy").asNumber(0);
    const bool wasDowned = rp.downed;
    rp.downed = st.get("downed").asBool(false);
    rp.dodging = st.get("dodging").asBool(false);
    rp.flipX = st.get("flipX").asBool(false);
    const int prevHp = rp.hp, prevShield = rp.shield;
    rp.hp = (int)st.get("hp").asInt(16);
    rp.shield = (int)st.get("shield").asInt(0);
    // A hit a shield soaked up only lowers the shield
    if (rp.placed && !wasDowned && (rp.hp < prevHp || rp.shield < prevShield)) rp.hitFlashMs = 120;
    rp.maxHp = (int)st.get("maxHp").asInt(16);
    rp.sluggish = rp.burning = rp.acidBurning = rp.giant = rp.warded = false;
    rp.chilled = st.get("chilled").asBool(false);
    for (const NJson& s : st.get("statusEffects").items()) {
        if (s.get("remainingMs").asNumber(0) <= 0) continue;
        const std::string sid = s.get("id").asString("");
        if (sid == "sluggish") rp.sluggish = true;
        else if (sid == "burning") { rp.burning = true; rp.acidBurning = false; }
        else if (sid == "acid_burning") { rp.acidBurning = true; rp.burning = false; }
        else if (sid == "giant") rp.giant = true;
        else if (sid == "starward") rp.warded = true;
    }
    if (st.has("skeletons")) {
        const auto& sk = st.get("skeletons").items();
        const int n = std::min((int)sk.size() / 2, MAX_SKELETONS);
        for (int i = 0; i < n; i++) {
            rp.skTx[i] = (int16_t)sk[i * 2].asInt(0);
            rp.skTy[i] = (int16_t)sk[i * 2 + 1].asInt(0);
            if (i >= rp.nSkels) {
                rp.skX[i] = rp.skTx[i];
                rp.skY[i] = rp.skTy[i];
            }
        }
        rp.nSkels = (uint8_t)n;
    } else if (rp.gx != s_player.gx || rp.gy != s_player.gy) {
        rp.nSkels = 0;
    }
    rp.downedTimerMs = (int)st.get("downedTimerMs").asInt(0);
    rp.animState = st.get("animState").asString("idle") == "walk" ? 1 : 0;
    if (st.has("held")) {
        rp.heldItems = (int)st.get("held").asInt(0);
    } else if (st.has("inventory")) {
        rp.heldItems = 0;
        for (const NJson& it : st.get("inventory").items()) rp.heldItems += it.isObject() ? 1 : 0;
    }
    rp.lastRecvMs = netNowMs();
    if (!rp.placed) {
        rp.x = rp.tx;
        rp.y = rp.ty;
        rp.placed = true;
    }
    if (wasDowned && !rp.downed && rp.gx == s_player.gx && rp.gy == s_player.gy) spawnBurst((int)rp.x, (int)rp.y, 0x66ffd9, 12);
    // Lite states of players in other rooms carry no shots, which clears the ones drawn for them
    if (st.has("projectiles") || rp.gx != s_player.gx || rp.gy != s_player.gy) {
        netApplyPeerProjectiles(peer, gx, gy, st.get("projectiles"));
    }
}

// The shots a teammate listed in their pstate (weapons, items, anything). They adopt the copies replayed from the
// teammate's attack events (nearest shot of that teammate), so nothing is drawn twice.
static void netApplyPeerProjectiles(const std::string& peer, int gx, int gy, const NJson& list) {
    const uint32_t owner = netHash(peer);
    const bool inRoom = gx == s_player.gx && gy == s_player.gy;
    uint32_t seen[24];
    int nSeen = 0;
    if (inRoom) {
        for (const NJson& sp : list.items()) {
            if (nSeen >= 24) break;
            const uint32_t id = netHash(sp.get("uid").asString(""));
            seen[nSeen++] = id;
            const int x = (int)sp.get("x").asInt(0), y = (int)sp.get("y").asInt(0);
            const int vx = (int)sp.get("vx").asInt(0), vy = (int)sp.get("vy").asInt(0);
            Projectile* found = nullptr;
            for (auto& pr : s_projs) {
                if (pr.active && pr.visualOnly && pr.netSynced && pr.netOwner == owner && pr.netId == id) { found = &pr; break; }
            }
            if (!found) {
                int best = 72 * 72;
                for (auto& pr : s_projs) {
                    if (!pr.active || !pr.visualOnly || pr.netSynced || pr.netOwner != owner) continue;
                    const int d = iDistSq(toInt(pr.xFx) - x, toInt(pr.yFx) - y);
                    if (d < best) { best = d; found = &pr; }
                }
                if (found) {
                    found->netSynced = true;
                    found->netId = id;
                }
            }
            if (!found) {
                for (auto& pr : s_projs) {
                    if (pr.active) continue;
                    pr = Projectile{};
                    pr.active = true;
                    pr.fromPlayer = true;
                    pr.visualOnly = true;
                    pr.netSynced = true;
                    pr.netId = id;
                    pr.netOwner = owner;
                    pr.xFx = toFx(x);
                    pr.yFx = toFx(y);
                    pr.damage = 0;
                    netSetShotLook(pr, sp);
                    found = &pr;
                    break;
                }
            }
            if (!found) continue;
            found->netTxFx = toFx(x);
            found->netTyFx = toFx(y);
            found->vxFx = (fx32)(((int64_t)vx * FX_ONE) / 60);
            found->vyFx = (fx32)(((int64_t)vy * FX_ONE) / 60);
            found->lifeMs = 1000;
        }
    }
    for (auto& pr : s_projs) {
        if (!pr.active || !pr.visualOnly || !pr.netSynced || pr.netOwner != owner) continue;
        bool listed = false;
        for (int i = 0; i < nSeen; i++) listed = listed || seen[i] == pr.netId;
        if (listed) continue;
        if (pr.isBomb && inRoom) triggerStarBomb(toInt(pr.xFx), toInt(pr.yFx), false, true);
        pr.active = false;
    }
}

// ---------------------------------------------------------------------------------------------
// Enemies & projectiles
// ---------------------------------------------------------------------------------------------
static bool netPutEnemyStatus(NJson& o, const EnemySpawn& e) {
    bool any = false;
    auto put = [&](const char* key, int ms) {
        if (ms <= 0) return;
        o.set(key, ms);
        any = true;
    };
    put("slowedMs", e.slowMs);
    put("burningMs", e.burnMs);
    put("frostSlowMs", e.frostSlowMs);
    put("windSlowMs", e.windSlowMs);
    put("frozenMs", e.frozenMs);
    put("bubbledMs", e.bubbledMs);
    put("timeFrozenMs", e.timeFrozenMs);
    return any;
}

static void netApplyEnemyStatus(EnemySpawn& e, const NJson& s) {
    auto extend = [&](const char* key, int16_t& field) {
        const int v = (int)std::min<int64_t>(s.get(key).asInt(0), 32000);
        if (v > field) field = (int16_t)v;
    };
    extend("slowedMs", e.slowMs);
    extend("burningMs", e.burnMs);
    extend("frostSlowMs", e.frostSlowMs);
    extend("windSlowMs", e.windSlowMs);
    if (e.isBoss) return;
    const int16_t frozenBefore = e.frozenMs;
    extend("frozenMs", e.frozenMs);
    if (e.frozenMs > frozenBefore) e.iceHits = 0;
    extend("bubbledMs", e.bubbledMs);
    extend("timeFrozenMs", e.timeFrozenMs);
}

static void netEnemyMove(RoomData& r, EnemySpawn& e, int x, int y) {
    if (!netActive() || !e.uid[0] || netIsRoomAuthority()) return;
    NJson j = netInteractBase("enemy_move", r.gx, r.gy);
    j.set("targetId", e.uid);
    if (x >= 0) j.set("x", x);
    if (y >= 0) j.set("y", y);
    NJson status = NJson::object();
    if (netPutEnemyStatus(status, e)) j.set("status", status);
    Net::g_net.broadcastInteract(j);
}

static bool netRedirectEnemyDamage(RoomData& r, EnemySpawn& e, int dmgQ4, int knockAng) {
    if (!netActive() || !e.uid[0] || netIsRoomAuthority()) return false;
    e.hitFlashMs = 120;
    e.netHitGuardMs = 600;
    g_audio.playSfx(SfxId::hit);
    spawnBurst(e.x, e.y, 0xf49ac1, 4);
    NJson j = netInteractBase("enemy_hit", r.gx, r.gy);
    j.set("targetId", e.uid);
    j.set("uses", (double)dmgQ4 / 4.0);
    // Phaser's `x` is the knockback angle in radians
    if (knockAng >= 0) j.set("x", std::round((double)bradToRad(knockAng) * 1000.0) / 1000.0);
    NJson status = NJson::object();
    if (netPutEnemyStatus(status, e)) j.set("status", status);
    Net::g_net.broadcastInteract(j);
    return true;
}

static void netApplyEnemyHit(const NJson& ev) {
    const int gx = (int)ev.get("gx").asInt(-1), gy = (int)ev.get("gy").asInt(-1);
    RoomData* r = netRoomAt(gx, gy);
    if (!r) return;
    const std::string uid = ev.get("targetId").asString("");
    const int dmgQ4 = std::max(1, (int)std::lround(ev.get("uses").asNumber(1) * 4.0));
    EnemySpawn* e = netFindEnemy(*r, uid);
    if (!e || !e->alive) return;
    if (gx == s_player.gx && gy == s_player.gy && netIsRoomAuthority()) {
        netApplyEnemyStatus(*e, ev.get("status"));
        const double angle = ev.get("x").asNumber(10); // builds before this sent a pixel position: ignore those
        damageEnemy(*r, *e, dmgQ4, (int16_t)(std::fabs(angle) <= 6.3 ? radToBrad(angle) : -1));
    }
}

// What only the simulating peer knows of the enemies' attacks (Phaser rsync `fx`): boss beams / arm / thorns / rings, slime
static NJson netBuildBossFx(const RoomData& r) {
    NJson fx = NJson::object();
    const EnemySpawn* boss = nullptr;
    for (int i = 0; i < r.enemyCount; i++) {
        if (r.enemies[i].alive && r.enemies[i].isBoss) { boss = &r.enemies[i]; break; }
    }
    const int bi = boss ? bossIndexOf(*boss) : -1;
    const BossRt& b = s_bs;
    auto rad = [](int a) { return std::round((double)bradToRad(a) * 1000.0) / 1000.0; };
    auto triple = [](int a, int c, int d) {
        NJson o = NJson::array();
        o.push(NJson(a));
        o.push(NJson(c));
        o.push(NJson(d));
        return o;
    };
    if (bi == 4 && b.witchState != BBeam::idle) {
        NJson w = NJson::object();
        w.set("s", b.witchState == BBeam::telegraph ? 1 : 2);
        w.set("a", rad((int)(int16_t)(b.witchAngQ8 >> 8)));
        w.set("ex", b.witchEndX);
        w.set("ey", b.witchEndY);
        fx.set("w", w);
    } else if (bi == 5) {
        NJson th = NJson::array(), pu = NJson::array();
        for (const auto& t : b.thorns) {
            if (!t.active) continue;
            NJson o = triple(t.x, t.y, t.timerMs);
            o.push(NJson(t.erupted ? 1 : 0));
            th.push(o);
        }
        for (const auto& p : b.pulses) {
            if (p.active) pu.push(triple(p.x, p.y, p.radQ8 >> 8));
        }
        if (th.size() > 0 || pu.size() > 0 || b.tetherMs > 0) {
            NJson h = NJson::object();
            h.set("th", th);
            h.set("pu", pu);
            h.set("te", b.tetherMs > 0 ? 1 : 0);
            h.set("tx", toInt(s_player.xFx));
            h.set("ty", toInt(s_player.yFx));
            fx.set("h", h);
        }
    } else if (bi == 6 && (b.armState != BArm::idle || b.beamState != BBeam::idle)) {
        NJson n = NJson::object();
        n.set("as", (int)b.armState);
        n.set("aa", rad((int)b.armAng));
        n.set("al", b.armLenQ8 >> 8);
        n.set("bs", (int)b.beamState);
        n.set("ba", rad((int)(int16_t)(b.beamAngQ8 >> 8)));
        n.set("ex", b.beamEndX);
        n.set("ey", b.beamEndY);
        fx.set("n", n);
    }
    NJson sp = NJson::array();
    for (const auto& s : s_slimeSplatters) {
        if (!s.active) continue;
        NJson o = triple(s.x, s.y, s.fromEnemy ? 1 : 0);
        o.push(NJson((int)s.lifeMs));
        sp.push(o);
    }
    if (sp.size() > 0) fx.set("sp", sp);
    return fx;
}

static NJson netBuildRoomSync(RoomData& r) {
    NJson j = NJson::object();
    j.set("gx", (int)r.gx);
    j.set("gy", (int)r.gy);
    j.set("cleared", r.cleared);
    j.set("doorsLocked", r.doorsLocked);
    j.set("bossDefeated", r.bossDefeated);
    NJson en = NJson::array();
    for (int i = 0; i < r.enemyCount; i++) {
        const EnemySpawn& e = r.enemies[i];
        if (!e.alive || !e.uid[0]) continue;
        NJson o = NJson::object();
        o.set("uid", e.uid);
        o.set("x", toInt(e.xFx));
        o.set("y", toInt(e.yFx));
        o.set("vx", (int)(e.velXQ / FX_ONE));
        o.set("vy", (int)(e.velYQ / FX_ONE));
        o.set("hp", (double)e.hp / 4.0);
        o.set("alive", true);
        netPutEnemyStatus(o, e);
        if (!e.isBoss) {
            const auto* def = Data::findEnemy(e.defId);
            const uint32_t tn = enemyTintFor(e, def ? (int)(def - &Data::ENEMIES[0]) : -1);
            if (tn) o.set("tn", (int)tn);
        }
        en.push(o);
    }
    j.set("enemies", en);
    NJson pj = NJson::array();
    int n = 0;
    for (auto& pr : s_projs) {
        if (!pr.active || pr.fromPlayer || pr.netSynced || n >= 16) continue;
        NJson o = NJson::object();
        char uid[32];
        if (!pr.netId) pr.netId = ++s_netProjSerial;
        std::snprintf(uid, sizeof(uid), "%.4s_%u", Net::g_net.localPeerId.c_str(), (unsigned)pr.netId);
        o.set("uid", uid);
        o.set("gx", (int)r.gx);
        o.set("gy", (int)r.gy);
        o.set("x", toInt(pr.xFx));
        o.set("y", toInt(pr.yFx));
        o.set("vx", (int)((int64_t)pr.vxFx * 60 / FX_ONE));
        o.set("vy", (int)((int64_t)pr.vyFx * 60 / FX_ONE));
        o.set("color", (int)(pr.tint24 ? pr.tint24 : 0xffffff));
        o.set("fromPlayer", false);
        o.set("ownerId", "enemy");
        o.set("damage", (int)pr.damage);
        if (pr.burns) o.set("burns", true);
        netPutShotLook(o, pr);
        pj.push(o);
        n++;
    }
    j.set("projectiles", pj);
    const NJson fx = netBuildBossFx(r);
    if (fx.size() > 0) j.set("fx", fx);
    return j;
}

static void netApplyProjectiles(RoomData& r, const NJson& list) {
    uint32_t seen[24];
    int nSeen = 0;
    bool sounded = false;
    for (const NJson& sp : list.items()) {
        if (sp.get("fromPlayer").asBool(false)) continue;
        if ((int)sp.get("gx").asInt(r.gx) != r.gx || (int)sp.get("gy").asInt(r.gy) != r.gy) continue;
        if (sp.get("ownerId").asString("") == Net::g_net.localPeerId) continue;
        const uint32_t id = netHash(sp.get("uid").asString(""));
        if (nSeen < 24) seen[nSeen++] = id;
        const int x = (int)sp.get("x").asInt(0), y = (int)sp.get("y").asInt(0);
        const int vx = (int)sp.get("vx").asInt(0), vy = (int)sp.get("vy").asInt(0);
        Projectile* found = nullptr;
        for (auto& pr : s_projs) {
            if (pr.active && pr.netSynced && !pr.visualOnly && pr.netId == id) { found = &pr; break; }
        }
        if (!found) {
            for (auto& pr : s_projs) {
                if (pr.active) continue;
                pr = Projectile{};
                pr.active = true;
                pr.fromPlayer = false;
                pr.netSynced = true;
                pr.netId = id;
                pr.xFx = toFx(x);
                pr.yFx = toFx(y);
                pr.damage = (int16_t)std::max(1, (int)std::lround(sp.get("damage").asNumber(1)));
                pr.burns = sp.get("burns").asBool(false);
                netSetShotLook(pr, sp);
                if (!sounded) { g_audio.playSfx(SfxId::enemy_shoot); sounded = true; }
                found = &pr;
                break;
            }
        }
        if (!found) continue;
        found->netTxFx = toFx(x);
        found->netTyFx = toFx(y);
        found->vxFx = (fx32)(((int64_t)vx * FX_ONE) / 60);
        found->vyFx = (fx32)(((int64_t)vy * FX_ONE) / 60);
        found->lifeMs = 1000;
    }
    for (auto& pr : s_projs) {
        if (!pr.active || !pr.netSynced || pr.visualOnly) continue;
        bool listed = false;
        for (int i = 0; i < nSeen; i++) listed = listed || seen[i] == pr.netId;
        if (!listed) pr.active = false;
    }
}

static void netApplyEnemyList(RoomData& r, const NJson& list, bool current, bool detectHits = false) {
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        // Away from its room a boss is only listed once someone has fought it, and its defeat arrives as bossDefeated
        const bool awayBoss = e.isBoss && !current;
        if (!e.alive && !awayBoss) continue;
        const NJson* es = nullptr;
        for (const NJson& cand : list.items()) {
            if (cand.get("uid").asString() == e.uid) { es = &cand; break; }
        }
        if (!es || !es->get("alive").asBool(true) || es->get("hp").asNumber(1) <= 0) {
            if (awayBoss) continue;
            if (current) {
                spawnBurst(e.x, e.y, 0xffe066, 10);
                g_audio.playSfx(SfxId::hit);
            }
            e.alive = false;
            e.hp = 0;
            continue;
        }
        const int16_t newHp = (int16_t)std::lround(es->get("hp").asNumber(e.hp / 4.0) * 4.0);
        if (e.isBoss) {
            e.alive = true;
            r.bossFought = true;
        }
        if (detectHits && current) {
            if (newHp < (s_netSyncedHp[i] >= 0 ? s_netSyncedHp[i] : e.hp)) {
                e.hitFlashMs = 120;
                // The hit this player dealt already played its sound and particles
                if (e.netHitGuardMs <= 0) {
                    g_audio.playSfx(SfxId::hit);
                    spawnBurst(e.x, e.y, 0xf49ac1, 4);
                }
            }
            s_netSyncedHp[i] = newHp;
        }
        e.hp = newHp;
        e.netTint = (uint32_t)es->get("tn").asInt(0);
        netApplyEnemyStatus(e, *es);
        const int x = (int)es->get("x").asInt(e.x), y = (int)es->get("y").asInt(e.y);
        if (current) {
            // wsync positions carry no velocity and are older than the room feed: only use them if it has gone quiet
            if (detectHits || netNowMs() - s_netRsyncAt >= 500) {
                s_netTgtX[i] = x;
                s_netTgtY[i] = y;
                s_netVx[i] = (int16_t)es->get("vx").asInt(0);
                s_netVy[i] = (int16_t)es->get("vy").asInt(0);
                s_netTgtAt[i] = netNowMs();
                s_netTgtValid[i] = true;
            }
        } else {
            if (std::abs(x - e.x) > 2 || std::abs(y - e.y) > 2) r.engaged = true;
            e.x = (int16_t)x;
            e.y = (int16_t)y;
            e.xFx = toFx(x);
            e.yFx = toFx(y);
        }
    }
}

static void netClearBossFx() {
    BossRt& b = s_bs;
    b.witchState = BBeam::idle;
    for (auto& t : b.thorns) t.active = false;
    for (auto& p : b.pulses) p.active = false;
    b.tetherMs = 0;
    b.armState = BArm::idle;
    b.armLenQ8 = 0;
    b.beamState = BBeam::idle;
}

static void netApplyBossFx(const NJson& fx) {
    BossRt& b = s_bs;
    s_netBossFxAtMs = netNowMs();
    netClearBossFx();
    if (fx.has("w")) {
        const NJson& w = fx.get("w");
        b.witchState = w.get("s").asInt(1) == 1 ? BBeam::telegraph : BBeam::sweeping;
        b.witchAngQ8 = (int32_t)(int16_t)radToBrad(w.get("a").asNumber(0)) << 8;
        b.witchEndX = (int)w.get("ex").asInt(0);
        b.witchEndY = (int)w.get("ey").asInt(0);
    }
    if (fx.has("h")) {
        const NJson& h = fx.get("h");
        int n = 0;
        for (const NJson& t : h.get("th").items()) {
            if (n >= 8) break;
            BThorn& th = b.thorns[n++];
            th.active = true;
            th.x = (int16_t)t.at(0).asInt(0);
            th.y = (int16_t)t.at(1).asInt(0);
            th.timerMs = (int16_t)t.at(2).asInt(0);
            th.erupted = t.at(3).asInt(0) != 0;
            th.hit = false;
        }
        n = 0;
        for (const NJson& p : h.get("pu").items()) {
            if (n >= 4) break;
            BPulse& pu = b.pulses[n++];
            pu.active = true;
            pu.x = (int16_t)p.at(0).asInt(0);
            pu.y = (int16_t)p.at(1).asInt(0);
            pu.radQ8 = (int32_t)(p.at(2).asNumber(0) * 256.0);
            pu.hit = false;
        }
        b.tetherMs = h.get("te").asInt(0) ? 1 : 0;
        s_netTetherX = (int)h.get("tx").asInt(0);
        s_netTetherY = (int)h.get("ty").asInt(0);
    }
    if (fx.has("n")) {
        const NJson& n = fx.get("n");
        b.armState = (BArm)std::max<int64_t>(0, std::min<int64_t>(3, n.get("as").asInt(0)));
        b.armAng = (int16_t)radToBrad(n.get("aa").asNumber(0));
        b.armLenQ8 = (int)(n.get("al").asNumber(0) * 256.0);
        b.beamState = (BBeam)std::max<int64_t>(0, std::min<int64_t>(2, n.get("bs").asInt(0)));
        b.beamAngQ8 = (int32_t)(int16_t)radToBrad(n.get("ba").asNumber(0)) << 8;
        b.beamEndX = (int)n.get("ex").asInt(0);
        b.beamEndY = (int)n.get("ey").asInt(0);
    }
    for (const NJson& sp : fx.get("sp").items()) {
        const int x = (int)sp.at(0).asInt(0), y = (int)sp.at(1).asInt(0);
        const bool fromEnemy = sp.at(2).asInt(0) != 0;
        bool known = false;
        for (const auto& s : s_slimeSplatters) {
            known = known || (s.active && s.fromEnemy == fromEnemy && std::abs(s.x - x) < 4 && std::abs(s.y - y) < 4);
        }
        if (!known) spawnSlimeSplatter(x, y, fromEnemy);
    }
}

static void netBossFxDamage(const RoomData& r, int dt) {
    if (s_netBossHitCdMs > 0) s_netBossHitCdMs -= dt;
    if (s_player.downed) return;
    const EnemySpawn* boss = nullptr;
    for (int i = 0; i < r.enemyCount; i++) {
        if (r.enemies[i].alive && r.enemies[i].isBoss) { boss = &r.enemies[i]; break; }
    }
    if (!boss) return;
    const auto* bd = Data::findBoss(boss->defId);
    const int dmg = bd ? bossDamageOf(*bd) : 2;
    const BossRt& b = s_bs;
    const float px = (float)toInt(s_player.xFx), py = (float)toInt(s_player.yFx);
    auto segDist = [&](float x0, float y0, float x1, float y1) {
        const float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
        const float t = l2 > 0 ? std::min(1.0f, std::max(0.0f, ((px - x0) * dx + (py - y0) * dy) / l2)) : 0.0f;
        return std::hypot(px - (x0 + t * dx), py - (y0 + t * dy));
    };
    const int bi = bossIndexOf(*boss);
    if (bi == 4 && b.witchState == BBeam::sweeping && s_netBossHitCdMs <= 0 &&
        segDist((float)boss->x, (float)boss->y, (float)b.witchEndX, (float)b.witchEndY) < 9) {
        s_netBossHitCdMs = 450;
        damagePlayer(dmg);
    }
    if (bi == 6 && b.beamState == BBeam::sweeping && s_netBossHitCdMs <= 0 &&
        segDist((float)boss->x, (float)boss->y, (float)b.beamEndX, (float)b.beamEndY) < 9) {
        s_netBossHitCdMs = 450;
        damagePlayer(2);
    }
    if (bi == 5) {
        BossRt& mb = s_bs;
        for (auto& th : mb.thorns) {
            if (th.active && th.erupted && !th.hit && std::hypot(px - th.x, py - th.y) <= 14) {
                th.hit = true;
                damagePlayer(dmg);
            }
        }
        for (auto& p : mb.pulses) {
            if (p.active && !p.hit && s_player.dodgeMs <= 0 &&
                std::fabs(std::hypot(px - p.x, py - p.y) - (float)(p.radQ8 >> 8)) < 6) {
                p.hit = true;
                damagePlayer(std::max(1, dmg - 1));
            }
        }
    }
}

static void netApplyRoomState(RoomData& r, const NJson& s) {
    const bool current = (&r == &curRoom());
    const bool prevLocked = r.doorsLocked;
    const bool prevBoss = r.bossDefeated;
    if (current) s_netRsyncAt = netNowMs();
    r.cleared = s.get("cleared").asBool(r.cleared);
    r.doorsLocked = (s_floor.levelIndex == 6 && r.type == RoomType::boss) ? true : s.get("doorsLocked").asBool(r.doorsLocked);
    if (s.has("bossDefeated")) r.bossDefeated = s.get("bossDefeated").asBool(false);
    if (syncAnvilDoors()) {
        s_solidRoom = nullptr;
        buildRoomTilemap();
        redrawSubScreen();
    }
    netApplyEnemyList(r, s.get("enemies"), current, true);
    if (current) {
        if (s.has("projectiles")) netApplyProjectiles(r, s.get("projectiles"));
        if (s.has("fx")) netApplyBossFx(s.get("fx"));
        if (prevLocked != r.doorsLocked) {
            s_solidRoom = nullptr;
            buildRoomTilemap();
            redrawSubScreen();
            if (prevLocked) g_audio.playSfx(SfxId::unlock);
        }
        if (!prevBoss && r.bossDefeated) {
            if (s_floor.levelIndex == 6 && r.type == RoomType::boss) {
                for (int i = 0; i < r.enemyCount; i++) {
                    if (!r.enemies[i].alive) continue;
                    r.enemies[i].alive = false;
                    r.enemies[i].hp = 0;
                }
            }
            g_audio.playSfx(SfxId::boss_dead);
            bossLaughStop();
            g_audio.setMusicTrack(bossNormalTrack());
            s_solidRoom = nullptr;
            buildRoomTilemap();
            redrawSubScreen();
        }
    }
}

static int netUpdateFollowerEnemies(RoomData& r, int dt) {
    int alive = 0;
    s_eTimeMs += (uint32_t)dt;
    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    if (s_netContactCdMs > 0) s_netContactCdMs -= dt;
    const int64_t now = netNowMs();
    const int smooth = std::min(256, s_netFrameMs * 256 / 70); // ~70 ms time constant at any frame rate
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive) continue;
        alive++;
        if (enemyTickSpawnIn(e, dt)) continue;
        if (e.hitFlashMs > 0) e.hitFlashMs = (int16_t)std::max(0, e.hitFlashMs - dt);
        if (e.netHitGuardMs > 0) e.netHitGuardMs = (int16_t)std::max(0, e.netHitGuardMs - dt);
        if (e.burnMs > 0) e.burnMs = (int16_t)std::max(0, e.burnMs - dt);
        if (e.windSlowMs > 0) e.windSlowMs = (int16_t)std::max(0, e.windSlowMs - dt);
        if (e.frostSlowMs > 0) e.frostSlowMs = (int16_t)std::max(0, e.frostSlowMs - dt);
        if (e.frozenMs > 0) e.frozenMs = (int16_t)std::max(0, e.frozenMs - dt);
        if (e.bubbledMs > 0) e.bubbledMs = (int16_t)std::max(0, e.bubbledMs - dt);
        if (e.timeFrozenMs > 0) e.timeFrozenMs = (int16_t)std::max(0, e.timeFrozenMs - dt);
        if (e.slowMs > 0) e.slowMs = (int16_t)std::max(0, e.slowMs - dt);
        if (!s_netTgtValid[i]) {
            s_netTgtX[i] = toInt(e.xFx);
            s_netTgtY[i] = toInt(e.yFx);
            s_netVx[i] = s_netVy[i] = 0;
            s_netTgtAt[i] = now;
        }
        int tx = s_netTgtX[i], ty = s_netTgtY[i];
        if (e.frozenMs <= 0 && e.bubbledMs <= 0 && e.timeFrozenMs <= 0) { // predict where it is by now
            const int age = (int)std::min<int64_t>(now - s_netTgtAt[i], NET_PREDICT_MS);
            tx += s_netVx[i] * age / 1000;
            ty += s_netVy[i] * age / 1000;
        }
        const int dx = tx - toInt(e.xFx), dy = ty - toInt(e.yFx);
        if (std::abs(dx) > 48 || std::abs(dy) > 48) {
            e.xFx = toFx(tx);
            e.yFx = toFx(ty);
        } else {
            e.xFx += (fx32)(((int64_t)(toFx(tx) - e.xFx) * smooth) >> 8);
            e.yFx += (fx32)(((int64_t)(toFx(ty) - e.yFx) * smooth) >> 8);
        }
        if (dx != 0) e.flipX = dx < 0;
        e.x = (int16_t)toInt(e.xFx);
        e.y = (int16_t)toInt(e.yFx);
        const auto* def = Data::findEnemy(e.defId);
        if (!def || e.isBoss || s_player.downed || e.frozenMs > 0 || e.bubbledMs > 0 || e.timeFrozenMs > 0) continue;
        if (iDistSq(e.x - px, e.y - py) < 12 * 12 && s_netContactCdMs <= 0 && !hasStatus(s_player, StatusId::giant)) {
            s_netContactCdMs = 400;
            damagePlayer(enemyDamageOf(*def));
        }
    }
    if (netNowMs() - s_netBossFxAtMs > 600) netClearBossFx();
    netBossFxDamage(r, dt);
    return alive;
}

// The host's shots move on the real clock, so they keep pace with the host even when the DS drops frames
static void netUpdateSyncedProjectile(Projectile& pr) {
    const fx32 vx = (fx32)((int64_t)warpVel(pr.vxFx) * s_netFrameMs * 60 / 1000);
    const fx32 vy = (fx32)((int64_t)warpVel(pr.vyFx) * s_netFrameMs * 60 / 1000);
    const int smooth = std::min(256, s_netFrameMs * 256 / 100);
    const int x0 = toInt(pr.xFx), y0 = toInt(pr.yFx);
    pr.xFx += vx;
    pr.yFx += vy;
    pr.netTxFx += vx;
    pr.netTyFx += vy;
    pr.xFx += (fx32)(((int64_t)(pr.netTxFx - pr.xFx) * smooth) >> 8);
    pr.yFx += (fx32)(((int64_t)(pr.netTyFx - pr.yFx) * smooth) >> 8);
    netOrientShot(pr, warpDt(s_netFrameMs));
    if (s_player.downed) return;
    // Check halfway too: a long frame can carry a shot clean across the player
    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx), x1 = toInt(pr.xFx), y1 = toInt(pr.yFx);
    if (iDistSq(px - x1, py - y1) < 10 * 10 || iDistSq(px - (x0 + x1) / 2, py - (y0 + y1) / 2) < 10 * 10) {
        pr.active = false;
        damagePlayer(pr.damage, false, true);
    }
}

// A teammate's shot. Listed ones follow their reported position; replayed ones fly straight, bouncing off walls when they
// bounce, until they hit something. They never damage anything here.
static void netUpdateVisualProjectile(Projectile& pr, RoomData& r) {
    if (pr.netSynced) {
        const fx32 vx = (fx32)((int64_t)warpVel(pr.vxFx) * s_netFrameMs * 60 / 1000);
        const fx32 vy = (fx32)((int64_t)warpVel(pr.vyFx) * s_netFrameMs * 60 / 1000);
        const int smooth = std::min(256, s_netFrameMs * 256 / 100);
        pr.xFx += vx;
        pr.yFx += vy;
        pr.netTxFx += vx;
        pr.netTyFx += vy;
        pr.xFx += (fx32)(((int64_t)(pr.netTxFx - pr.xFx) * smooth) >> 8);
        pr.yFx += (fx32)(((int64_t)(pr.netTyFx - pr.yFx) * smooth) >> 8);
        netOrientShot(pr, warpDt(s_netFrameMs));
        return;
    }
    if (pr.boomerang) {
        pr.angle += 1668;
        if (!pr.returning && pr.lifeMs <= 600) { // boomerangs turn around halfway
            pr.returning = true;
            pr.vxFx = -pr.vxFx;
            pr.vyFx = -pr.vyFx;
        }
    } else if (pr.starShatter || pr.isBomb) {
        pr.angle += 910;
    }
    const fx32 nx = pr.xFx + warpVel(pr.vxFx), ny = pr.yFx + warpVel(pr.vyFx);
    auto solidAt = [&](fx32 x, fx32 y) { return wSolidAt(r, toInt(x), toInt(y)); };
    if (!solidAt(nx, ny) || (pr.boomerang && pr.returning)) {
        pr.xFx = nx;
        pr.yFx = ny;
    } else if (pr.isBomb) {
        triggerStarBomb(toInt(pr.xFx), toInt(pr.yFx), false, true);
        pr.active = false;
    } else if (pr.bounces > 0) {
        pr.bounces--;
        const bool bx = solidAt(nx, pr.yFx), by = solidAt(pr.xFx, ny);
        if (bx || !by) pr.vxFx = -pr.vxFx;
        if (by || !bx) pr.vyFx = -pr.vyFx;
        if (pr.rotToVel) pr.angle = fxAtan2(pr.vyFx, pr.vxFx);
    } else {
        spawnBurst(toInt(nx), toInt(ny), pr.tint24 ? pr.tint24 : 0xffffff, 3);
        pr.active = false;
        return;
    }
    // Stop at the first enemy the way the owner's shot would (boomerangs pass through)
    if (pr.boomerang) return;
    const int px = toInt(pr.xFx), py = toInt(pr.yFx);
    for (int i = 0; i < r.enemyCount; i++) {
        const EnemySpawn& e = r.enemies[i];
        const int rad = e.isBoss ? 18 : 11;
        if (e.alive && iDistSq(e.x - px, e.y - py) < rad * rad) {
            pr.active = false;
            return;
        }
    }
}

// The co-op syringe: heals the first teammate it reaches (their game applies the heal)
static bool netSyringeHit(const Projectile& pr, int healAmount) {
    const int px = toInt(pr.xFx), py = toInt(pr.yFx);
    for (auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (rp.downed || rp.gx != s_player.gx || rp.gy != s_player.gy || iDistSq((int)rp.x - px, (int)rp.y - py) >= 14 * 14) continue;
        NJson j = netInteractBase("heal", s_player.gx, s_player.gy);
        j.set("targetId", kv.first);
        j.set("amount", healAmount);
        Net::g_net.broadcastInteract(j);
        g_audio.playSfx(SfxId::heal);
        spawnBurst((int)rp.x, (int)rp.y, 0x66ffd9, 10);
        char msg[48];
        std::snprintf(msg, sizeof(msg), "Healed %.16s (+%d HP)!", rp.name.c_str(), healAmount);
        showToast(msg, Gfx::COL_MINT);
        return true;
    }
    return false;
}

// The syringe is only thrown when a living teammate shares the room; otherwise it heals its user
static bool netAllyInRoom() {
    if (!netActive()) return false;
    for (const auto& kv : s_remote) {
        if (!kv.second.downed && kv.second.gx == s_player.gx && kv.second.gy == s_player.gy) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Downed / revive / game over
// ---------------------------------------------------------------------------------------------
static bool netAnyAllyUp() {
    for (const auto& kv : s_remote) {
        if (!kv.second.downed) return true;
    }
    return false;
}

static void netEndRun(bool victory, bool announce) {
    if (s_mpEnding) return;
    s_mpEnding = true;
    s_runEnding = true;
    if (announce) {
        NJson j = netInteractBase("game_over", s_player.gx, s_player.gy);
        if (victory) j.set("itemId", "credits");
        Net::g_net.broadcastInteract(j);
    }
    g_audio.stopAllGameplayLoops();
    RunResult res{ victory, victory ? 7 : s_floor.levelIndex + 1, s_player.kills, s_player.runElapsedMs, (int)s_totalShards };
    res.levelsCompleted = victory ? 7 : s_floor.levelIndex;
    res.roomsCompleted = s_roomsCompletedPrior + countCompletedRooms(s_floor);
    g_scenes.finishMultiplayerRun(res);
}

static void netDropAllHeldItems() {
    int n = 0;
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        InventoryItem& it = s_player.inventory[i];
        if (it.empty()) continue;
        const int ox = (n % 2 == 0 ? -1 : 1) * (8 + 4 * n);
        spawnPersistentFloorItem(it.id, toInt(s_player.xFx) + ox, toInt(s_player.yFx) + 10, it.uses);
        it.clear();
        n++;
    }
}

// Returns true when the player went down instead of dying (co-op): the run ends only once every player is down
static bool netOnLocalZeroHp() {
    if (!netActive()) return false;
    s_player.hp = 0;
    s_player.hpQuarter = 0;
    // A downed player stops being the room authority, so leaving to spectate would no longer save the room
    if (netIsRoomAuthority()) saveRoomEnemyPositions(curRoom());
    s_player.downed = true;
    s_player.dodgeMs = 0;
    s_player.invulnMs = 0;
    if (!netAnyAllyUp()) {
        netEndRun(false, true);
        return true;
    }
    netDropAllHeldItems();
    s_shopOpen = s_mapExpanded = false;
    s_prompt[0] = '\0';
    g_audio.stopAllGameplayLoops();
    s_beamActive = false;
    // Cancel whatever the player was doing
    s_grapplePullMs = s_echoSlashDelayMs = s_frostShotDelayMs = 0;
    if (s_lanceMs > 0) endLanceCharge(false);
    for (auto& cb : s_cbSteps) cb.active = false;
    showToast("Downed! Await a revive", Gfx::COL_ROSE);
    redrawSubScreen();
    return true;
}

// Puts a room on screen for the downed player; the body (and its position) stays where it fell
static void netViewRoom(int gx, int gy) {
    RoomData* r = netRoomAt(gx, gy);
    if (!r) return;
    if (!s_spectating) {
        s_bodyGx = s_player.gx;
        s_bodyGy = s_player.gy;
    }
    s_spectating = gx != s_bodyGx || gy != s_bodyGy;
    r->visited = true; // whatever is happening there is under way: no spawn-in or boss intro
    enterRoomPx(gx, gy, toInt(s_player.xFx), toInt(s_player.yFx));
    Net::g_net.setView(gx, gy);
}

static void netStopSpectating() {
    s_spectateId.clear();
    if (s_spectating) netViewRoom(s_bodyGx, s_bodyGy);
}

// Left / right switch between teammates (standing ones first), following them from room to room
static void netUpdateSpectate() {
    std::vector<const std::string*> ids;
    int cur = -1;
    for (const auto& kv : s_remote) {
        if (!kv.second.placed) continue;
        if (kv.first == s_spectateId) cur = (int)ids.size();
        ids.push_back(&kv.first);
    }
    if (ids.empty()) return;
    const int n = (int)ids.size();
    if (cur < 0) {
        cur = 0;
        for (int i = 0; i < n; i++) {
            if (!s_remote[*ids[i]].downed) {
                cur = i;
                break;
            }
        }
    } else if (n > 1 && (g_input.down & (KEY_LEFT | KEY_RIGHT))) {
        cur = (cur + ((g_input.down & KEY_RIGHT) ? 1 : -1) + n) % n;
        g_audio.playSfx(SfxId::pickup);
    }
    s_spectateId = *ids[cur];
    const RemotePlayer& rp = s_remote[s_spectateId];
    if (rp.gx != s_player.gx || rp.gy != s_player.gy) netViewRoom(rp.gx, rp.gy);
}

// Big rooms: the camera follows the watched player
static void netSpectateFocus(int& x, int& y) {
    if (!netActive() || !s_player.downed) return;
    auto it = s_remote.find(s_spectateId);
    if (it == s_remote.end() || it->second.gx != s_player.gx || it->second.gy != s_player.gy) return;
    x = (int)it->second.x;
    y = (int)it->second.y;
}

static void netDrawSpectateBanner() {
    if (!netActive() || !s_player.downed) return;
    auto it = s_remote.find(s_spectateId);
    if (it == s_remote.end()) return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), s_remote.size() > 1 ? "< SPECTATING %.12s >" : "SPECTATING %.12s", it->second.name.c_str());
    Gfx::drawTextBoxed(false, (32 - (int)std::strlen(buf)) / 2, 22, buf, Gfx::COL_MINT);
}

static void netReviveSelf(int hp) {
    netStopSpectating();
    s_player.downed = false;
    s_player.hp = (int16_t)std::max(1, std::min((int)s_player.maxHp, hp));
    s_player.hpQuarter = 0;
    s_player.invulnMs = 1500;
    g_audio.playSfx(SfxId::heal);
    spawnBurst(toInt(s_player.xFx), toInt(s_player.yFx), 0x66ffd9, 12);
    showToast("Revived!", Gfx::COL_MINT);
    redrawSubScreen();
}

static bool netAnyAllyDown() {
    if (!netActive()) return false;
    for (const auto& kv : s_remote) {
        if (kv.second.downed) return true;
    }
    return false;
}

// Revives the teammate who has been down the longest (item / pillar / shrine / boss), or all of them (Necromancy Altar).
// amountHp < 0 restores half their hearts, 0 leaves it to the receiver. False when nobody is down.
static bool netReviveAlly(const char* itemId, int amountHp, bool all) {
    if (!netActive()) return false;
    std::string target;
    RemotePlayer* t = nullptr;
    for (auto& kv : s_remote) {
        if (kv.second.downed && (!t || kv.second.downedTimerMs < t->downedTimerMs)) {
            t = &kv.second;
            target = kv.first;
        }
    }
    if (!t) return false;
    NJson j = netInteractBase("revive", all ? s_player.gx : t->gx, all ? s_player.gy : t->gy);
    j.set("targetId", all ? std::string("all") : target);
    if (amountHp < 0) amountHp = std::max(1, t->maxHp / 2);
    if (amountHp > 0) j.set("amount", amountHp);
    j.set("itemId", itemId);
    Net::g_net.broadcastInteract(j);
    for (auto& kv : s_remote) {
        if (all || &kv.second == t) kv.second.downed = false; // until their next state says otherwise
    }
    g_audio.playSfx(SfxId::heal);
    return true;
}

static void netReviveLongestDownedOnBossDefeat() {
    if (!netActive()) return;
    if (s_player.downed) netReviveSelf(std::max(1, s_player.maxHp / 2));
    else if (netReviveAlly("boss_revive", -1, false)) showToast("A teammate was ripped from the earth!", Gfx::COL_MINT);
}

static int netCountRemoteHeldItems() {
    if (!netActive()) return 0;
    int n = 0;
    for (const auto& kv : s_remote) n += kv.second.heldItems;
    return n;
}

// Only the host takes the exit portal; the DS is never host
// The DS never hosts: once every living player is in the boss room, taking the exit portal asks the host to change the floor
static bool netMayAdvance() {
    if (!netActive()) return true;
    const RoomData& r = curRoom();
    for (const auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (!rp.downed && (rp.gx != r.gx || rp.gy != r.gy)) {
            showToast("Waiting for teammates in Boss Room!", Gfx::COL_YELLOW);
            return false;
        }
    }
    Net::g_net.broadcastInteract(netInteractBase("portal", r.gx, r.gy));
    return false;
}

static void netOnMirrorTurned(RoomData& r, int idx) {
    if (!netActive()) return;
    NJson j = netInteractBase("mirror", r.gx, r.gy);
    char key[8];
    std::snprintf(key, sizeof(key), "%s%d", r.type == RoomType::secret ? "sm" : "m", idx);
    j.set("targetId", key);
    j.set("uses", r.puzzle.mirrors[idx].slash ? 0 : 1);
    Net::g_net.broadcastInteract(j);
}

static void netOnBossSummon(RoomData& r) {
    if (netActive()) Net::g_net.broadcastInteract(netInteractBase("boss_summon", r.gx, r.gy));
}

// ---------------------------------------------------------------------------------------------
// Incoming interact / wsync
// ---------------------------------------------------------------------------------------------
static void netHandleInteract(const NJson& ev, const std::string&) {
    const std::string kind = ev.get("kind").asString("");
    const int gx = (int)ev.get("gx").asInt(-1), gy = (int)ev.get("gy").asInt(-1);
    const std::string target = ev.get("targetId").asString("");
    RoomData* r = netRoomAt(gx, gy);
    if (kind == "revive") {
        if ((target == Net::g_net.localPeerId || target == "all") && s_player.downed) netReviveSelf((int)ev.get("amount").asInt(4));
    } else if (kind == "heal") {
        if (target == Net::g_net.localPeerId && !s_player.downed) {
            healHp((int)ev.get("amount").asInt(3));
            g_audio.playSfx(SfxId::heal);
            showToast("Healed by a teammate!", Gfx::COL_MINT);
            redrawSubScreen();
        }
    } else if (kind == "drop" && r) {
        const std::string lk = ev.get("lootKind").asString("item");
        LootKind k = lk == "shard" ? LootKind::shard : lk == "heart" ? LootKind::heart : lk == "chest" ? LootKind::chest : LootKind::item;
        netAddRemoteLoot(*r, target, k, (int)ev.get("x").asInt(88), (int)ev.get("y").asInt(88),
                         ev.get("itemId").asString(""), (int)ev.get("amount").asInt(1), (int)ev.get("uses").asInt(0));
    } else if (kind == "pickup" && r) {
        netMarkLootCollected(*r, target);
    } else if (kind == "pillar_use" && r) {
        const int idx = (int)ev.get("uses").asInt(-1);
        if (idx >= 0 && idx < r->healingPillarCount) {
            r->healingPillars[idx].used = true;
            if (r == &curRoom()) buildRoomTilemap();
        }
    } else if (kind == "anvil_use" && r) {
        r->anvilUsed = true;
    } else if (kind == "buy" && r) {
        const int idx = (int)ev.get("uses").asInt(-1);
        if (idx >= 0 && idx < 3) r->shopStock[idx].sold = true;
        if (r == &curRoom()) redrawSubScreen();
    } else if (kind == "crate" && r) {
        netBreakCrateByKey(*r, target);
    } else if (kind == "spike" && r) {
        const int idx = std::atoi(target.c_str());
        if (r == &curRoom() && idx >= 0 && idx < s_wSpikeCount && s_wSpikes[idx].state == 0) {
            s_wSpikes[idx].state = 1;
            s_wSpikes[idx].standMs = 500;
        }
    } else if (kind == "block" && r) {
        size_t d = target.find_first_of("0123456789");
        const int idx = d == std::string::npos ? -1 : std::atoi(target.c_str() + d);
        PuzzleLayout& pz = r->puzzle;
        if (idx >= 0 && idx < pz.blockCount && ev.has("x") && ev.has("y")) {
            PuzzleBlock& b = pz.blocks[idx];
            if (r == &curRoom()) s_blockAnim[idx] = { (int16_t)(b.tx * 16 + 8), (int16_t)(b.ty * 16 + 8), 110 };
            b.tx = (int8_t)ev.get("x").asInt(b.tx);
            b.ty = (int8_t)ev.get("y").asInt(b.ty);
            if (r == &curRoom()) checkBlockPuzzleSolved(*r);
        }
    } else if (kind == "puzzle" && r) {
        netApplyPuzzle(*r, target, (int)ev.get("uses").asInt(0));
    } else if (kind == "secret" && r) {
        if (target == "found") {
            r->visited = true;
        } else if (!r->secretRevealed) {
            r->secretRevealed = true;
            if (r == &curRoom()) {
                s_solidRoom = nullptr;
                buildRoomTilemap();
                g_audio.playSfx(SfxId::unlock);
                showToast("Secret passage opened!", Gfx::COL_YELLOW);
            }
        }
        redrawSubScreen();
    } else if (kind == "gust") {
        if (s_floor.levelIndex == 1 && r == &curRoom()) worldApplyWindGust();
    } else if (kind == "block_reset" && r) {
        for (int i = 0; i < r->puzzle.blockCount; i++) {
            r->puzzle.blocks[i].tx = r->puzzle.blocks[i].initialTx;
            r->puzzle.blocks[i].ty = r->puzzle.blocks[i].initialTy;
            s_blockAnim[i].ms = 0;
        }
    } else if (kind == "enemy_hit") {
        netApplyEnemyHit(ev);
    } else if (kind == "enemy_move" && r) {
        EnemySpawn* e = (r == &curRoom() && netIsRoomAuthority()) ? netFindEnemy(*r, target) : nullptr;
        if (e && e->alive) {
            if (ev.has("x") && ev.has("y")) {
                placeEnemy(*e, clampInt((int)ev.get("x").asInt(e->x), 20, std::max(20, r->widthTiles * TILE_SIZE - 20)),
                           clampInt((int)ev.get("y").asInt(e->y), 20, std::max(20, r->heightTiles * TILE_SIZE - 20)));
            }
            netApplyEnemyStatus(*e, ev.get("status"));
        }
    } else if (kind == "mirror" && r) {
        size_t d = target.find_first_of("0123456789");
        const int idx = d == std::string::npos ? -1 : std::atoi(target.c_str() + d);
        if (idx >= 0 && idx < r->puzzle.mirrorCount) {
            r->puzzle.mirrors[idx].slash = ev.get("uses").asInt(0) == 0;
            if (r == &curRoom()) updateMirrorBeam(*r, true);
        }
    } else if (kind == "boss_summon" && r) {
        if (r == &curRoom() && r->type == RoomType::boss && r->nyarSummonPending && !s_bs.summoning && !r->bossDefeated) bossStartSummon(*r);
    } else if (kind == "game_over") {
        netEndRun(ev.get("itemId").asString("") == "credits", false);
    }
}

static void netChangeFloor(int levelIndex, uint32_t seed) {
    s_floorSerial++;
    s_spectating = false;
    s_spectateId.clear();
    s_roomsCompletedPrior += countCompletedRooms(s_floor);
    const int players = std::max(1, (int)Net::g_net.players.size());
    generateFloor(s_floor, levelIndex, seed, players);
    netAssignFloorLootUids();
    s_mpFloorSeed = seed;
    s_l7GateToastShown = false;
    bossOnNewFloor();
    for (auto& kv : s_remote) kv.second.placed = false;
    if (levelIndex == 6) enterRoomPx(s_floor.startGx, s_floor.startGy, 64, 72);
    else enterRoom(s_floor.startGx, s_floor.startGy, 5, 5);
    showFloorToast();
}

static void netApplyWorldSync(const NJson& sync) {
    const int level = (int)sync.get("levelIndex").asInt(s_floor.levelIndex);
    // A lite host sends the whole floor once per floor, so apply it after building the new floor too
    if (level != s_floor.levelIndex) netChangeFloor(level, (uint32_t)sync.get("floorSeed").asInt(s_mpFloorSeed));
    RoomData& cur = curRoom();
    const bool authHere = netIsRoomAuthority();
    for (const NJson& rs : sync.get("roomStates").items()) {
        RoomData* r = netRoomAt((int)rs.get("gx").asInt(-1), (int)rs.get("gy").asInt(-1));
        if (!r) continue;
        const bool current = (r == &cur);
        const bool selfAuth = current && authHere;
        const bool prevLocked = r->doorsLocked, prevSecret = r->secretRevealed;
        r->visited = r->visited || rs.get("visited").asBool(false);
        r->secretRevealed = r->secretRevealed || rs.get("secretRevealed").asBool(false);
        r->puzzleSolved = r->puzzleSolved || rs.get("puzzleSolved").asBool(false);
        r->anvilUsed = r->anvilUsed || rs.get("anvilUsed").asBool(false);
        if (!selfAuth) {
            r->cleared = rs.get("cleared").asBool(r->cleared);
            r->doorsLocked = (s_floor.levelIndex == 6 && r->type == RoomType::boss) ? true : rs.get("doorsLocked").asBool(r->doorsLocked);
            r->bossDefeated = rs.get("bossDefeated").asBool(r->bossDefeated);
        }
        for (const NJson& ck : rs.get("brokenCrates").items()) netBreakCrateByKey(*r, ck.asString());
        const NJson& sold = rs.get("shopSold");
        for (size_t i = 0; i < sold.size() && i < 3; i++) {
            if (sold.at(i).asBool(false)) r->shopStock[i].sold = true;
        }
        if (!selfAuth) netApplyEnemyList(*r, rs.get("enemies"), current);
        for (const NJson& ls : rs.get("loot").items()) {
            const std::string uid = ls.get("uid").asString("");
            int slot = netFindLootSlotByUid(*r, uid);
            if (slot >= 0) {
                if (ls.get("collected").asBool(false)) r->loot[slot].collected = true;
            } else if (!ls.get("collected").asBool(false)) {
                const std::string lk = ls.get("kind").asString("item");
                LootKind k = lk == "shard" ? LootKind::shard : lk == "heart" ? LootKind::heart : lk == "chest" ? LootKind::chest : LootKind::item;
                netAddRemoteLoot(*r, uid, k, (int)ls.get("x").asInt(88), (int)ls.get("y").asInt(88),
                                 ls.get("itemId").asString(""), (int)ls.get("amount").asInt(1), (int)ls.get("uses").asInt(0));
            } else {
                netMarkLootCollected(*r, uid);
            }
        }
        if (current && (prevLocked != r->doorsLocked || prevSecret != r->secretRevealed)) {
            s_solidRoom = nullptr;
            buildRoomTilemap();
            redrawSubScreen();
        }
    }
    if (syncAnvilDoors()) {
        s_solidRoom = nullptr;
        buildRoomTilemap();
    }
    if (sync.has("projectiles") && (int)sync.get("hostGx").asInt(-1) == cur.gx && (int)sync.get("hostGy").asInt(-1) == cur.gy) {
        netApplyProjectiles(cur, sync.get("projectiles"));
    }
}

// ---------------------------------------------------------------------------------------------
// Attacks and item effects (Phaser `attack` events): sent for the local player, replayed as visuals for teammates
// ---------------------------------------------------------------------------------------------
static NJson netAttackJson(const char* weaponId, int16_t angle) {
    NJson j = NJson::object();
    j.set("peerId", Net::g_net.localPeerId);
    j.set("gx", (int)s_player.gx);
    j.set("gy", (int)s_player.gy);
    j.set("x", toInt(s_player.xFx));
    j.set("y", toInt(s_player.yFx));
    j.set("angle", std::round((double)bradToRad(angle) * 1000.0) / 1000.0);
    j.set("weaponId", weaponId);
    return j;
}

static void netBroadcastAttack(const char* weaponId, int16_t angle) {
    if (netActive()) Net::g_net.broadcastAttack(netAttackJson(weaponId, angle));
}

// Flamethrower / beam have no discrete shot: the others get a short pulse every 100 ms while the button is held
static int64_t s_netHeldAt = 0;
static void netBroadcastHeldAttack(int) {
    if (!netActive() || netNowMs() - s_netHeldAt < 100) return;
    s_netHeldAt = netNowMs();
    netBroadcastAttack(s_player.inventory[s_player.activeSlot].id, s_player.aimAngle);
}

static void netBroadcastItemFx(const char* itemId, int x, int y, int tx, int ty, int roll) {
    if (!netActive()) return;
    NJson j = netAttackJson(itemId, s_player.aimAngle);
    if (x >= 0) j.set("x", x);
    if (y >= 0) j.set("y", y);
    if (tx >= 0) j.set("tx", tx);
    if (ty >= 0) j.set("ty", ty);
    if (roll >= 0) j.set("roll", roll);
    Net::g_net.broadcastAttack(j);
}

struct RemoteSlash {
    SlashFx fx;
    int x = 0, y = 0;
    int delayMs = 0;
    std::string peer;
};
static constexpr int MAX_REMOTE_SLASHES = 4;
static RemoteSlash s_remoteSlashes[MAX_REMOTE_SLASHES];

static void netAddRemoteSlash(const SlashFx& fx, int x, int y, const std::string& peer, int delayMs = 0) {
    RemoteSlash* slot = &s_remoteSlashes[0];
    for (auto& s : s_remoteSlashes) {
        if (s.fx.timerMs < slot->fx.timerMs) slot = &s;
    }
    slot->fx = fx;
    slot->x = x;
    slot->y = y;
    slot->delayMs = delayMs;
    slot->peer = peer;
}

static void netRenderRemoteSlashes(int camX, int camY) {
    if (!netActive()) return;
    for (const auto& s : s_remoteSlashes) {
        if (s.fx.timerMs <= 0 || s.delayMs > 0) continue;
        int x = s.x, y = s.y;
        auto it = s_remote.find(s.peer);
        if (it != s_remote.end() && it->second.placed) {
            x = (int)it->second.x;
            y = (int)it->second.y;
        }
        renderSlashFx(s.fx, x - camX, y - camY);
    }
}

// Where a teammate's Haunter's Eye beam stops: the first wall or enemy
static void netBeamEnd(const RoomData& r, const RemotePlayer& rp, int& ex, int& ey) {
    const int px = (int)rp.x, py = (int)rp.y;
    const fx32 c = fxCos(rp.laserAngle), s = fxSin(rp.laserAngle);
    for (int d = 8; d <= rp.laserRange; d += 4) {
        ex = px + toInt(c * d);
        ey = py + toInt(s * d);
        if (wSolidAt(r, ex, ey)) return;
        for (int i = 0; i < r.enemyCount; i++) {
            const auto& e = r.enemies[i];
            const int rad = e.isBoss ? 14 : 9;
            if (e.alive && iDistSq(e.x - ex, e.y - ey) < rad * rad) return;
        }
    }
}

static void netRenderRemoteFx(int camX, int camY) {
    if (!netActive()) return;
    for (const auto& cb : s_netCbSteps) wDrawTremorStep(cb, camX, camY);
    const RoomData& r = curRoom();
    int skBase = -1;
    for (const auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (!rp.placed || rp.gx != s_player.gx || rp.gy != s_player.gy) continue;
        const int px = (int)rp.x, py = (int)rp.y;
        for (int i = 0; i < rp.nSkels; i++) {
            const int x = (int)rp.skX[i] - camX, y = (int)rp.skY[i] - camY;
            if (x < -16 || x > 272 || y < -16 || y > 208) continue;
            if (skBase < 0) skBase = Assets::findEnemySprite("ally_skeleton");
            Gfx::g_renderer.drawTopEnemy(x, y, skBase, (s_frame >> 4) & 1, rp.skFlip[i], false);
        }
        if (rp.laserMs > 0 && !rp.downed) {
            int ex = px, ey = py;
            netBeamEnd(r, rp, ex, ey);
            wDrawLaser(px - camX, py - camY, ex - camX, ey - camY);
        }
        if (rp.prism.active) wDrawPrism(rp.prism, px, py, camX, camY);
        if (rp.echoMs > 0) wDrawEchoWaves(rp.echoX - camX, rp.echoY - camY, rp.echoAngle, 660 - rp.echoMs);
    }
}

// Advances a teammate's weapon effects and skeletons
static void netTickRemoteFx(RemotePlayer& rp, int dt, float k) {
    for (int i = 0; i < rp.nSkels; i++) {
        const float dx = rp.skTx[i] - rp.skX[i];
        if (std::fabs(dx) > 1.0f) rp.skFlip[i] = dx < 0;
        rp.skX[i] += dx * k;
        rp.skY[i] += (rp.skTy[i] - rp.skY[i]) * k;
    }
    if (rp.laserMs > 0) rp.laserMs -= s_netFrameMs;
    if (rp.echoMs > 0) rp.echoMs -= dt;
    PrismBeam& b = rp.prism;
    if (!b.active) return;
    if (b.chargeMs > 0) {
        b.chargeMs -= dt;
        return;
    }
    if ((b.activeMs -= dt) <= 0) b.active = false;
}

// A teammate used a consumable or item: show its visible effect (their game applies it). False for other ids.
static bool netReplayItemFx(const NJson& ev, const std::string& id, int x, int y, const std::string& peer) {
    const bool hasT = ev.has("tx") && ev.has("ty");
    const int tx = (int)ev.get("tx").asInt(x), ty = (int)ev.get("ty").asInt(y);
    const int roll = (int)ev.get("roll").asInt(-1);
    auto ring = [&](int ms, int r0, int r1) {
        s_chaosRingMs = s_chaosRingMaxMs = ms;
        s_chaosRingX = x;
        s_chaosRingY = y;
        s_chaosRingStartR = r0;
        s_chaosRingEndR = r1;
    };
    if (id == "heartdew_potion") { sfxHeal(); itemBurst(x, y, 0xff5d8f, 8); }
    else if (id == "fairy_dust") { sfxHeal(); itemBurst(x, y, 0x66ffd9, 6); }
    else if (id == "moonmilk") { sfxPickup(); itemBurst(x, y, 0x70f8ff, 6); }
    else if (id == "starlight_brew") { sfxHeal(); itemBurst(x, y, 0x6ef3ff, 10); }
    else if (id == "starlight_flask") { sfxHeal(); itemBurst(x, y, 0xffe066, 14); }
    else if (id == "firebreathing") { sfxHeal(); itemBurst(x, y, 0xff7a1a, 12); }
    else if (id == "everheart_elixir") { sfxHeal(); itemBurst(x, y, 0xff75c3, 12); }
    else if (id == "titan_shroom") { sfxUnlock(); itemBurst(x, y, 0xff9f1c, 14); }
    else if (id == "lucky_backpack") { sfxUnlock(); itemBurst(x, y, 0xffe066, 12); }
    else if (id == "gravity_jar") { sfxUnlock(); itemBurst(x, y, 0x7c3aed, 16); }
    else if (id == "pocket_watch") { s_timeWarpMs = 5000; sfxUnlock(); itemBurst(x, y, 0xffd275, 12); }
    else if (id == "chrono_hourglass") {
        sfxUnlock();
        const RoomData& r = curRoom();
        for (int i = 0; i < r.enemyCount; i++) {
            if (r.enemies[i].alive) itemBurst(r.enemies[i].x, r.enemies[i].y, 0x6ef3ff, 6);
        }
    } else if (id == "blink_scroll") {
        sfxPickup();
        itemBurst(x, y, 0xc084fc, 10);
        if (hasT) itemBurst(tx, ty, 0x6ef3ff, 12);
    } else if (id == "swap_orb") {
        sfxPickup();
        itemBurst(x, y, 0xf49ac1, 10);
        if (hasT) itemBurst(tx, ty, 0x6ef3ff, 10);
    } else if (id == "grappling_hook") {
        if (hasT) {
            s_grappleLineMs = 140;
            s_grappleX1 = x; s_grappleY1 = y;
            s_grappleX2 = tx; s_grappleY2 = ty;
            if (roll == 1) itemBurst(tx, ty, 0xcbd5e1, 6);
            g_audio.playSfx(SfxId::grapple_hit);
        }
    } else if (id == "meteor_whistle") {
        for (auto& m : s_meteors) {
            if (m.active) continue;
            m = { true, 0, 260, 0, (int16_t)x, (int16_t)y, true };
            break;
        }
    } else if (id == "decoy_plush") {
        for (int i = 0; i < MAX_DECOYS; i++) {
            if (s_decoys[i].active) continue;
            s_decoys[i] = { true, (int16_t)x, (int16_t)y, 2600, true };
            s_decoyAgeMs[i] = 0;
            break;
        }
        sfxPickup();
    } else if (id == "chaos_dice") {
        s_chaosDiceMs = 420;
        s_chaosDiceX = x;
        s_chaosDiceY = y;
        if (roll == 0) { ring(320, 10, 72); itemBurst(x, y, 0x66ffd9, 10); sfxHeal(); }
        else if (roll == 1) { ring(240, 6, 26); itemBurst(x, y, 0xffe066, 8); sfxShoot(); }
        else if (roll == 2) { ring(340, 8, 30); itemBurst(x, y, 0xff75c3, 12); itemBurst(x, y, 0xffe066, 6); sfxHeal(); }
        else if (roll == 3 && hasT) {
            s_chaosBoltX = tx; s_chaosBoltY = ty;
            s_chaosBoltMs = 240;
            itemBurst(tx, ty, 0x6ef3ff, 14);
            g_audio.playSfx(SfxId::explosion);
        }
    } else if (id == "tiny_comet") {
        auto it = s_remote.find(peer);
        if (it != s_remote.end()) { it->second.cometMs = 240; it->second.cometAccumMs = 20; }
    } else {
        return false;
    }
    return true;
}

// Phaser spawnWeaponAttack with isLocal = false: the swing / shot is replayed for show, the damage is theirs
static void netReplayRemoteAttack(const NJson& ev, const std::string& peer) {
    if ((int)ev.get("gx").asInt(-1) != s_player.gx || (int)ev.get("gy").asInt(-1) != s_player.gy) return;
    RoomData& r = curRoom();
    const int x = (int)ev.get("x").asInt(88), y = (int)ev.get("y").asInt(88);
    const int16_t ang = (int16_t)radToBrad(ev.get("angle").asNumber(0));
    const std::string id = ev.get("weaponId").asString("");
    const fx32 c = fxCos(ang), s = fxSin(ang);
    if (netReplayItemFx(ev, id, x, y, peer)) return;

    s_netVisualProj = true;
    s_netReplayOwner = netHash(peer);
    struct Reset { ~Reset() { s_netVisualProj = false; s_netReplayOwner = 0; } } reset;

    if (id == "syringe_shot") {
        g_audio.playSfx(SfxId::magic_shoot);
        wNewProj(toFx(x), toFx(y), ang, 240, 0, 1400, (int16_t)(Assets::findItemIcon("item_syringe") - Assets::PROJ_BASE));
        return;
    }
    SlashFx f;
    f.angle = ang;
    if (id == "unarmed") {
        g_audio.playSfx(SfxId::slash);
        f.timerMs = 150;
        f.range = 26;
        netAddRemoteSlash(f, x, y, peer);
        return;
    }
    const Data::WeaponDef* w = Data::findWeapon(id.c_str());
    if (!w) return;
    const WStyle st = w->style;
    const std::string_view wid(w->id);
    f.color = wColor24(w->color15);

    if (st == WStyle::lance_charge) {
        g_audio.playSfx(SfxId::stab);
        g_audio.playSfx(SfxId::dodge);
        spawnBurst(x, y, 0xc4a1ff, 8);
        f.timerMs = 240;
        f.lance = true;
        netAddRemoteSlash(f, x, y, peer);
        return;
    }
    if (st == WStyle::flamethrower) {
        const int reach = wRayReach(r, x, y, c, s, w->range, 4);
        for (int i = 0; i < 4; i++) {
            const int16_t a = (int16_t)(ang + wpRandRange(-1830, 1830)); // +/-0.2 rad
            const int travel = std::max(12, (reach * wpRandRange(75, 100)) / 100);
            wSpawnFlame(x + toInt(fxCos(a) * 8), y + toInt(fxSin(a) * 8), x + toInt(fxCos(a) * travel), y + toInt(fxSin(a) * travel),
                        wpRandRange(200, 310), (uint8_t)(i & 1), kFireColors[wpRand() & 3]);
        }
        return;
    }
    if (st == WStyle::beam_prism) { // held: keep the beam up while their attacks keep coming
        auto it = s_remote.find(peer);
        if (it == s_remote.end()) return;
        RemotePlayer& rp = it->second;
        if (rp.laserMs <= 0) g_audio.playSfx(SfxId::laser_powerup);
        rp.laserMs = NET_BEAM_HOLD_MS;
        rp.laserAngle = ang;
        rp.laserRange = (int16_t)w->range;
        return;
    }
    const bool melee = st == WStyle::melee_arc || st == WStyle::heavy_slam || st == WStyle::heavy_sword || st == WStyle::echo_blade ||
                       st == WStyle::whip_pull || st == WStyle::spin_flail || st == WStyle::honey_slam || st == WStyle::frost_blade ||
                       st == WStyle::venom_blade || st == WStyle::lightning_horn;
    if (melee) {
        const bool isFork = wid == "shadow_fork", isRapier = wid == "sun_rapier", isGlaive = wid == "crystal_glaive";
        const bool pierce = isFork || isRapier || isGlaive;
        const bool whip = st == WStyle::whip_pull;
        const bool astral = wid == "astral_greatsword";
        const bool swipe = wid == "crescent_katana" || wid == "vine_scythe" || wid == "frost_fang" || astral;
        const bool axe = wid == "obsidian_axe";
        if (whip) g_audio.playSfx(SfxId::whip);
        else if (pierce || st == WStyle::echo_blade) g_audio.playSfx(SfxId::stab);
        else if (st == WStyle::lightning_horn) g_audio.playSfx(SfxId::lightning);
        else if (st == WStyle::heavy_slam || st == WStyle::honey_slam) g_audio.playSfx(SfxId::heavy_slam);
        else g_audio.playSfx(SfxId::slash);
        f.timerMs = axe ? 220 : (swipe ? (astral ? 145 : 105) : ((whip || pierce) ? 180 : (st == WStyle::heavy_sword ? 220 : 150)));
        f.range = pierce ? wRayReach(r, x, y, c, s, w->range, 4) : w->range;
        f.is360 = st == WStyle::spin_flail;
        f.whip = whip;
        f.thrust = pierce;
        f.axe = axe;
        f.icon = (swipe || pierce || axe) ? w->iconKey : nullptr;
        if (pierce) f.thrustSpr = wProjSpr(isFork ? "proj_void_bolt" : (isGlaive ? "proj_shard" : "particle_spark"));
        netAddRemoteSlash(f, x, y, peer);
        if (st == WStyle::lightning_horn) wSpawnBolt(x, y, x + toInt(c * 40), y + toInt(s * 40));
        if (wid == "cloudbreaker") {
            triggerShake(110, 2);
            for (auto& cb : s_netCbSteps) cb.active = false;
            wCloudbreakerLayout(r, x, y, ang, s_netCbSteps, MAX_NET_CB_STEPS);
        }
        auto it = s_remote.find(peer);
        if (st == WStyle::echo_blade && it != s_remote.end()) { // sonic waves, then a second ghost swing
            RemotePlayer& rp = it->second;
            rp.echoMs = 660;
            rp.echoX = (int16_t)x;
            rp.echoY = (int16_t)y;
            rp.echoAngle = ang;
            SlashFx echo;
            echo.angle = ang;
            echo.timerMs = 140;
            echo.range = clampInt(w->range, 18, 64);
            echo.color = 0xc084fc;
            netAddRemoteSlash(echo, x, y, peer, 220);
        }
        return;
    }
    if (wid == "frost_needle") {
        g_audio.playSfx(SfxId::stab);
        const int reach = wRayReach(r, x, y, c, s, 32, 4);
        f.timerMs = 180;
        f.range = reach;
        f.thrust = true;
        f.icon = w->iconKey;
        netAddRemoteSlash(f, x, y, peer);
        const int tip = std::max(8, std::min(reach, 20) - 2);
        wNewProj(toFx(x + toInt(c * tip)), toFx(y + toInt(s * tip)), ang, w->projectileSpeed ? w->projectileSpeed : 220, 0, 1600,
                 wProjSpr("proj_orb"), 0xe0f2fe);
        return;
    }
    if (wid == "thunder_rod") {
        g_audio.playSfx(SfxId::lightning);
        const int len = wRayReach(r, x, y, c, s, w->range, 4);
        wSpawnBolt(x, y, x + toInt(c * len), y + toInt(s * len));
        spawnBurst(x + toInt(c * len), y + toInt(s * len), 0x6ef3ff, 5);
        return;
    }
    if (st == WStyle::necromancy_staff) { g_audio.playSfx(SfxId::necromancy); return; } // skeletons come in their pstate
    if (st == WStyle::prism_bounce) {
        g_audio.playSfx(SfxId::laser_powerup);
        auto it = s_remote.find(peer);
        if (it != s_remote.end()) it->second.prism = { true, 500, 250, ang, (int16_t)w->range, 0, 0, 0 };
        return;
    }

    // Every other weapon fires projectiles: reuse the local firing code from the teammate's position and aim
    const fx32 sx = s_player.xFx, sy = s_player.yFx;
    const int16_t sa = s_player.aimAngle;
    s_player.xFx = toFx(x);
    s_player.yFx = toFx(y);
    s_player.aimAngle = ang;
    wFireRanged(*w, 0, r);
    s_player.xFx = sx;
    s_player.yFx = sy;
    s_player.aimAngle = sa;
}

// ---------------------------------------------------------------------------------------------
// Setup / update / render
// ---------------------------------------------------------------------------------------------
static void netSetupCallbacks() {
    auto& n = Net::g_net;
    n.runActive = true;
    n.onChatMessage = [](const std::string& sender, const std::string& text) {
        char msg[64];
        std::snprintf(msg, sizeof(msg), "%.12s: %.40s", sender.c_str(), text.c_str());
        showToast(msg, Gfx::COL_SKY);
    };
    n.onLobbyUpdate = nullptr;
    n.onGameStart = nullptr;
    n.onPlayAgain = nullptr;
    n.onRemotePlayerState = [](const NJson& st, const std::string& peer) { netApplyPlayerState(st, peer); };
    n.onWorldSync = [](const NJson& sync) { netApplyWorldSync(sync); };
    n.onRoomSync = [](const NJson& sync, const std::string&) {
        RoomData* r = netRoomAt((int)sync.get("gx").asInt(-1), (int)sync.get("gy").asInt(-1));
        if (!r) return;
        if (r == &curRoom() && netIsRoomAuthority()) return;
        netApplyRoomState(*r, sync);
    };
    n.onRemoteAttack = [](const NJson& ev, const std::string& peer) { netReplayRemoteAttack(ev, peer); };
    n.onRemoteInteract = [](const NJson& ev, const std::string& from) { netHandleInteract(ev, from); };
    n.onPeerJoined = [](const std::string&, const Net::LobbyPlayer& info) {
        char msg[48];
        std::snprintf(msg, sizeof(msg), "%.16s joined!", info.name.c_str());
        showToast(msg, Gfx::COL_MINT);
    };
    n.onPeerLeft = [](const std::string& peerId, const Net::LobbyPlayer* leaving) {
        s_remote.erase(peerId);
        if (leaving) {
            char msg[48];
            std::snprintf(msg, sizeof(msg), "%.16s left", leaving->name.c_str());
            showToast(msg, Gfx::COL_YELLOW);
        }
    };
    n.onHostMigrated = [](const std::string& newHostId) {
        if (newHostId.empty()) {
            s_netHostLost = true;
            showToast("Host left - ending game", Gfx::COL_ROSE);
        } else {
            showToast("Host migrated", Gfx::COL_YELLOW);
        }
    };
    s_netSentAt = s_netRsyncSentAt = s_netFrameAt = s_netHeldAt = 0;
    s_netSentGx = s_netSentGy = -1;
    s_spectating = false;
    s_spectateId.clear();
    for (auto& s : s_remoteSlashes) s.fx.timerMs = 0;
    // Messages sent before these callbacks existed were lost: have the host send the whole floor again
    n.requestFullSync();
}

static void netUpdate(int dt) {
    if (!netActive()) return;
    if (s_netHostLost) {
        s_netHostLost = false;
        Net::g_net.disconnect();
        g_scenes.start(SceneId::coop);
        return;
    }
    const bool auth = netIsRoomAuthority();
    s_netFollowerView = !auth;
    if (auth != s_netWasAuthority) {
        s_netWasAuthority = auth;
        netResetTargets();
        if (auth) { // take over: stop showing the previous simulator's attacks
            netClearBossFx();
            for (auto& pr : s_projs) {
                if (pr.netSynced && !pr.visualOnly) pr.active = false;
            }
        }
    }
    // The game steps a fixed 16 ms per frame, so sending and prediction run on the real clock: at 12 fps a frame-based
    // timer would send (and move synced objects) at a fifth of the intended rate
    const int64_t now = netNowMs();
    s_netFrameMs = s_netFrameAt ? (int)std::min<int64_t>(now - s_netFrameAt, 100) : 16;
    s_netFrameAt = now;
    Net::g_net.setView(s_player.gx, s_player.gy);

    const bool moved = s_player.gx != s_netSentGx || s_player.gy != s_netSentGy || s_player.downed != s_netSentDowned;
    if (moved || now - s_netSentAt >= NET_PSTATE_INTERVAL_MS) {
        const float px = (float)toInt(s_player.xFx), py = (float)toInt(s_player.yFx);
        const int64_t elapsed = now - s_netSentAt;
        float vx = 0, vy = 0;
        if (!moved && elapsed > 0 && elapsed < 1000) {
            vx = (px - s_netLastX) * 1000.0f / (float)elapsed;
            vy = (py - s_netLastY) * 1000.0f / (float)elapsed;
        }
        s_netLastX = px;
        s_netLastY = py;
        s_netSentAt = now;
        s_netSentGx = s_player.gx;
        s_netSentGy = s_player.gy;
        s_netSentDowned = s_player.downed;
        Net::g_net.broadcastPlayerState(netBuildPlayerState(vx, vy));
    }

    if (auth && now - s_netRsyncSentAt >= NET_RSYNC_INTERVAL_MS) {
        s_netRsyncSentAt = now;
        Net::g_net.broadcastRoomSync(netBuildRoomSync(curRoom()));
    }

    // Move remote players toward where they should be by now
    const float k = std::min(1.0f, (float)s_netFrameMs / 70.0f);
    for (auto it = s_remote.begin(); it != s_remote.end();) {
        if (!Net::g_net.findPlayer(it->first)) it = s_remote.erase(it);
        else ++it;
    }
    for (auto& kv : s_remote) {
        RemotePlayer& rp = kv.second;
        if (rp.hitFlashMs > 0) rp.hitFlashMs = std::max(0, rp.hitFlashMs - dt);
        if (!rp.placed || now - rp.lastRecvMs > 12000) continue;
        const float age = rp.downed ? 0.0f : (float)std::min<int64_t>(now - rp.lastRecvMs, NET_PREDICT_MS) / 1000.0f;
        const float dx = rp.tx + rp.vx * age - rp.x, dy = rp.ty + rp.vy * age - rp.y;
        if (dx * dx + dy * dy > 48.0f * 48.0f) {
            rp.x += dx;
            rp.y += dy;
        } else {
            rp.x += dx * k;
            rp.y += dy * k;
        }
        const bool here = rp.gx == s_player.gx && rp.gy == s_player.gy;
        if (here) netTickRemoteFx(rp, dt, k);
        if (here && !rp.downed && (rp.burning || rp.acidBurning) && (rp.burnFxMs += dt) >= 85) {
            rp.burnFxMs = 0;
            spawnPlayerBurnParticles((int)rp.x, (int)rp.y, 1, rp.acidBurning);
        }
        if (rp.cometMs > 0) {
            rp.cometMs -= dt;
            rp.cometAccumMs += dt;
            while (rp.cometAccumMs >= 20) {
                rp.cometAccumMs -= 20;
                if (!here) continue;
                for (auto& cn : s_cometNodes) {
                    if (cn.active) continue;
                    cn = { true, (int16_t)rp.x, (int16_t)rp.y, 1100, 0xFFFFFFFFu }; // hitMask set: shown only
                    break;
                }
            }
        }
    }
    for (auto& s : s_remoteSlashes) {
        if (s.delayMs > 0) s.delayMs -= dt;
        else if (s.fx.timerMs > 0) s.fx.timerMs -= dt;
    }
    for (auto& cb : s_netCbSteps) {
        if (!cb.active) continue;
        if (cb.lifeMs > 0) {
            if ((cb.lifeMs -= dt) <= 0) cb.active = false;
        } else if ((cb.delayMs -= dt) <= 0) {
            cb.lifeMs = 280;
        }
    }
}

// Visual timers that the skipped frame would otherwise advance (shake, swings, item effects)
static void netTickDownedFx(int dt) {
    if (s_shakeMs > 0 && (s_shakeMs -= dt) <= 0) s_shakeMs = s_shakeMag = 0;
    for (int* ms : { &s_slashTimerMs, &s_boltMs, &s_chaosDiceMs, &s_chaosRingMs, &s_chaosBoltMs, &s_grappleLineMs, &s_voidRiftMs, &s_echoWaveTimerMs }) {
        if (*ms > 0) *ms -= dt;
    }
    for (auto& fx : s_bombFx) {
        if (fx.active && (fx.ageMs += dt) >= 480) fx.active = false;
    }
    for (auto& d : s_decoys) {
        if (d.active && (d.timerMs -= dt) <= 0) {
            d.active = false;
            triggerStarBomb(d.x, d.y, false, d.visual);
        }
    }
    for (auto& m : s_meteors) {
        if (!m.active) continue;
        if (m.blazeMs > 0) {
            if ((m.blazeMs -= dt) <= 0) m.active = false;
        } else if (m.fallMs <= 0) {
            m.active = false; // this player's own, not yet falling
        } else if ((m.fallMs -= dt) <= 0) {
            m.fallMs = 0;
            m.blazeMs = 440;
            g_audio.playSfx(SfxId::meteor_crash);
        }
    }
    for (auto& s : s_slimeSplatters) {
        if (s.active && (s.lifeMs -= warpDt(dt)) <= 0) s.active = false;
    }
}

// Runs instead of the normal frame while the local player is down. Returns true when the frame is consumed.
static bool netDownedFrame(int dt) {
    if (!netActive() || !s_player.downed) return false;
    netUpdate(dt);
    if (!netActive() || s_mpEnding) return true;
    if (!netAnyAllyUp()) {
        netEndRun(false, true);
        return true;
    }
    netUpdateSpectate();
    if (s_toastMs > 0) s_toastMs -= dt;
    if (s_playerHitFlashMs > 0) s_playerHitFlashMs -= dt;
    if (s_timeWarpMs > 0) s_timeWarpMs = std::max(0, s_timeWarpMs - dt);
    // Teammates' attacks, shots already in flight and the room's enemies keep playing
    RoomData& r = curRoom();
    netTickDownedFx(dt);
    worldUpdateWeather(warpDt(dt));
    wUpdateTimers(r);
    updateParticles(dt);
    const int pdt = warpDt(dt);
    for (auto& pr : s_projs) {
        if (!pr.active) continue;
        pr.lifeMs -= pdt;
        if (pr.lifeMs <= 0) pr.active = false;
        else if (pr.visualOnly) netUpdateVisualProjectile(pr, r);
        else if (pr.netSynced) netUpdateSyncedProjectile(pr);
        else pr.active = false; // this player's own shots stop with them
    }
    if (!netIsRoomAuthority()) netUpdateFollowerEnemies(r, pdt);
    return true;
}

static void netDrawRemotePlayers(int camX, int camY) {
    if (!netActive()) return;
    for (const auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (!rp.placed || rp.gx != s_player.gx || rp.gy != s_player.gy) continue;
        const int sx = (int)rp.x - camX;
        const int sy = (int)rp.y - camY;
        if (sx < -24 || sx > 280 || sy < -24 || sy > 216) continue;
        // Same colours, in the same order, as the local player's
        const uint32_t tint = rp.downed ? 0x64748b : rp.acidBurning ? 0xc3f58a : rp.burning ? 0xffbe85 : rp.chilled ? 0x7dd3fc : rp.sluggish ? 0x55ff88 : 0;
        Gfx::g_renderer.setPlayerTintRgb(tint);
        int frame = rp.downed ? 5 : rp.dodging ? 4 : (rp.animState == 1 ? (((s_frame / 10) & 1) ? 2 : 3) : ((s_frame / 22) & 1));
        Gfx::g_renderer.drawTopPlayer(sx, sy, frame, rp.flipX, rp.hitFlashMs > 0, rp.giant && !rp.downed);
        if (rp.warded && !rp.downed) Gfx::g_renderer.drawTopWardRing(sx, sy);
    }
    Gfx::g_renderer.setPlayerTintRgb(0);
}
