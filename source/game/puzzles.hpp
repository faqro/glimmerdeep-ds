#pragma once
#include "types.hpp"
#include "../core/rng.hpp"

namespace Game {

// Faithful port of DungeonGenerator.populateRoom puzzle/secret branches (consumes floorRng exactly like Phaser).
void populatePuzzleLayout(RoomData& r, SeededRandom& floorRng, bool secretRoom);
// Tutorial room 6: three numbered plates (3,7) (5,4) (7,7)
void populateTutorialPuzzle(RoomData& r);
// Puzzle/secret/maze room obstacle tiles (solid wall blocks drawn with an accent)
bool puzzleTileSolid(const RoomData& r, int tx, int ty);
// Push-block puzzle blocks (collision only; drawn as sprites)
bool puzzleBlockSolid(const RoomData& r, int tx, int ty);

} // namespace Game
