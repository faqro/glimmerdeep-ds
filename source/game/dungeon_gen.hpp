#pragma once
#include "types.hpp"
#include "../core/rng.hpp"

namespace Game {

// playerCount is the number of co-op players the floor is generated for (Phaser DungeonGenerator: combat rooms hold more enemies)
void generateFloor(FloorData& out, int levelIndex, uint32_t floorSeed, int playerCount = 1);
void generateTutorialFloor(FloorData& out, uint32_t floorSeed);
void generateTestFloor(FloorData& out, uint32_t floorSeed);
InventoryItem createItemInstance(const char* itemId);
const char* rollRandomItemId(SeededRandom& rng, bool includeWeapons = true);

} // namespace Game
