#include "achievements.hpp"
#include "../core/save.hpp"
#include "../data/enemies.hpp"
#include "../data/weapons.hpp"
#include "../data/items.hpp"

namespace Ach {

const Def DEFS[COUNT] = {
    { "ACH_FIRST_BLOOD", "First Blood", "Defeat your first enemy" },
    { "ACH_BOSS_SLAYER", "Boss Slayer", "Defeat a floor boss" },
    { "ACH_FLOOR_3", "Dungeon Champion", "Reach Floor 3" },
    { "ACH_FLOOR_6", "Dungeon God", "Reach Floor 6" },
    { "ACH_EVERHEART_RESTORED", "Everheart Restored", "Defeat the Crawling Chaos" },
    { "ACH_SOLO_CHAMPION", "Solo Champion", "Defeat the game in Solo mode" },
    { "ACH_HOARDER", "Hoarder", "Gather 50+ shards in a single run" },
    { "ACH_LORE_SEEKER", "Lore Seeker", "Discover 10+ entries in the Lore Journal" },
    { "ACH_ITEM_COLLECTOR", "Item Collector", "Discover every item in the Lore Journal." },
    { "ACH_JOURNAL_MASTER", "Journal Master", "Discover every enemy, boss, and item in the Lore Journal." },
    { "ACH_SECRET_ARSENAL", "Secret Arsenal", "Discover every secret weapon." },
    { "ACH_PERSISTENT", "Persistent", "Die 100 times." },
    { "ACH_PINCUSHION", "Pincushion", "Get stabbed 50 times by spikes." },
    { "ACH_FRUGAL", "Frugal", "Beat the game without buying anything from a merchant." },
    { "ACH_PACIFIST", "Pacifist", "Beat the game without hurting any enemies yourself." },
    { "ACH_NO_HEAL", "No Heal", "Beat the game without healing at all." },
    { "ACH_SPEEDRUNNER", "Speedrunner", "Beat the game in under 30 minutes." },
    { "ACH_SOLO_FULL_CLEAR", "Complete Mastery", "Beat the game while clearing every room in every level." },
};

namespace {

constexpr int PENDING_MAX = 4;
Id s_pending[PENDING_MAX];
int s_pendingCount = 0;

bool cheating() { return g_save.settings().cheatMode != CheatMode::off; }

} // namespace

bool isUnlocked(Id id) { return (g_save.achievements() >> id) & 1u; }

int unlockedCount() {
    int n = 0;
    for (int i = 0; i < COUNT; i++) if (isUnlocked((Id)i)) n++;
    return n;
}

void unlock(Id id) {
    if (isUnlocked(id) || cheating()) return;
    g_save.achievements() |= (1u << id);
    g_save.markDirty();
    if (s_pendingCount < PENDING_MAX) s_pending[s_pendingCount++] = id;
}

bool popPending(Id& out) {
    if (s_pendingCount == 0) return false;
    out = s_pending[0];
    for (int i = 1; i < s_pendingCount; i++) s_pending[i - 1] = s_pending[i];
    s_pendingCount--;
    return true;
}

void recordDeath() {
    if (cheating()) return;
    uint16_t& n = g_save.totalDeaths();
    if (n < 65535) n++;
    g_save.markDirty();
    if (n >= 100) unlock(PERSISTENT);
}

void recordSpikeStab() {
    if (cheating()) return;
    uint16_t& n = g_save.spikeStabs();
    if (n < 65535) n++;
    g_save.markDirty();
    if (n >= 50) unlock(PINCUSHION);
}

void checkJournal() {
    const int weapons = (int)Data::WEAPONS.size();
    const int others = (int)Data::CONSUMABLES.size() + (int)Data::ARTIFACTS.size();
    const int enemies = (int)Data::ENEMIES.size();
    const int bosses = (int)Data::BOSSES.size();

    int total = 0, weaponsFound = 0, othersFound = 0, enemiesFound = 0, bossesFound = 0;
    bool secretsAll = false, anySecret = false;
    for (int i = 0; i < enemies; i++) if (g_save.isEnemyDiscovered(i)) enemiesFound++;
    for (int i = 0; i < bosses; i++) if (g_save.isBossDiscovered(i)) bossesFound++;
    secretsAll = true;
    for (int i = 0; i < weapons; i++) {
        const bool found = g_save.isWeaponDiscovered(i);
        if (found) weaponsFound++;
        if (Data::WEAPONS[i].rarity == Data::Rarity::secret) {
            anySecret = true;
            if (!found) secretsAll = false;
        }
    }
    for (int i = 0; i < others; i++) if (g_save.isOtherItemDiscovered(i)) othersFound++;
    total = enemiesFound + bossesFound + weaponsFound + othersFound;

    if (total >= 10) unlock(LORE_SEEKER);
    if (anySecret && secretsAll) unlock(SECRET_ARSENAL);
    if (weaponsFound == weapons && othersFound == others) {
        unlock(ITEM_COLLECTOR);
        if (enemiesFound == enemies && bossesFound == bosses) unlock(JOURNAL_MASTER);
    }
}

} // namespace Ach
