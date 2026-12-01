#pragma once
#include <cstdint>

// Local port of the Steamworks achievements (the co-op ones are omitted: DS has no multiplayer). Order matches the Achievements screen.
namespace Ach {

enum Id : uint8_t {
    FIRST_BLOOD = 0,
    BOSS_SLAYER,
    FLOOR_3,
    FLOOR_6,
    EVERHEART_RESTORED,
    SOLO_CHAMPION,
    HOARDER,
    LORE_SEEKER,
    ITEM_COLLECTOR,
    JOURNAL_MASTER,
    SECRET_ARSENAL,
    PERSISTENT,
    PINCUSHION,
    FRUGAL,
    PACIFIST,
    NO_HEAL,
    SPEEDRUNNER,
    SOLO_FULL_CLEAR,
    COUNT
};

struct Def {
    const char* apiName; // Steamworks API name
    const char* name;
    const char* desc;
};

extern const Def DEFS[COUNT];

bool isUnlocked(Id id);
int unlockedCount();
// No-op when already unlocked or when any cheat is enabled. Queues an in-game notification.
void unlock(Id id);
// Pops the next queued "achievement unlocked" notification
bool popPending(Id& out);

void recordDeath();     // PERSISTENT: 100 deaths
void recordSpikeStab(); // PINCUSHION: 50 spike stabs
void checkJournal();    // LORE_SEEKER / ITEM_COLLECTOR / JOURNAL_MASTER / SECRET_ARSENAL

} // namespace Ach
