// Port of DungeonGenerator.ts (floor layout, room population, tutorial floor, Level 7 layout, test room).
// RNG call order intentionally mirrors the Phaser implementation so seeded/daily runs match.
#include "dungeon_gen.hpp"
#include "items.hpp"
#include "puzzles.hpp"
#include "../core/rng.hpp"
#include "../data/biomes.hpp"
#include "../data/enemies.hpp"
#include "../data/items.hpp"
#include "../data/weapons.hpp"
#include "../data/room_templates.hpp"
#include <cmath>
#include <cstdio>
#include <new>
#include <string_view>

namespace Game {

namespace {

struct Cell { int x, y; };

constexpr int DX[4] = { 0, 0, 1, -1 };
constexpr int DY[4] = { -1, 1, 0, 0 };
constexpr int OPP[4] = { 1, 0, 3, 2 };

bool& connRef(RoomData& r, int d) {
    switch (d) {
        case 0: return r.connN;
        case 1: return r.connS;
        case 2: return r.connE;
        default: return r.connW;
    }
}

bool& secretRef(RoomData& r, int d) {
    switch (d) {
        case 0: return r.secretN;
        case 1: return r.secretS;
        case 2: return r.secretE;
        default: return r.secretW;
    }
}

// Placement-new keeps the (very large) FloorData off the DS stack.
void resetFloor(FloorData& out, int levelIndex, uint32_t floorSeed) {
    out.~FloorData();
    new (&out) FloorData();
    out.levelIndex = levelIndex;
    out.seed = floorSeed;
}

void initRoom(FloorData& out, int gx, int gy, uint32_t seed, RoomType type) {
    RoomData& r = out.rooms[gy][gx];
    r.exists = true;
    r.gx = (int8_t)gx;
    r.gy = (int8_t)gy;
    r.type = type;
    r.seed = seed;
    r.widthTiles = 11;
    r.heightTiles = 11;
}

int g_genPlayerCount = 1;

EnemySpawn& addEnemy(RoomData& r, const char* defId, int x, int y, int hpRaw, bool elite, bool boss, int attackTimerMs) {
    const int idx = r.enemyCount;
    EnemySpawn& es = r.enemies[r.enemyCount++];
    es = EnemySpawn{};
    if (boss) std::snprintf(es.uid, sizeof(es.uid), "boss");
    else std::snprintf(es.uid, sizeof(es.uid), "%s_%u_%u_%u", r.type == RoomType::elite ? "elite" : "e", (unsigned)(r.gx & 7), (unsigned)(r.gy & 7), (unsigned)(idx & 15));
    es.defId = defId;
    es.x = (int16_t)x;
    es.y = (int16_t)y;
    es.hp = (int16_t)(hpRaw * 4);
    es.maxHp = es.hp;
    es.alive = true;
    es.isElite = elite;
    es.isBoss = boss;
    es.attackTimerMs = (int16_t)attackTimerMs;
    return es;
}

void addLoot(RoomData& r, LootKind kind, int x, int y, const char* itemId, int amount) {
    if (r.lootCount >= MAX_ROOM_LOOT) return;
    LootSpawn& l = r.loot[r.lootCount++];
    l = LootSpawn{};
    l.kind = kind;
    l.x = (int16_t)x;
    l.y = (int16_t)y;
    l.itemId = itemId;
    l.amount = (int16_t)amount;
}

void generateMazeWalls(RoomData& room);

void populateRoom(RoomData& room, const Data::BiomeDef& biome, int levelIndex, SeededRandom& floorRng) {
    SeededRandom rng(room.seed);
    room.templateId = (uint8_t)rng.range(0, 5);

    if (room.type == RoomType::start) {
        room.cleared = true;
        room.healingUsed = false;
        return;
    }

    if (room.type == RoomType::combat || room.type == RoomType::hazard) {
        const char* primaryId = biome.enemyPool[rng.range(0, biome.enemyPoolCount - 1)];
        bool useTwoTypes = biome.enemyPoolCount > 1 && rng.chance(0.4);
        const char* secondaryId = primaryId;
        if (useTwoTypes) {
            const char* cands[8];
            int n = 0;
            for (int i = 0; i < biome.enemyPoolCount; i++) {
                if (std::string_view(biome.enemyPool[i]) != std::string_view(primaryId)) cands[n++] = biome.enemyPool[i];
            }
            secondaryId = cands[rng.range(0, n - 1)];
        }

        const auto* primaryDef = Data::findEnemy(primaryId);
        int strengthBase = primaryDef->hp <= 4 ? 4 : primaryDef->hp <= 6 ? 3 : primaryDef->hp <= 9 ? 2 : 1;
        int levelBonus = levelIndex / 2;
        int rawCount = strengthBase + rng.range(0, 1) + levelBonus;
        rawCount = (rawCount * (g_genPlayerCount + 1) + 1) / 2; // Math.round(raw * (1 + (players - 1) * 0.5))
        int count = rawCount < 1 ? 1 : (rawCount > 9 ? 9 : rawCount);

        for (int i = 0; i < count && room.enemyCount < MAX_ROOM_ENEMIES; i++) {
            const char* defId = (useTwoTypes && i % 2 == 1) ? secondaryId : primaryId;
            const auto* def = Data::findEnemy(defId);
            int ex = rng.range(36, 140);
            int ey = rng.range(36, 140);
            int hp = def->hp + (levelIndex * 6) / 10;
            addEnemy(room, def->id, ex, ey, hp, false, false, 300 + ((i * 197 + room.gx * 53 + room.gy * 97) % 601));
        }
        return;
    }

    if (room.type == RoomType::elite) {
        const char* eliteId = biome.elitePool[rng.range(0, biome.elitePoolCount - 1)];
        const auto* eliteDef = Data::findEnemy(eliteId);
        addEnemy(room, eliteDef->id, 88, 88, eliteDef->hp * 2 + levelIndex * 2, true, false, 800);
        const char* helperId = biome.enemyPool[rng.range(0, biome.enemyPoolCount - 1)];
        const auto* helperDef = Data::findEnemy(helperId);
        addEnemy(room, helperDef->id, 56, 88, helperDef->hp, false, false, 1000);
        return;
    }

    if (room.type == RoomType::treasure) {
        room.cleared = true;
        addLoot(room, LootKind::chest, 88, 88, nullptr, 1);
        return;
    }

    if (room.type == RoomType::maze) {
        room.cleared = true;
        generateMazeWalls(room);
        addLoot(room, LootKind::chest, 88, 88, nullptr, 1);
        return;
    }

    if (room.type == RoomType::anvil) {
        room.cleared = true;
        room.anvilUsed = false;
        return;
    }

    if (room.type == RoomType::merchant) {
        room.cleared = true;
        generateMerchantStock(levelIndex, rng, room.shopStock);
        return;
    }

    if (room.type == RoomType::healing) {
        room.cleared = true;
        room.healingUsed = false;
        return;
    }

    if (room.type == RoomType::event) {
        room.cleared = true;
        room.eventUsed = false;
        room.eventKind = static_cast<EventKind>(floorRng.range(0, 3));
        return;
    }

    if (room.type == RoomType::secret) {
        room.cleared = false;
        room.puzzleSolved = false;
        populatePuzzleLayout(room, floorRng, true);
        return;
    }

    if (room.type == RoomType::puzzle) {
        room.puzzleSolved = false;
        populatePuzzleLayout(room, floorRng, false);
        return;
    }

    if (room.type == RoomType::boss) {
        room.bossDefeated = false;
    }
}

bool isGraphConnectedWithout(const FloorData& f, int exX, int exY) {
    bool vis[GRID_SIZE][GRID_SIZE] = {};
    Cell q[36];
    int head = 0, tail = 0;
    int expected = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            const RoomData& r = f.rooms[y][x];
            if (r.exists && r.type != RoomType::secret && !(x == exX && y == exY)) expected++;
        }
    }
    q[tail++] = { 0, 2 };
    vis[2][0] = true;
    int visitedCount = 1;
    while (head < tail) {
        Cell c = q[head++];
        const RoomData& r = f.rooms[c.y][c.x];
        const bool conn[4] = { r.connN, r.connS, r.connE, r.connW };
        for (int d = 0; d < 4; d++) {
            if (!conn[d]) continue;
            int nx = c.x + DX[d], ny = c.y + DY[d];
            if (nx < 0 || nx >= GRID_SIZE || ny < 0 || ny >= GRID_SIZE) continue;
            if (nx == exX && ny == exY) continue;
            const RoomData& nr = f.rooms[ny][nx];
            if (!nr.exists || nr.type == RoomType::secret || vis[ny][nx]) continue;
            vis[ny][nx] = true;
            visitedCount++;
            q[tail++] = { nx, ny };
        }
    }
    return visitedCount == expected;
}

template <typename ConnectFn>
void ensureAllRoomsAccessible(FloorData& f, ConnectFn connect, SeededRandom& rng) {
    auto roomAt = [&](int x, int y) -> RoomData* {
        if (x < 0 || x >= GRID_SIZE || y < 0 || y >= GRID_SIZE) return nullptr;
        RoomData& r = f.rooms[y][x];
        return r.exists ? &r : nullptr;
    };

    // Normalize normal connections between non-secret rooms so they are symmetric and valid
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData* r = roomAt(x, y);
            if (!r || r->type == RoomType::secret) continue;
            for (int d = 0; d < 4; d++) {
                if (!connRef(*r, d)) continue;
                RoomData* nr = roomAt(x + DX[d], y + DY[d]);
                if (!nr || nr->type == RoomType::secret) connRef(*r, d) = false;
                else connRef(*nr, OPP[d]) = true;
            }
        }
    }

    bool reachable[GRID_SIZE][GRID_SIZE];
    Cell order[36];
    int orderCount = 0;
    auto collectReachable = [&]() {
        for (auto& row : reachable) for (bool& b : row) b = false;
        orderCount = 0;
        RoomData* start = roomAt(0, 2);
        if (!start || start->type == RoomType::secret) return;
        Cell q[36];
        int head = 0, tail = 0;
        q[tail++] = { 0, 2 };
        reachable[2][0] = true;
        order[orderCount++] = { 0, 2 };
        while (head < tail) {
            Cell c = q[head++];
            RoomData& r = f.rooms[c.y][c.x];
            for (int d = 0; d < 4; d++) {
                if (!connRef(r, d)) continue;
                int nx = c.x + DX[d], ny = c.y + DY[d];
                RoomData* nr = roomAt(nx, ny);
                if (!nr || nr->type == RoomType::secret) continue;
                if (!reachable[ny][nx]) {
                    reachable[ny][nx] = true;
                    order[orderCount++] = { nx, ny };
                    q[tail++] = { nx, ny };
                }
            }
        }
    };
    collectReachable();

    while (true) {
        Cell unreachable[36];
        int unCount = 0;
        for (int y = 0; y < GRID_SIZE; y++) {
            for (int x = 0; x < GRID_SIZE; x++) {
                RoomData* r = roomAt(x, y);
                if (r && r->type != RoomType::secret && !reachable[y][x]) unreachable[unCount++] = { x, y };
            }
        }
        if (unCount == 0) break;

        rng.shuffle(unreachable, unCount);
        int dirs[4] = { 0, 1, 2, 3 };
        rng.shuffle(dirs, 4);

        bool linked = false;
        for (int i = 0; i < unCount && !linked; i++) {
            for (int k = 0; k < 4; k++) {
                int d = dirs[k];
                int rx = unreachable[i].x + DX[d], ry = unreachable[i].y + DY[d];
                if (rx < 0 || rx >= GRID_SIZE || ry < 0 || ry >= GRID_SIZE) continue;
                if (rx == 5 && ry == 2) continue;
                RoomData* rr = roomAt(rx, ry);
                if (rr && rr->type != RoomType::secret && reachable[ry][rx]) {
                    connect(rx, ry, unreachable[i].x, unreachable[i].y);
                    linked = true;
                    break;
                }
            }
        }

        if (!linked) {
            bool isUnreachable[GRID_SIZE][GRID_SIZE] = {};
            for (int i = 0; i < unCount; i++) isUnreachable[unreachable[i].y][unreachable[i].x] = true;
            bool seen[GRID_SIZE][GRID_SIZE] = {};
            int parent[GRID_SIZE * GRID_SIZE];
            Cell queue[36];
            int qh = 0, qt = 0;
            Cell coords[36];
            int coordCount = orderCount;
            for (int i = 0; i < orderCount; i++) coords[i] = order[i];
            rng.shuffle(coords, coordCount);
            for (int i = 0; i < coordCount; i++) {
                if (coords[i].x == 5 && coords[i].y == 2) continue;
                seen[coords[i].y][coords[i].x] = true;
                parent[coords[i].y * GRID_SIZE + coords[i].x] = -1;
                queue[qt++] = coords[i];
            }
            int target = -1;
            while (qh < qt && target < 0) {
                Cell c = queue[qh++];
                for (int k = 0; k < 4; k++) {
                    int d = dirs[k];
                    int nx = c.x + DX[d], ny = c.y + DY[d];
                    if (nx < 0 || nx >= GRID_SIZE || ny < 0 || ny >= GRID_SIZE) continue;
                    if (nx == 5 && ny == 2) continue;
                    RoomData* nr = roomAt(nx, ny);
                    if (nr && nr->type == RoomType::secret) continue;
                    if (seen[ny][nx]) continue;
                    seen[ny][nx] = true;
                    parent[ny * GRID_SIZE + nx] = c.y * GRID_SIZE + c.x;
                    if (isUnreachable[ny][nx]) {
                        target = ny * GRID_SIZE + nx;
                        break;
                    }
                    queue[qt++] = { nx, ny };
                }
            }
            if (target >= 0) {
                int cur = target;
                while (cur >= 0) {
                    int prev = parent[cur];
                    if (prev >= 0) connect(prev % GRID_SIZE, prev / GRID_SIZE, cur % GRID_SIZE, cur / GRID_SIZE);
                    cur = prev;
                }
                linked = true;
            }
        }

        if (!linked) break;
        collectReachable();
    }
}

// 5x5-cell perfect maze (recursive backtracker) inside the 9x9 interior: cells sit on the odd tiles and walls on the even tiles between
// them. The four doorways (tile 5 of each border) always open onto a cell, so every door is reachable. Fills the room's obstacle list
// with the 32 wall tiles in row-major order. Uses its own RNG (never the floor RNG).
void generateMazeWalls(RoomData& room) {
    constexpr int N = 5;
    SeededRandom rng(deriveSeed(room.seed, 31337, 1));
    bool visited[N * N] = {};
    bool passageEast[N * N] = {};
    bool passageSouth[N * N] = {};
    static constexpr int kStepX[4] = { 0, 1, 0, -1 };
    static constexpr int kStepY[4] = { -1, 0, 1, 0 };

    const int start = rng.range(0, N * N - 1);
    visited[start] = true;
    int stack[N * N];
    int sp = 0;
    stack[sp++] = start;
    while (sp > 0) {
        const int cur = stack[sp - 1];
        const int cx = cur % N, cy = cur / N;
        int options[4];
        int optCount = 0;
        for (int d = 0; d < 4; d++) {
            const int nx = cx + kStepX[d], ny = cy + kStepY[d];
            if (nx < 0 || nx >= N || ny < 0 || ny >= N || visited[ny * N + nx]) continue;
            options[optCount++] = d;
        }
        if (optCount == 0) {
            sp--;
            continue;
        }
        const int d = options[rng.range(0, optCount - 1)];
        const int nx = cx + kStepX[d], ny = cy + kStepY[d];
        if (d == 1) passageEast[cur] = true;
        else if (d == 3) passageEast[ny * N + nx] = true;
        else if (d == 2) passageSouth[cur] = true;
        else passageSouth[ny * N + nx] = true;
        visited[ny * N + nx] = true;
        stack[sp++] = ny * N + nx;
    }

    PuzzleLayout& p = room.puzzle;
    p.obstacleCount = 0;
    for (int ty = 1; ty <= 9; ty++) {
        for (int tx = 1; tx <= 9; tx++) {
            const bool oddX = (tx & 1) == 1, oddY = (ty & 1) == 1;
            bool wall;
            if (oddX && oddY) wall = false;
            else if (!oddX && !oddY) wall = true;
            else if (!oddX) wall = !passageEast[((ty - 1) / 2) * N + (tx / 2 - 1)];
            else wall = !passageSouth[(ty / 2 - 1) * N + (tx - 1) / 2];
            if (wall && p.obstacleCount < 32) p.obstacles[p.obstacleCount++] = { (int8_t)tx, (int8_t)ty };
        }
    }
}

// Maze rooms (floors 2-6, 4% of combat/hazard rooms) and the single anvil room (floors 3-6) are layered on top of the finished layout
// with their own RNG so the rest of the floor generates exactly as before. Every version of the game performs these steps in this exact
// order with the same RNG calls (see DungeonGenerator.placeMazeAndAnvilRooms).
void placeMazeAndAnvilRooms(FloorData& out, int levelIndex, uint32_t floorSeed) {
    SeededRandom rng(deriveSeed(floorSeed, 9001, 5));
    auto isEnemyRoom = [](const RoomData& r) {
        return r.exists && (r.type == RoomType::combat || r.type == RoomType::hazard);
    };
    auto hasSecretConnection = [](const RoomData& r) { return r.secretN || r.secretS || r.secretE || r.secretW; };

    if (levelIndex >= 1 && levelIndex <= 5) {
        for (int y = 0; y < GRID_SIZE; y++) {
            for (int x = 0; x < GRID_SIZE; x++) {
                RoomData& r = out.rooms[y][x];
                if (isEnemyRoom(r) && rng.chance(0.04)) r.type = RoomType::maze;
            }
        }
    }

    if (levelIndex < 2 || levelIndex > 5 || !rng.chance(0.36)) return;

    RoomData* candidates[36];
    int candCount = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = out.rooms[y][x];
            if (isEnemyRoom(r) && !hasSecretConnection(r)) candidates[candCount++] = &r;
        }
    }
    rng.shuffle(candidates, candCount);

    for (int i = 0; i < candCount; i++) {
        RoomData& cand = *candidates[i];
        const int cx = cand.gx, cy = cand.gy;
        if (!isGraphConnectedWithout(out, cx, cy)) continue;

        // Parent candidates in order: north, south, east, west neighbours
        struct ParentOpt { int nx, ny, dirToAnvil, dirBack; };
        const ParentOpt opts[4] = {
            { cx, cy - 1, 1, 0 },
            { cx, cy + 1, 0, 1 },
            { cx + 1, cy, 3, 2 },
            { cx - 1, cy, 2, 3 },
        };
        ParentOpt valid[4];
        int vCount = 0;
        for (const auto& p : opts) {
            if (p.nx < 0 || p.nx >= GRID_SIZE || p.ny < 0 || p.ny >= GRID_SIZE) continue;
            if ((p.nx == 0 && p.ny == 2) || (p.nx == 5 && p.ny == 2)) continue;
            const RoomData& pr = out.rooms[p.ny][p.nx];
            if (pr.exists && pr.type != RoomType::secret && !hasSecretConnection(pr)) valid[vCount++] = p;
        }
        if (vCount == 0) continue;
        const ParentOpt chosen = valid[rng.range(0, vCount - 1)];
        RoomData& parent = out.rooms[chosen.ny][chosen.nx];

        for (int d = 0; d < 4; d++) {
            if (!connRef(cand, d)) continue;
            const int nx = cx + DX[d], ny = cy + DY[d];
            if (nx >= 0 && nx < GRID_SIZE && ny >= 0 && ny < GRID_SIZE && out.rooms[ny][nx].exists) {
                connRef(out.rooms[ny][nx], OPP[d]) = false;
            }
        }
        cand.connN = cand.connS = cand.connE = cand.connW = false;

        cand.type = RoomType::anvil;
        secretRef(parent, chosen.dirToAnvil) = true;
        parent.anvilWall = true;
        connRef(cand, chosen.dirBack) = true;
        return;
    }
}

// Floors 4-6 get a 50% chance of one extra healing room, using its own RNG (see DungeonGenerator.placeExtraHealingRoom).
void placeExtraHealingRoom(FloorData& out, int levelIndex, uint32_t floorSeed) {
    if (levelIndex < 3 || levelIndex > 5) return;
    SeededRandom rng(deriveSeed(floorSeed, 9002, 7));
    if (!rng.chance(0.5)) return;
    RoomData* candidates[36];
    int candCount = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = out.rooms[y][x];
            if (r.exists && (r.type == RoomType::combat || r.type == RoomType::hazard)) candidates[candCount++] = &r;
        }
    }
    if (candCount == 0) return;
    rng.pick(candidates, candCount)->type = RoomType::healing;
}

// Gives each merchant room a different one of the 5 merchants (repeating only past 5), using its own RNG
// (see DungeonGenerator.assignMerchantVariants).
void assignMerchantVariants(FloorData& out, uint32_t floorSeed) {
    SeededRandom rng(deriveSeed(floorSeed, 9003, 11));
    uint8_t ids[5] = { 0, 1, 2, 3, 4 };
    rng.shuffle(ids, 5);
    int n = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = out.rooms[y][x];
            if (r.exists && r.type == RoomType::merchant) r.merchantId = ids[n++ % 5];
        }
    }
}

void generateLevel7(FloorData& out, int levelIndex, uint32_t floorSeed, SeededRandom& rng, const Data::BiomeDef& biome) {
    out.startGx = 0;
    out.startGy = 1;
    out.bossGx = 5;
    out.bossGy = 1;
    out.modifier = Data::LevelModifierId::none;

    auto makeRoom = [&](int gx, int gy, RoomType type) -> RoomData& {
        initRoom(out, gx, gy, deriveSeed(floorSeed, gx + 1, gy + 1), type);
        RoomData& r = out.rooms[gy][gx];
        r.templateId = (uint8_t)((gx + gy) % 6);
        return r;
    };
    auto addDoor = [](RoomData& r, int tx, int ty, int dir, int tgx, int tgy, int spX, int spY, int rtX, int rtY, bool gate) {
        HallwayDoor& d = r.hallwayDoors[r.hallwayDoorCount++];
        d.tx = (uint8_t)tx;
        d.ty = (uint8_t)ty;
        d.dir = (uint8_t)dir;
        d.targetGx = (uint8_t)tgx;
        d.targetGy = (uint8_t)tgy;
        d.spawnX = (int16_t)spX;
        d.spawnY = (int16_t)spY;
        d.returnX = (int16_t)rtX;
        d.returnY = (int16_t)rtY;
        d.isBossGate = gate;
    };

    static constexpr int kDoorTxs[4] = { 7, 14, 21, 28 };
    RoomData& hallway = makeRoom(0, 1, RoomType::start);
    hallway.cleared = true;
    hallway.visited = true;
    hallway.widthTiles = 37;
    hallway.heightTiles = 9;
    hallway.connE = true;

    RoomType chamberTypes[8] = {
        RoomType::merchant, RoomType::merchant,
        RoomType::hazard,   RoomType::hazard,
        RoomType::combat,   RoomType::combat,
        RoomType::elite,    RoomType::elite,
    };
    rng.shuffle(chamberTypes, 8);
    int chamberIdx = 0;
    int necroChestIdx = rng.range(0, 5);
    int chestIdx = 0;
    uint8_t l7MerchantIds[5] = { 0, 1, 2, 3, 4 };
    SeededRandom(deriveSeed(floorSeed, 9003, 11)).shuffle(l7MerchantIds, 5);
    int l7MerchantCount = 0;

    auto populateChamber = [&](RoomData& room, RoomType assigned, int lootY, bool isTop) {
        if (assigned == RoomType::merchant) {
            room.type = RoomType::combat;
            populateRoom(room, biome, levelIndex, rng);
            room.type = RoomType::merchant;
            room.cleared = false;
            generateMerchantStock(levelIndex, rng, room.shopStock);
            room.merchantId = l7MerchantIds[l7MerchantCount++ % 5];
        } else {
            populateRoom(room, biome, levelIndex, rng);
        }

        if (room.enemyCount == 0) {
            const char* eid = biome.enemyPool[rng.range(0, biome.enemyPoolCount - 1)];
            addEnemy(room, eid, 88, isTop ? 72 : 104, 10, false, false, 900);
        }

        if (assigned != RoomType::merchant) {
            room.chamberShrine = true;
            room.healingUsed = false;
            const char* chestItemId;
            constexpr uint8_t rareMask = rarityBit(Data::Rarity::rare) | rarityBit(Data::Rarity::super_rare);
            if (chestIdx == necroChestIdx) {
                chestItemId = "necromancy_altar";
            } else {
                chestItemId = rollItemIdByRarities(rng, rareMask);
                for (int tries = 0; tries < 5 && std::string_view(chestItemId) == "necromancy_altar"; tries++) {
                    chestItemId = rollItemIdByRarities(rng, rareMask);
                }
            }
            chestIdx++;
            const char* bonus = nullptr;
            if (rng.chance(0.5)) {
                bonus = rollItemIdByRarities(rng, rarityBit(Data::Rarity::common) | rarityBit(Data::Rarity::uncommon));
            }
            addLoot(room, LootKind::chest, 88, lootY, chestItemId, 1);
            room.loot[room.lootCount - 1].bonusItemId = bonus;
            // 1/3 of the old 0.45 chance. Still one RNG call, so the rest of the floor stays the same.
            if (rng.chance(0.45 / SHARD_YIELD_DIVISOR)) addLoot(room, LootKind::shard, 68, lootY, nullptr, 4);
            if (rng.chance(0.35)) addLoot(room, LootKind::heart, 108, lootY, nullptr, 1);
        }
    };

    for (int i = 0; i < 4; i++) {
        int tx = kDoorTxs[i];
        int doorCenterX = tx * 16 + 8;

        RoomType topType = chamberTypes[chamberIdx++];
        RoomData& topRoom = makeRoom(i + 1, 0, topType);
        topRoom.connS = true;
        addDoor(topRoom, 5, 10, 1, 0, 1, doorCenterX, 26, 88, 150, false);
        populateChamber(topRoom, topType, 52, true);
        addDoor(hallway, tx, 0, 0, i + 1, 0, 88, 150, doorCenterX, 26, false);

        RoomType botType = chamberTypes[chamberIdx++];
        RoomData& botRoom = makeRoom(i + 1, 2, botType);
        botRoom.connN = true;
        addDoor(botRoom, 5, 0, 0, 0, 1, doorCenterX, 118, 88, 26, false);
        populateChamber(botRoom, botType, 124, false);
        addDoor(hallway, tx, 8, 1, i + 1, 2, 88, 26, doorCenterX, 118, false);
    }

    // Giant scrollable boss room, 23x23 tiles
    RoomData& bossRoom = makeRoom(5, 1, RoomType::boss);
    bossRoom.widthTiles = 23;
    bossRoom.heightTiles = 23;
    bossRoom.connW = true;
    bossRoom.bossDefeated = false;
    bossRoom.nyarSummonPending = true;
    static constexpr int kPillars[4][2] = { { 6, 6 }, { 15, 6 }, { 6, 15 }, { 15, 15 } };
    for (const auto& p : kPillars) {
        bossRoom.healingPillars[bossRoom.healingPillarCount++] = { (uint8_t)p[0], (uint8_t)p[1], false };
    }
    addDoor(bossRoom, 0, 11, 3, 0, 1, 562, 72, 28, 184, false);
    addDoor(hallway, 36, 4, 2, 5, 1, 28, 184, 562, 72, true);

    if (const auto* bdef = Data::findBoss(biome.bossId)) {
        EnemySpawn& bs = addEnemy(bossRoom, bdef->id, 184, 184, bdef->hp, false, true, 1000);
        (void)bs;
    }
}

} // namespace

void generateFloor(FloorData& out, int levelIndex, uint32_t floorSeed, int playerCount) {
    g_genPlayerCount = playerCount < 1 ? 1 : (playerCount > 4 ? 4 : playerCount);
    resetFloor(out, levelIndex, floorSeed);

    SeededRandom rng(floorSeed);
    const auto& biome = Data::BIOMES[levelIndex < (int)Data::BIOMES.size() ? levelIndex : (int)Data::BIOMES.size() - 1];

    // Level 1 has a 50% chance of Quiet Night; otherwise every floor rolls a random modifier
    if (levelIndex == 0 && rng.chance(0.5)) {
        out.modifier = Data::LevelModifierId::none;
    } else {
        out.modifier = Data::LEVEL_MODIFIERS[rng.range(0, (int)Data::LEVEL_MODIFIERS.size() - 1)].id;
    }

    if (levelIndex == 6) {
        generateLevel7(out, levelIndex, floorSeed, rng, biome);
        return;
    }

    Cell activeOrder[36];
    int activeCount = 0;

    auto ensureRoom = [&](int gx, int gy) -> RoomData& {
        RoomData& r = out.rooms[gy][gx];
        if (!r.exists) {
            initRoom(out, gx, gy, deriveSeed(floorSeed, gx + 1, gy + 1), RoomType::combat);
            activeOrder[activeCount++] = { gx, gy };
        }
        return r;
    };

    auto connect = [&](int ax, int ay, int bx, int by) {
        RoomData& a = ensureRoom(ax, ay);
        RoomData& b = ensureRoom(bx, by);
        if (bx == ax + 1 && by == ay) { a.connE = true; b.connW = true; }
        else if (bx == ax - 1 && by == ay) { a.connW = true; b.connE = true; }
        else if (by == ay + 1 && bx == ax) { a.connS = true; b.connN = true; }
        else if (by == ay - 1 && bx == ax) { a.connN = true; b.connS = true; }
    };

    out.startGx = 0; out.startGy = 2;
    out.bossGx = 5;  out.bossGy = 2;
    ensureRoom(0, 2);
    ensureRoom(5, 2);

    // Path A: upper route from (0,2) -> (5,2)
    int cx = 0, cy = 2;
    int upperTargetY = rng.range(0, 1);
    while (cy > upperTargetY) { connect(cx, cy, cx, cy - 1); cy--; }
    while (cx < 5) { connect(cx, cy, cx + 1, cy); cx++; }
    while (cy < 2) { connect(cx, cy, cx, cy + 1); cy++; }

    // Path B: lower route from (0,2) -> (5,2)
    cx = 0; cy = 2;
    int lowerTargetY = rng.range(3, 5);
    while (cy < lowerTargetY) { connect(cx, cy, cx, cy + 1); cy++; }
    while (cx < 5) { connect(cx, cy, cx + 1, cy); cx++; }
    while (cy > 2) { connect(cx, cy, cx, cy - 1); cy--; }

    // Expand branches until all 36 cells are populated (frontier follows Set insertion order)
    while (activeCount < 36) {
        struct Edge { int rx, ry, nx, ny; };
        Edge frontier[144];
        int fCount = 0;
        for (int idx = 0; idx < activeCount; idx++) {
            int x = activeOrder[idx].x, y = activeOrder[idx].y;
            if (x == 5 && y == 2) continue;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], ny = y + DY[d];
                if (nx < 0 || nx >= GRID_SIZE || ny < 0 || ny >= GRID_SIZE) continue;
                if (nx == 5 && ny == 2) continue;
                if (!out.rooms[ny][nx].exists) frontier[fCount++] = { x, y, nx, ny };
            }
        }
        if (fCount == 0) break;
        Edge pick = frontier[rng.range(0, fCount - 1)];
        connect(pick.rx, pick.ry, pick.nx, pick.ny);

        if (rng.chance(0.25)) {
            int d = rng.range(0, 3);
            int lx = pick.nx + DX[d], ly = pick.ny + DY[d];
            if (lx >= 0 && lx < GRID_SIZE && ly >= 0 && ly < GRID_SIZE && !(lx == 5 && ly == 2) && out.rooms[ly][lx].exists) {
                connect(pick.nx, pick.ny, lx, ly);
            }
        }
    }

    // Convert 2 non-critical rooms into secret rooms reachable only through a secret wall
    Cell secretCands[36];
    int sCandCount = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            if ((x == 0 && y == 2) || (x == 5 && y == 2)) continue;
            if (out.rooms[y][x].exists) secretCands[sCandCount++] = { x, y };
        }
    }
    rng.shuffle(secretCands, sCandCount);

    int secretsPlaced = 0;
    for (int i = 0; i < sCandCount; i++) {
        if (secretsPlaced >= 2) break;
        int sx = secretCands[i].x, sy = secretCands[i].y;
        RoomData& r = out.rooms[sy][sx];
        if (!r.exists || r.type == RoomType::secret) continue;
        if (!isGraphConnectedWithout(out, sx, sy)) continue;

        // Parent candidates in Phaser order: north, south, east, west neighbours
        struct ParentOpt { int nx, ny, dirToSecret, dirBack; };
        const ParentOpt opts[4] = {
            { sx, sy - 1, 1, 0 },
            { sx, sy + 1, 0, 1 },
            { sx + 1, sy, 3, 2 },
            { sx - 1, sy, 2, 3 },
        };
        ParentOpt valid[4];
        int vCount = 0;
        for (const auto& p : opts) {
            if (p.nx < 0 || p.nx >= GRID_SIZE || p.ny < 0 || p.ny >= GRID_SIZE) continue;
            if ((p.nx == 0 && p.ny == 2) || (p.nx == 5 && p.ny == 2)) continue;
            const RoomData& pr = out.rooms[p.ny][p.nx];
            if (pr.exists && pr.type != RoomType::secret) valid[vCount++] = p;
        }
        if (vCount == 0) continue;
        ParentOpt chosen = valid[rng.range(0, vCount - 1)];
        RoomData& parent = out.rooms[chosen.ny][chosen.nx];

        for (int d = 0; d < 4; d++) {
            if (!connRef(r, d)) continue;
            int nx = sx + DX[d], ny = sy + DY[d];
            if (nx >= 0 && nx < GRID_SIZE && ny >= 0 && ny < GRID_SIZE && out.rooms[ny][nx].exists) {
                connRef(out.rooms[ny][nx], OPP[d]) = false;
            }
        }
        r.connN = r.connS = r.connE = r.connW = false;
        r.secretN = r.secretS = r.secretE = r.secretW = false;

        r.type = RoomType::secret;
        secretRef(parent, chosen.dirToSecret) = true;
        connRef(r, chosen.dirBack) = true;
        secretsPlaced++;
    }

    ensureAllRoomsAccessible(out, connect, rng);

    // Assign room types to non-start, non-boss, non-secret rooms
    RoomData* normalRooms[36];
    int normCount = 0;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = out.rooms[y][x];
            if (!r.exists) continue;
            if (x == 0 && y == 2) {
                r.type = RoomType::start;
                r.cleared = true;
                r.visited = true;
            } else if (x == 5 && y == 2) {
                r.type = RoomType::boss;
            } else if (r.type != RoomType::secret) {
                normalRooms[normCount++] = &r;
            }
        }
    }

    rng.shuffle(normalRooms, normCount);
    int maxNonEnemy = (int)std::floor((double)normCount * 0.42);
    if (maxNonEnemy < 4) maxNonEnemy = 4;
    static constexpr RoomType kSpecialPool[9] = {
        RoomType::merchant, RoomType::healing, RoomType::treasure,
        RoomType::puzzle, RoomType::event, RoomType::treasure,
        RoomType::healing, RoomType::puzzle, RoomType::merchant,
    };
    int nonEnemyCount = maxNonEnemy < 9 ? maxNonEnemy : 9;
    RoomType combined[48];
    int combinedCount = 0;
    for (int i = 0; i < nonEnemyCount; i++) combined[combinedCount++] = kSpecialPool[i];
    int enemySlots = normCount - nonEnemyCount;
    for (int i = 0; i < enemySlots; i++) {
        if (i % 3 == 1) combined[combinedCount++] = RoomType::hazard;
        else if (i % 7 == 4) combined[combinedCount++] = RoomType::elite;
        else combined[combinedCount++] = RoomType::combat;
    }
    rng.shuffle(combined, combinedCount);
    for (int i = 0; i < normCount; i++) {
        normalRooms[i]->type = i < combinedCount ? combined[i] : RoomType::combat;
    }

    placeMazeAndAnvilRooms(out, levelIndex, floorSeed);
    placeExtraHealingRoom(out, levelIndex, floorSeed);
    assignMerchantVariants(out, floorSeed);

    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            RoomData& r = out.rooms[y][x];
            if (r.exists) populateRoom(r, biome, levelIndex, rng);
        }
    }

    // Boss spawn data (the scene resets boss HP/position on entry)
    RoomData& bossRoom = out.rooms[2][5];
    if (const auto* bdef = Data::findBoss(biome.bossId)) {
        addEnemy(bossRoom, bdef->id, 128, 88, bdef->hp, false, true, 1000);
    }
}

void generateTutorialFloor(FloorData& out, uint32_t floorSeed) {
    resetFloor(out, 0, floorSeed);
    out.startGx = 0;
    out.startGy = 2;
    out.bossGx = 5;
    out.bossGy = 1;

    auto makeTut = [&](int gx, int gy, RoomType t, uint8_t step, bool n, bool s, bool e, bool w) -> RoomData& {
        initRoom(out, gx, gy, deriveSeed(floorSeed, gx + 1, gy + 1), t);
        RoomData& r = out.rooms[gy][gx];
        r.isTutorial = true;
        r.tutorialStep = step;
        r.connN = n; r.connS = s; r.connE = e; r.connW = w;
        r.visited = (step == 0);
        r.cleared = (t == RoomType::start || t == RoomType::treasure || t == RoomType::merchant);
        return r;
    };
    auto tutEnemy = [&](RoomData& rm, const char* id, int x, int y) {
        const auto* edef = Data::findEnemy(id);
        addEnemy(rm, edef->id, x, y, edef->hp, false, false, 1400);
    };

    // Room 0 (0,2): movement only, west door skips the tutorial
    RoomData& r0 = makeTut(0, 2, RoomType::start, 0, false, false, true, false);
    r0.tutorialSkipDoor = true;

    // Room 1 (1,2): melee combat on a stationary dummy
    RoomData& r1 = makeTut(1, 2, RoomType::combat, 1, false, false, true, true);
    tutEnemy(r1, "tutorial_dummy", 116, 88);

    // Room 2 (2,2): merchant & healing shrine; buy the bow with exactly 5 shards
    RoomData& r2 = makeTut(2, 2, RoomType::merchant, 2, false, false, true, true);
    r2.cleared = false;
    r2.doorsLocked = true;
    r2.shopStock[0] = { "starstring_bow", 5, false };
    r2.shopStock[1] = { "wisp_staff", 12, false };
    r2.shopStock[2] = { "lucky_acorn", 10, false };
    addLoot(r2, LootKind::shard, 40, 88, nullptr, 5);

    // Room 3 (3,2): ranged combat on a distant dummy behind a 2-tile lava moat
    RoomData& r3 = makeTut(3, 2, RoomType::combat, 3, true, false, false, true);
    tutEnemy(r3, "tutorial_dummy", 144, 88);

    // Room 4 (3,1): crates, dodging & traps
    makeTut(3, 1, RoomType::start, 4, true, true, false, false);

    // Room 5 (3,0): real combat
    RoomData& r5 = makeTut(3, 0, RoomType::combat, 5, false, true, true, false);
    tutEnemy(r5, "slimelet", 118, 56);
    tutEnemy(r5, "tiny_moth", 118, 120);

    // Room 6 (4,0): pressure plate puzzle
    RoomData& r6 = makeTut(4, 0, RoomType::puzzle, 6, false, true, false, true);
    r6.puzzleKind = PuzzleKind::plates;
    r6.puzzleSolved = false;
    populateTutorialPuzzle(r6);

    // Room 7 (4,1): secret wall room (use the star bomb from the puzzle room)
    RoomData& r7 = makeTut(4, 1, RoomType::start, 7, true, false, false, false);
    r7.secretE = true;
    r7.cleared = false;
    r7.secretRevealed = false;

    // Room 8 (5,1): final trial & tutorial exit door (entered through the secret wall)
    RoomData& r8 = makeTut(5, 1, RoomType::combat, 8, false, false, false, true);
    r8.tutorialExitDoor = true;
    tutEnemy(r8, "sleepy_mushroom", 118, 62);
    tutEnemy(r8, "glimmer_eye", 118, 114);
}

void generateTestFloor(FloorData& out, uint32_t floorSeed) {
    resetFloor(out, 0, floorSeed);
    out.startGx = 0;
    out.startGy = 2;
    out.bossGx = 0;
    out.bossGy = 2;

    initRoom(out, 0, 2, floorSeed, RoomType::start);
    RoomData& r = out.rooms[2][0];
    r.widthTiles = 33;
    r.heightTiles = 33;
    r.visited = true;
    r.cleared = true;
    r.isTestRoom = true;
    static constexpr int kPillars[4][2] = { { 23, 7 }, { 28, 7 }, { 23, 24 }, { 28, 24 } };
    for (const auto& p : kPillars) {
        r.healingPillars[r.healingPillarCount++] = { (uint8_t)p[0], (uint8_t)p[1], false };
    }

    // Every weapon, consumable and artifact in an 8-column grid
    int idx = 0;
    auto place = [&](const char* id) {
        int col = idx % 8;
        int row = idx / 8;
        idx++;
        addLoot(r, LootKind::item, (2 + col * 2) * TILE_SIZE + 8, (3 + row * 2) * TILE_SIZE + 8, id, -1);
    };
    for (const auto& w : Data::WEAPONS) place(w.id);
    for (const auto& c : Data::CONSUMABLES) place(c.id);
    for (const auto& a : Data::ARTIFACTS) place(a.id);
}

} // namespace Game
