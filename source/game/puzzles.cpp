#include "puzzles.hpp"
#include <initializer_list>

namespace Game {

namespace {

struct P2 { int8_t tx, ty; };
struct M3 { int8_t tx, ty; char o; }; // 's' = slash, 'b' = backslash

enum Dir : uint8_t { DIR_N = 0, DIR_S = 1, DIR_E = 2, DIR_W = 3 };

void setObstacles(PuzzleLayout& p, std::initializer_list<P2> list) {
    p.obstacleCount = 0;
    for (const auto& o : list) {
        if (p.obstacleCount < 10) p.obstacles[p.obstacleCount++] = { o.tx, o.ty };
    }
}

void setPlates(PuzzleLayout& p, std::initializer_list<P2> list) {
    p.plateCount = 0;
    for (const auto& o : list) {
        if (p.plateCount < 8) {
            PuzzlePlate& pl = p.plates[p.plateCount];
            pl.tx = o.tx;
            pl.ty = o.ty;
            pl.order = (uint8_t)(p.plateCount + 1);
            pl.activated = false;
            p.plateCount++;
        }
    }
}

void setBeam(PuzzleLayout& p, int ex, int ey, Dir dir, int tx, int ty, std::initializer_list<M3> mirrors) {
    p.emitterTx = (int8_t)ex;
    p.emitterTy = (int8_t)ey;
    p.emitterDir = dir;
    p.targetTx = (int8_t)tx;
    p.targetTy = (int8_t)ty;
    p.mirrorCount = 0;
    for (const auto& m : mirrors) {
        if (p.mirrorCount < 10) p.mirrors[p.mirrorCount++] = { m.tx, m.ty, m.o == 's' };
    }
}

void setBlocks(PuzzleLayout& p, std::initializer_list<P2> goals, std::initializer_list<P2> blocks) {
    p.goalCount = 0;
    for (const auto& g : goals) {
        if (p.goalCount < 3) p.goals[p.goalCount++] = { g.tx, g.ty };
    }
    p.blockCount = 0;
    for (const auto& b : blocks) {
        if (p.blockCount < 3) p.blocks[p.blockCount++] = { b.tx, b.ty, b.tx, b.ty };
    }
    p.resetTx = 2;
    p.resetTy = 8;
}

void toggleLightsAt(PuzzleLayout& p, int cx, int cy) {
    for (int i = 0; i < p.lightCount; i++) {
        auto& c = p.lights[i];
        int d = (c.gx > cx ? c.gx - cx : cx - c.gx) + (c.gy > cy ? c.gy - cy : cy - c.gy);
        if (d <= 1) c.lit = !c.lit;
    }
}

void populateSecret(RoomData& r, SeededRandom& floorRng) {
    r.cleared = false;
    r.puzzleSolved = false;
    static const PuzzleKind kinds[5] = { PuzzleKind::plates, PuzzleKind::mirror_beam, PuzzleKind::block_push, PuzzleKind::lights_out, PuzzleKind::memory_simon };
    PuzzleKind kind = floorRng.pick(kinds);
    r.puzzleKind = kind;
    PuzzleLayout& p = r.puzzle;
    p = PuzzleLayout{};

    if (kind == PuzzleKind::plates) {
        setObstacles(p, { {3,2},{3,3},{7,2},{7,3},{3,7},{3,8},{7,7},{7,8},{5,3},{5,7} });
        setPlates(p, { {2,2},{8,8},{8,2},{2,8},{4,4},{6,6},{6,4},{4,6} });
    } else if (kind == PuzzleKind::mirror_beam) {
        setObstacles(p, { {3,3},{3,4},{6,5},{7,3},{4,7},{6,7} });
        setBeam(p, 1, 2, DIR_E, 9, 8, {
            {4,2,'s'},{4,5,'s'},{2,5,'b'},{2,8,'b'},{5,8,'s'},
            {5,2,'s'},{8,2,'s'},{8,6,'b'},{7,6,'b'},{7,8,'s'} });
    } else if (kind == PuzzleKind::block_push) {
        setObstacles(p, { {4,3},{6,3},{4,7},{6,7},{5,4} });
        setBlocks(p, { {8,3},{8,7},{2,3} }, { {3,4},{3,6},{7,5} });
    } else if (kind == PuzzleKind::lights_out) {
        p.lightCount = 0;
        for (int gy = 0; gy < 3; gy++) {
            for (int gx = 0; gx < 3; gx++) {
                PuzzleLight& c = p.lights[p.lightCount++];
                c.tx = (int8_t)(4 + gx);
                c.ty = (int8_t)(4 + gy);
                c.gx = (int8_t)gx;
                c.gy = (int8_t)gy;
                c.lit = true;
            }
        }
        int moves[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
        floorRng.shuffle(moves, 9);
        int numScramble = floorRng.range(4, 6);
        for (int i = 0; i < numScramble; i++) {
            int idx = moves[i];
            toggleLightsAt(p, idx % 3, idx / 3);
        }
        bool allLit = true;
        for (int i = 0; i < p.lightCount; i++) if (!p.lights[i].lit) allLit = false;
        if (allLit) {
            toggleLightsAt(p, 1, 1);
            toggleLightsAt(p, 0, 0);
        }
    } else {
        p.simonLen = 6;
        for (int i = 0; i < 6; i++) p.simonSeq[i] = (uint8_t)floorRng.range(0, 3);
        p.simonProgress = 0;
    }
}

void populatePuzzleRoom(RoomData& r, SeededRandom& floorRng) {
    r.puzzleSolved = false;
    static const PuzzleKind kinds[3] = { PuzzleKind::plates, PuzzleKind::mirror_beam, PuzzleKind::block_push };
    PuzzleKind kind = floorRng.pick(kinds);
    r.puzzleKind = kind;
    int variant = floorRng.range(0, 3);
    PuzzleLayout& p = r.puzzle;
    p = PuzzleLayout{};

    if (kind == PuzzleKind::plates) {
        if (variant == 0) {
            setObstacles(p, { {4,4},{6,4},{4,6},{6,6} });
            setPlates(p, { {2,2},{8,8},{8,2},{2,8} });
        } else if (variant == 1) {
            setObstacles(p, { {4,3},{6,3},{4,7},{6,7} });
            setPlates(p, { {2,3},{8,7},{2,7},{8,3} });
        } else if (variant == 2) {
            setObstacles(p, { {3,4},{5,3},{7,4},{4,7},{6,7} });
            setPlates(p, { {2,2},{8,2},{5,6},{2,8},{8,8} });
        } else {
            setObstacles(p, { {3,3},{3,7},{7,3},{7,7},{5,4},{5,6} });
            setPlates(p, { {2,2},{6,5},{4,5},{8,2},{8,8} });
        }
    } else if (kind == PuzzleKind::mirror_beam) {
        if (variant == 0) {
            setObstacles(p, { {2,7},{7,7},{8,6},{5,3} });
            setBeam(p, 2, 4, DIR_E, 9, 8, {
                {4,4,'b'},{4,2,'b'},{8,2,'s'},{8,4,'b'},{6,4,'b'},{6,8,'s'},{4,7,'b'} });
        } else if (variant == 1) {
            setObstacles(p, { {8,5},{1,4},{8,9},{4,3} });
            setBeam(p, 2, 8, DIR_N, 9, 2, {
                {2,2,'b'},{6,2,'s'},{6,7,'b'},{3,7,'s'},{3,4,'b'},{8,4,'b'},{8,2,'b'},{8,7,'s'} });
        } else if (variant == 2) {
            setObstacles(p, { {4,3},{6,7},{3,6},{7,6} });
            setBeam(p, 1, 3, DIR_E, 9, 7, {
                {2,3,'s'},{2,8,'s'},{5,8,'b'},{5,2,'b'},{8,2,'s'},{8,7,'s'},{7,8,'b'} });
        } else {
            setObstacles(p, { {5,3},{3,5},{7,6},{5,7},{2,4} });
            setBeam(p, 9, 3, DIR_W, 2, 8, {
                {7,3,'s'},{7,2,'b'},{3,2,'b'},{3,4,'s'},{6,4,'s'},{6,8,'b'},{4,8,'s'},{4,6,'s'},{2,6,'b'} });
        }
    } else {
        if (variant == 0) {
            setObstacles(p, { {3,4},{5,4},{7,4},{5,6} });
            setBlocks(p, { {3,2},{7,2} }, { {3,6},{7,6} });
        } else if (variant == 1) {
            setObstacles(p, { {4,3},{6,3},{4,6},{6,6},{5,4} });
            setBlocks(p, { {3,2},{5,2},{7,2} }, { {3,7},{5,7},{7,7} });
        } else if (variant == 2) {
            setObstacles(p, { {3,4},{4,4},{6,4},{7,4},{4,7},{6,7} });
            setBlocks(p, { {2,2},{5,2},{8,2} }, { {3,6},{5,6},{7,6} });
        } else {
            setObstacles(p, { {3,3},{4,3},{6,5},{7,5},{3,7},{4,7} });
            setBlocks(p, { {2,2},{7,2},{8,8} }, { {2,6},{5,4},{7,7} });
        }
    }
}

} // namespace

void populatePuzzleLayout(RoomData& r, SeededRandom& floorRng, bool secretRoom) {
    if (secretRoom) populateSecret(r, floorRng);
    else populatePuzzleRoom(r, floorRng);
}

void populateTutorialPuzzle(RoomData& r) {
    r.puzzleKind = PuzzleKind::plates;
    r.puzzleSolved = false;
    r.puzzle = PuzzleLayout{};
    setPlates(r.puzzle, { {3,7},{5,4},{7,7} });
}

bool puzzleTileSolid(const RoomData& r, int tx, int ty) {
    if (r.type != RoomType::puzzle && r.type != RoomType::secret && r.type != RoomType::maze) return false;
    for (int i = 0; i < r.puzzle.obstacleCount; i++) {
        if (r.puzzle.obstacles[i].tx == tx && r.puzzle.obstacles[i].ty == ty) return true;
    }
    return false;
}

bool puzzleBlockSolid(const RoomData& r, int tx, int ty) {
    if ((r.type != RoomType::puzzle && r.type != RoomType::secret) || r.puzzleKind != PuzzleKind::block_push) return false;
    for (int i = 0; i < r.puzzle.blockCount; i++) {
        if (r.puzzle.blocks[i].tx == tx && r.puzzle.blocks[i].ty == ty) return true;
    }
    return false;
}

} // namespace Game
