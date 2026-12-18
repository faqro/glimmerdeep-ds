#include "game/types.hpp"
#include "game/dungeon_gen.hpp"
#include "core/rng.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace Game;

static const char* typeName(RoomType t) {
    static const char* n[] = {"start","combat","hazard","treasure","puzzle","merchant","healing","event","elite","boss","secret","maze","anvil"};
    return n[(int)t];
}
static const char* kindName(LootKind k) {
    static const char* n[] = {"shard","item","heart","chest"};
    return n[(int)k];
}
static const char* evName(EventKind k) {
    static const char* n[] = {"fairy_circle","wishing_well","cursed_altar","lore_stone"};
    return n[(int)k];
}
static const char* pkName(PuzzleKind k) {
    static const char* n[] = {"plates","mirror_beam","block_push","lights_out","memory_simon"};
    return n[(int)k];
}
static const char* modName(Data::LevelModifierId m) {
    return Data::LEVEL_MODIFIERS[(int)m].name ? [](Data::LevelModifierId mm) {
        static const char* n[] = {"none","lunar_bloom","mischievous_spirits","starfall","enchanted_floors","greedy_shadows","sleepy_night","wild_magic"};
        return n[(int)mm];
    }(m) : "none";
}

static void dump(const char* day, int lvl, uint32_t seed, const FloorData& f) {
    std::printf("FLOOR %s L%d seed=%u mod=%s\n", day, lvl, (unsigned)seed, modName(f.modifier));
    for (int gy = 0; gy < GRID_SIZE; gy++) {
        for (int gx = 0; gx < GRID_SIZE; gx++) {
            const RoomData& r = f.rooms[gy][gx];
            if (!r.exists) continue;
            std::printf("ROOM %d,%d %s seed=%u tpl=%d conn=%d%d%d%d sec=%d%d%d%d wh=%dx%d vis=%d clr=%d lock=%d revealed=%d boss=%d heal=%d evUsed=%d ev=%s pk=%s solved=%d\n",
                gx, gy, typeName(r.type), (unsigned)r.seed, r.templateId,
                r.connN, r.connS, r.connE, r.connW, r.secretN, r.secretS, r.secretE, r.secretW,
                r.widthTiles, r.heightTiles, r.visited, r.cleared, r.doorsLocked, r.secretRevealed, r.bossDefeated, r.healingUsed, r.eventUsed,
                (r.type == RoomType::event) ? evName(r.eventKind) : "-",
                (r.type == RoomType::puzzle || r.type == RoomType::secret) ? pkName(r.puzzleKind) : "-", r.puzzleSolved);
            if (r.type == RoomType::merchant) std::printf("  MID %d\n", (int)r.merchantId);
            for (int i = 0; i < r.enemyCount; i++) {
                const auto& e = r.enemies[i];
                std::printf("  E %s %d,%d hp=%d/%d alive=%d elite=%d\n", e.defId, e.x, e.y, e.hp / 4, e.maxHp / 4, e.alive, e.isElite);
            }
            for (int i = 0; i < r.lootCount; i++) {
                const auto& l = r.loot[i];
                std::printf("  L %s %d,%d item=%s amt=%d bonus=%s uses=%d col=%d\n", kindName(l.kind), l.x, l.y, l.itemId ? l.itemId : "-", l.amount,
                            l.bonusItemId ? l.bonusItemId : "-", l.uses, l.collected);
            }
            bool hasShop = r.shopStock[0].itemId != nullptr;
            if (hasShop) for (int i = 0; i < 3; i++) if (r.shopStock[i].itemId) std::printf("  S %s %d sold=%d\n", r.shopStock[i].itemId, r.shopStock[i].price, r.shopStock[i].sold);
            if (r.type == RoomType::maze) {
                for (int i = 0; i < r.puzzle.obstacleCount; i++) std::printf("  O %d,%d\n", r.puzzle.obstacles[i].tx, r.puzzle.obstacles[i].ty);
            }
            if (r.type == RoomType::puzzle || r.type == RoomType::secret) {
                const auto& p = r.puzzle;
                for (int i = 0; i < p.obstacleCount; i++) std::printf("  O %d,%d\n", p.obstacles[i].tx, p.obstacles[i].ty);
                if (r.puzzleKind == PuzzleKind::plates)
                    for (int i = 0; i < p.plateCount; i++) std::printf("  PL %d,%d order=%d act=%d\n", p.plates[i].tx, p.plates[i].ty, p.plates[i].order, p.plates[i].activated);
                if (r.puzzleKind == PuzzleKind::mirror_beam) {
                    std::printf("  BEAM em=%d,%d dir=%d tg=%d,%d\n", p.emitterTx, p.emitterTy, p.emitterDir, p.targetTx, p.targetTy);
                    for (int i = 0; i < p.mirrorCount; i++) std::printf("  M %d,%d %d\n", p.mirrors[i].tx, p.mirrors[i].ty, p.mirrors[i].slash ? 1 : 0);
                }
                if (r.puzzleKind == PuzzleKind::block_push) {
                    for (int i = 0; i < p.blockCount; i++) std::printf("  BLK %d,%d init=%d,%d\n", p.blocks[i].tx, p.blocks[i].ty, p.blocks[i].initialTx, p.blocks[i].initialTy);
                    for (int i = 0; i < p.goalCount; i++) std::printf("  G %d,%d\n", p.goals[i].tx, p.goals[i].ty);
                    std::printf("  RESET %d,%d\n", p.resetTx, p.resetTy);
                }
                if (r.puzzleKind == PuzzleKind::lights_out)
                    for (int i = 0; i < p.lightCount; i++) std::printf("  LT %d,%d g=%d,%d lit=%d\n", p.lights[i].tx, p.lights[i].ty, p.lights[i].gx, p.lights[i].gy, p.lights[i].lit);
                if (r.puzzleKind == PuzzleKind::memory_simon) {
                    std::printf("  SIMON ");
                    for (int i = 0; i < p.simonLen; i++) std::printf(i ? ",%d" : "%d", p.simonSeq[i]);
                    std::printf(" prog=%d\n", p.simonProgress);
                }
            }
            for (int i = 0; i < r.hallwayDoorCount; i++) {
                const auto& h = r.hallwayDoors[i];
                std::printf("  HD %d %d,%d -> %d,%d spawn=%d,%d ret=%d,%d gate=%d\n", h.dir, h.tx, h.ty, h.targetGx, h.targetGy, h.spawnX, h.spawnY, h.returnX, h.returnY, h.isBossGate);
            }
        }
    }
}

int main(int argc, char** argv) {
    static FloorData f;
    for (int a = 1; a < argc; a++) {
        int y, m, d;
        std::sscanf(argv[a], "%d-%d-%d", &y, &m, &d);
        uint32_t dateNum = (uint32_t)(y * 10000 + m * 100 + d);
        for (int lvl = 0; lvl < 7; lvl++) {
            uint32_t seed = deriveSeed(dateNum, lvl + 1, (int)0x9e3779b9u);
            f = FloorData{};
            generateFloor(f, lvl, seed);
            dump(argv[a], lvl, seed, f);
        }
    }
    return 0;
}

#include "core/save.hpp"
SaveManager g_save;
void SaveManager::discoverItem(const char*) {}
void SaveManager::persist() {}
