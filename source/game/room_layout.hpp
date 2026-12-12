#pragma once
#include "types.hpp"
#include "../data/room_templates.hpp"

// Room construction rules shared by collision, tilemap building and rendering (GameScene.loadRoom).
namespace Game {

constexpr int TEST_EXIT_TY = 16;
constexpr int TEST_DIVIDER_TX = 20;
constexpr int TEST_CRATE_TY = 26;

inline const Data::RoomTemplate& roomTemplate(const RoomData& r) {
    return Data::ROOM_TEMPLATES[r.templateId % Data::ROOM_TEMPLATES.size()];
}

// Template pillars + crates appear in every normal room except start/boss/healing/puzzle/maze/anvil/secret, tutorial, test room and shop-only merchants.
inline bool roomHasTemplatePillars(const RoomData& r) {
    return !r.isTestRoom && !r.isTutorial && r.type != RoomType::start && r.type != RoomType::boss &&
           (r.type != RoomType::merchant || r.enemyCount > 0) && r.type != RoomType::healing && r.type != RoomType::puzzle &&
           r.type != RoomType::maze && r.type != RoomType::anvil && r.type != RoomType::secret;
}

inline bool roomHasTemplateHazards(const RoomData& r) { return r.type == RoomType::hazard && !r.isTutorial; }

inline bool roomHasSpikes(const RoomData& r) {
    return (r.type == RoomType::hazard || r.type == RoomType::combat) && !r.isTutorial;
}

inline bool roomHasProps(const RoomData& r) { return r.hallwayDoorCount == 0 && !r.isTestRoom && !r.isTutorial; }

// Template objects near the merchant counter (88,76) are skipped in merchant rooms.
inline bool nearMerchantCounter(const RoomData& r, int tx, int ty) {
    if (r.type != RoomType::merchant) return false;
    int px = tx * 16 + 8, py = ty * 16 + 8;
    int dx = px > 88 ? px - 88 : 88 - px;
    int dy = py > 76 ? py - 76 : 76 - py;
    return dx < 18 && dy < 18;
}

inline bool templatePillarAt(const RoomData& r, int tx, int ty) {
    if (!roomHasTemplatePillars(r)) return false;
    const auto& tpl = roomTemplate(r);
    for (int i = 0; i < tpl.pillarCount; i++) {
        if (tpl.pillars[i].tx == tx && tpl.pillars[i].ty == ty && !nearMerchantCounter(r, tx, ty)) return true;
    }
    return false;
}

// Crates are tracked by their index in the room's crate list (template crates, tutorial step 4, test room row).
inline int crateIndexAt(const RoomData& r, int tx, int ty) {
    if (r.isTestRoom) return (ty == TEST_CRATE_TY && tx >= 3 && tx <= 5) ? tx - 3 : -1;
    if (r.isTutorial) {
        if (r.tutorialStep != 4 || (tx != 4 || (ty != 3 && ty != 7))) return -1;
        return ty == 3 ? 0 : 1;
    }
    if (!roomHasTemplatePillars(r)) return -1;
    const auto& tpl = roomTemplate(r);
    for (int i = 0; i < tpl.crateCount; i++) {
        if (tpl.crates[i].tx == tx && tpl.crates[i].ty == ty && !nearMerchantCounter(r, tx, ty)) return i;
    }
    return -1;
}

inline bool crateSolidAt(const RoomData& r, int tx, int ty) {
    int i = crateIndexAt(r, tx, ty);
    return i >= 0 && (r.brokenCratesMask & (1u << i)) == 0;
}

// Calls f(index, tx, ty) for every crate position of the room (broken ones included); stops early if f returns true.
template <class F>
inline void forEachRoomCrate(const RoomData& r, F f) {
    if (r.isTestRoom) {
        for (int i = 0; i < 3; i++) if (f(i, 3 + i, TEST_CRATE_TY)) return;
    } else if (r.isTutorial) {
        if (r.tutorialStep == 4) {
            if (f(0, 4, 3)) return;
            f(1, 4, 7);
        }
    } else if (roomHasTemplatePillars(r)) {
        const auto& tpl = roomTemplate(r);
        for (int i = 0; i < tpl.crateCount; i++) {
            if (nearMerchantCounter(r, tpl.crates[i].tx, tpl.crates[i].ty)) continue;
            if (f(i, (int)tpl.crates[i].tx, (int)tpl.crates[i].ty)) return;
        }
    }
}

// Pillars of the revive/heal kind occupy 2x2 tiles (tx..tx+1, ty..ty+1).
inline bool bigPillarAt(const RoomData& r, int tx, int ty) {
    for (int i = 0; i < r.healingPillarCount; i++) {
        const auto& p = r.healingPillars[i];
        if (tx >= p.tx && tx <= p.tx + 1 && ty >= p.ty && ty <= p.ty + 1) return true;
    }
    return false;
}

inline bool tutorialPillarAt(const RoomData& r, int tx, int ty) {
    if (!r.isTutorial) return false;
    if (r.tutorialStep == 5) return tx == 4 && (ty == 3 || ty == 7);
    if (r.tutorialStep == 8) return tx == 4 && (ty == 4 || ty == 6);
    return false;
}

// Door tile kinds on the room border. Returns true if (tx,ty) is an open doorway tile (ignores lock state).
inline bool borderDoorOpen(const RoomData& r, int tx, int ty, bool bossGateOpen) {
    const int w = r.widthTiles, h = r.heightTiles;
    if (r.hallwayDoorCount > 0) {
        for (int i = 0; i < r.hallwayDoorCount; i++) {
            const auto& hd = r.hallwayDoors[i];
            if (hd.tx == tx && hd.ty == ty) return !hd.isBossGate || bossGateOpen;
        }
        return false;
    }
    if (r.isTestRoom) return tx == 0 && ty == TEST_EXIT_TY;
    if (ty == 0 && tx == 5) return r.connN || (r.secretN && r.secretRevealed);
    if (ty == h - 1 && tx == 5) return r.connS || (r.secretS && r.secretRevealed);
    if (tx == 0 && ty == 5) return r.connW || (r.secretW && r.secretRevealed) || r.tutorialSkipDoor;
    if (tx == w - 1 && ty == 5) return r.connE || (r.secretE && r.secretRevealed) || r.tutorialExitDoor;
    return false;
}

} // namespace Game
