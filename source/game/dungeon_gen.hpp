#pragma once
#include "types.hpp"
#include "../core/rng.hpp"

namespace Game {

void generateFloor(FloorData& out, int levelIndex, uint32_t floorSeed);
void generateTutorialFloor(FloorData& out, uint32_t floorSeed);
void generateTestFloor(FloorData& out, uint32_t floorSeed);
InventoryItem createItemInstance(const char* itemId);
const char* rollRandomItemId(SeededRandom& rng, bool includeWeapons = true);

} // namespace Game
