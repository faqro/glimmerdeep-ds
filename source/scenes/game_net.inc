// Co-op multiplayer of the DS game scene (included by game_scene.cpp).
//
// Wire-compatible with the Phaser version (GameScene.ts / MultiplayerSystem.ts) and the console ports through Wiistero:
//   pstate  every 180 ms    the local player
//   rsync   every 200 ms    room authority state (DS only runs AI if no non-DS peer is alive in the room)
//   wsync   (host -> DS)    floor state; different levelIndex switches floors
//   attack / interact       discrete events (drop, pickup, crate, buy, spike, block, pillar, anvil, enemy_hit, revive, game_over)
// The DS asks for the lite feed (net/lite_feed.hpp): no attacks, rooms it is not in at most 1/s and only when changed.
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
    std::string id, name, paletteId;
    int gx = 0, gy = 0;
    float tx = 0, ty = 0, vx = 0, vy = 0;
    float x = 0, y = 0;
    bool downed = false, dodging = false, flipX = false, placed = false;
    int hp = 16, maxHp = 16;
    int animState = 0;
    int downedTimerMs = 0;
    int hitFlashMs = 0;
    bool sluggish = false, burning = false, acidBurning = false, giant = false;
    uint32_t tint = 0xFFFFFF;
    int64_t lastRecvMs = 0;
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
static bool s_netWasAuthority = false;
static bool s_mpEnding = false;
static bool s_netHostLost = false;
static int s_netContactCdMs = 0;
static int64_t s_netBossFxAtMs = 0;
static int s_netBossHitCdMs = 0;
static int s_netTetherX = 0, s_netTetherY = 0;

// DS send cadence (real time) and how far received motion is predicted ahead
static constexpr int NET_PSTATE_INTERVAL_MS = 180;
static constexpr int NET_RSYNC_INTERVAL_MS = 200;
static constexpr int NET_PREDICT_MS = 250;
static constexpr int NET_MAX_SHOTS_IN_PSTATE = 8;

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
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = s_floor.rooms[y][x];
            if (!r.exists) continue;
            for (int i = 0; i < r.lootCount; i++) {
                char buf[24];
                if (r.loot[i].kind == LootKind::chest) std::snprintf(buf, sizeof(buf), "chest_%d_%d", x, y);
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

static NJson netBuildOwnShots() {
    NJson shots = NJson::array();
    int n = 0;
    for (auto& pr : s_projs) {
        if (!pr.active || !pr.fromPlayer || pr.netSynced || n >= NET_MAX_SHOTS_IN_PSTATE) continue;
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
    j.set("paletteId", Net::g_net.localPaletteId);
    j.set("petId", NJson());
    j.set("gx", (int)s_player.gx);
    j.set("gy", (int)s_player.gy);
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
    j.set("inExitReady", false);
    const bool moving = vx * vx + vy * vy > 25.0f;
    j.set("animState", s_player.downed ? "downed" : s_player.dodgeMs > 0 ? "dodge" : moving ? "walk" : "idle");
    j.set("flipX", s_player.flipX);
    NJson shots = netBuildOwnShots();
    if (shots.size() > 0) j.set("projectiles", shots);
    return j;
}

static void netApplyPlayerState(const NJson& st, const std::string& peer) {
    const Net::LobbyPlayer* lp = Net::g_net.findPlayer(peer);
    if (!lp || peer == Net::g_net.localPeerId) return;
    RemotePlayer& rp = s_remote[peer];
    rp.id = peer;
    rp.name = lp->name;
    rp.paletteId = lp->paletteId;
    rp.tint = Net::paletteTint(lp->paletteId);
    const int gx = (int)st.get("gx").asInt(0), gy = (int)st.get("gy").asInt(0);
    if (gx != rp.gx || gy != rp.gy) rp.placed = false; // entered another room: don't glide across it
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
    const int prevHp = rp.hp;
    rp.hp = (int)st.get("hp").asInt(16);
    if (rp.placed && !wasDowned && rp.hp < prevHp) rp.hitFlashMs = 120;
    rp.maxHp = (int)st.get("maxHp").asInt(16);
    rp.sluggish = rp.burning = rp.acidBurning = rp.giant = false;
    for (const NJson& s : st.get("statusEffects").items()) {
        if (s.get("remainingMs").asNumber(0) <= 0) continue;
        const std::string sid = s.get("id").asString("");
        if (sid == "sluggish") rp.sluggish = true;
        else if (sid == "burning") { rp.burning = true; rp.acidBurning = false; }
        else if (sid == "acid_burning") { rp.acidBurning = true; rp.burning = false; }
        else if (sid == "giant") rp.giant = true;
    }
    rp.downedTimerMs = (int)st.get("downedTimerMs").asInt(0);
    rp.animState = st.get("animState").asString("idle") == "walk" ? 1 : 0;
    rp.lastRecvMs = netNowMs();
    if (!rp.placed) {
        rp.x = rp.tx;
        rp.y = rp.ty;
        rp.placed = true;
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

static bool netRedirectEnemyDamage(RoomData& r, EnemySpawn& e, int dmgQ4) {
    if (!netActive() || !e.uid[0] || netIsRoomAuthority()) return false;
    e.hitFlashMs = 120;
    e.netHitGuardMs = 600;
    NJson j = netInteractBase("enemy_hit", r.gx, r.gy);
    j.set("targetId", e.uid);
    j.set("uses", (double)dmgQ4 / 4.0);
    j.set("x", toInt(s_player.xFx));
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
        damageEnemy(*r, *e, dmgQ4);
    }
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
        o.set("hp", (double)e.hp / 4.0);
        o.set("alive", true);
        netPutEnemyStatus(o, e);
        en.push(o);
    }
    j.set("enemies", en);
    NJson pj = NJson::array();
    int n = 0;
    for (const auto& pr : s_projs) {
        if (!pr.active || pr.fromPlayer || pr.netSynced || n >= 16) continue;
        NJson o = NJson::object();
        char uid[32];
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
        pj.push(o);
        n++;
    }
    j.set("projectiles", pj);
    return j;
}

static void netApplyProjectiles(RoomData& r, const NJson& list) {
    uint32_t seen[20];
    int nSeen = 0;
    const int orbIdx = (int)(Assets::findProjSprite("proj_orb") - Assets::PROJ_BASE);
    for (const NJson& sp : list.items()) {
        if (sp.get("fromPlayer").asBool(false)) continue;
        if ((int)sp.get("gx").asInt(r.gx) != r.gx || (int)sp.get("gy").asInt(r.gy) != r.gy) continue;
        if (sp.get("ownerId").asString("") == Net::g_net.localPeerId) continue;
        const std::string uid = sp.get("uid").asString("");
        uint32_t id = 2166136261u;
        for (char c : uid) id = (id ^ (uint8_t)c) * 16777619u;
        if (nSeen < 20) seen[nSeen++] = id;
        const int x = (int)sp.get("x").asInt(0), y = (int)sp.get("y").asInt(0);
        const int vx = (int)sp.get("vx").asInt(0), vy = (int)sp.get("vy").asInt(0);
        Projectile* found = nullptr;
        for (auto& pr : s_projs) {
            if (pr.active && pr.netSynced && pr.netId == id) { found = &pr; break; }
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
                pr.tint24 = (uint32_t)sp.get("color").asInt(0xffffff);
                const std::string tex = sp.get("textureKey").asString("proj_orb");
                const int sIdx = Assets::findProjSprite(tex.c_str());
                pr.projSpriteIdx = sIdx >= Assets::PROJ_BASE ? (sIdx - Assets::PROJ_BASE) : orbIdx;
                pr.scale256 = (int16_t)std::lround(sp.get("scale").asNumber(1.0) * 256.0);
                pr.rotToVel = sp.get("rotateToVelocity").asBool(false);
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
        if (!pr.active || !pr.netSynced) continue;
        bool listed = false;
        for (int i = 0; i < nSeen; i++) listed = listed || seen[i] == pr.netId;
        if (!listed) pr.active = false;
    }
}

static void netApplyEnemyList(RoomData& r, const NJson& list, bool current, bool detectHits = false) {
    for (int i = 0; i < r.enemyCount; i++) {
        EnemySpawn& e = r.enemies[i];
        if (!e.alive) continue;
        const NJson* es = nullptr;
        for (const NJson& cand : list.items()) {
            if (cand.get("uid").asString() == e.uid) { es = &cand; break; }
        }
        if (!es || !es->get("alive").asBool(true) || es->get("hp").asNumber(1) <= 0) {
            e.alive = false;
            e.hp = 0;
            continue;
        }
        const int16_t newHp = (int16_t)std::lround(es->get("hp").asNumber(e.hp / 4.0) * 4.0);
        if (detectHits && current) {
            if (newHp < (s_netSyncedHp[i] >= 0 ? s_netSyncedHp[i] : e.hp)) {
                e.hitFlashMs = 120;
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
        }
        if (!prevBoss && r.bossDefeated) {
            if (s_floor.levelIndex == 6 && r.type == RoomType::boss) {
                for (int i = 0; i < r.enemyCount; i++) {
                    if (!r.enemies[i].alive) continue;
                    r.enemies[i].alive = false;
                    r.enemies[i].hp = 0;
                }
            }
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
    if (s_player.downed) return;
    // Check halfway too: a long frame can carry a shot clean across the player
    const int px = toInt(s_player.xFx), py = toInt(s_player.yFx), x1 = toInt(pr.xFx), y1 = toInt(pr.yFx);
    if (iDistSq(px - x1, py - y1) < 10 * 10 || iDistSq(px - (x0 + x1) / 2, py - (y0 + y1) / 2) < 10 * 10) {
        pr.active = false;
        damagePlayer(pr.damage, false, true);
    }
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
    RunResult res{ victory, victory ? 7 : s_floor.levelIndex + 1, s_player.kills, s_player.runElapsedMs, (int)s_totalShards };
    res.levelsCompleted = victory ? 7 : s_floor.levelIndex;
    res.roomsCompleted = s_roomsCompletedPrior + countCompletedRooms(s_floor);
    g_scenes.finishMultiplayerRun(res);
}

static bool netOnLocalZeroHp() {
    if (!netActive()) return false;
    s_player.hp = 0;
    s_player.hpQuarter = 0;
    s_player.downed = true;
    s_player.dodgeMs = 0;
    s_player.invulnMs = 0;
    if (!netAnyAllyUp()) {
        netEndRun(false, true);
        return true;
    }
    showToast("Downed! Wait for revive", Gfx::COL_ROSE);
    redrawSubScreen();
    return true;
}

static void netReviveSelf(int hp) {
    s_player.downed = false;
    s_player.hp = (int16_t)std::max(1, std::min((int)s_player.maxHp, hp));
    s_player.hpQuarter = 0;
    s_player.invulnMs = 1500;
    showToast("Revived!", Gfx::COL_MINT);
    redrawSubScreen();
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
        if (target == Net::g_net.localPeerId && !s_player.downed) healHp((int)ev.get("amount").asInt(3));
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
    } else if (kind == "block_reset" && r) {
        for (int i = 0; i < r->puzzle.blockCount; i++) {
            r->puzzle.blocks[i].tx = r->puzzle.blocks[i].initialTx;
            r->puzzle.blocks[i].ty = r->puzzle.blocks[i].initialTy;
            s_blockAnim[i].ms = 0;
        }
    } else if (kind == "enemy_hit") {
        netApplyEnemyHit(ev);
    } else if (kind == "game_over") {
        netEndRun(ev.get("itemId").asString("") == "credits", false);
    }
}

static void netChangeFloor(int levelIndex, uint32_t seed) {
    s_floorSerial++;
    s_roomsCompletedPrior += countCompletedRooms(s_floor);
    const int players = std::max(1, (int)Net::g_net.players.size());
    generateFloor(s_floor, levelIndex, seed, players);
    netAssignFloorLootUids();
    s_mpFloorSeed = seed;
    s_l7GateToastShown = false;
    bossOnNewFloor();
    if (s_player.downed) {
        s_player.downed = false;
        s_player.hp = (int16_t)std::max(1, s_player.maxHp / 2);
    }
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
    n.onRemoteAttack = nullptr;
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
    s_netSentAt = s_netRsyncSentAt = s_netFrameAt = 0;
    s_netSentGx = s_netSentGy = -1;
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
    if (auth != s_netWasAuthority) {
        s_netWasAuthority = auth;
        netResetTargets();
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
    }
}

static void netDrawRemotePlayers(int camX, int camY) {
    if (!netActive()) return;
    for (const auto& kv : s_remote) {
        const RemotePlayer& rp = kv.second;
        if (!rp.placed || rp.gx != s_player.gx || rp.gy != s_player.gy) continue;
        const int sx = (int)rp.x - camX;
        const int sy = (int)rp.y - camY;
        if (sx < -24 || sx > 280 || sy < -24 || sy > 216) continue;
        Gfx::g_renderer.setPlayerTintRgb(rp.downed ? 0x64748b : rp.tint);
        int frame = rp.downed ? 0 : (rp.animState == 1 ? (((s_frame / 10) & 1) ? 2 : 3) : ((s_frame / 22) & 1));
        Gfx::g_renderer.drawTopPlayer(sx, sy, frame, rp.flipX, rp.hitFlashMs > 0, rp.giant);
    }
    Gfx::g_renderer.setPlayerTintRgb(0);
}
