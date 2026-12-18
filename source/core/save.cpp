#include "save.hpp"
#include "../data/enemies.hpp"
#include "../data/weapons.hpp"
#include "../data/items.hpp"
#include "../game/achievements.hpp"
#include <fat.h>
#include <nds.h>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <string_view>

SaveManager g_save;

static constexpr const char* SAVE_PATH = "fat:/glimmerdeep.sav";
static constexpr int WEAPON_COUNT = (int)Data::WEAPONS.size();
static constexpr int CONSUMABLE_COUNT = (int)Data::CONSUMABLES.size();
static constexpr int ARTIFACT_COUNT = (int)Data::ARTIFACTS.size();

namespace {

struct JournalV2 {
    uint64_t enemiesDiscovered;
    uint16_t bossesDiscovered;
    uint64_t weaponsDiscovered;
    uint64_t itemsDiscovered;
    uint32_t bestSoloTimeMs;
    uint16_t runsCompleted;
    uint16_t runsAttempted;
};
// GameSettings as stored up to v9, before autoAim was appended
struct LegacySettings {
    bool muted;
    uint8_t musicVolume;
    uint8_t sfxVolume;
    bool screenShake;
    bool reservedParticles;
    bool showControlHints;
    bool speedrunCounter;
    bool autoFaceMove;
    bool tutorialCompleted;
    CheatMode cheatMode;
};
static_assert(sizeof(LegacySettings) == 10, "legacy settings layout");

GameSettings upgradeSettings(const LegacySettings& s) {
    GameSettings g;
    g.muted = s.muted;
    g.musicVolume = s.musicVolume;
    g.sfxVolume = s.sfxVolume;
    g.screenShake = s.screenShake;
    g.reservedParticles = s.reservedParticles;
    g.showControlHints = s.showControlHints;
    g.speedrunCounter = s.speedrunCounter;
    g.autoFaceMove = s.autoFaceMove;
    g.tutorialCompleted = s.tutorialCompleted;
    g.cheatMode = s.cheatMode;
    return g;
}

struct SaveV2 { uint32_t magic; uint16_t version; LegacySettings settings; JournalV2 journal; };

struct SaveV4 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    uint32_t checksum;
};

struct SaveV5 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    LeaderboardEntry leaderboardEasy[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount;
    uint16_t runsCompletedEasy;
    uint32_t checksum;
};

struct SaveV6 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    LeaderboardEntry leaderboardEasy[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount;
    uint16_t runsCompletedEasy;
    RunEntry allRuns[LEGACY_LEADERBOARD_MAX];
    uint8_t allRunsCount;
    uint32_t checksum;
};

struct SaveV7 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    LeaderboardEntry leaderboardEasy[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount;
    uint16_t runsCompletedEasy;
    RunEntry allRuns[LEGACY_LEADERBOARD_MAX];
    uint8_t allRunsCount;
    uint32_t achievements;
    uint16_t totalDeaths;
    uint16_t spikeStabs;
    uint32_t checksum;
};

struct SaveV8 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    LeaderboardEntry leaderboardEasy[LEGACY_LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount;
    uint16_t runsCompletedEasy;
    RunEntry allRuns[LEGACY_LEADERBOARD_MAX];
    uint8_t allRunsCount;
    uint32_t achievements;
    uint16_t totalDeaths;
    uint16_t spikeStabs;
    uint16_t leaderboardNames[LEGACY_LEADERBOARD_MAX];
    uint16_t leaderboardEasyNames[LEGACY_LEADERBOARD_MAX];
    uint16_t allRunsNames[LEGACY_LEADERBOARD_MAX];
    uint32_t checksum;
};

struct SaveV9 {
    uint32_t magic;
    uint16_t version;
    LegacySettings settings;
    JournalSave journal;
    NyarHistorySave nyar;
    PackedBoardEntry leaderboard[LEADERBOARD_MAX];
    uint8_t leaderboardCount;
    PackedBoardEntry leaderboardEasy[LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount;
    uint16_t runsCompletedEasy;
    PackedRunEntry allRuns[LEADERBOARD_MAX];
    uint8_t allRunsCount;
    uint32_t achievements;
    uint16_t totalDeaths;
    uint16_t spikeStabs;
    uint32_t checksum;
};

// Legacy boards stored 32-bit times/kills; names were absent before v8
void convertBoard(PackedBoardEntry* dst, const LeaderboardEntry* src, const uint16_t* names, int n) {
    for (int i = 0; i < n; i++) dst[i] = packBoardEntry(src[i].elapsedMs, src[i].kills, names ? names[i] : 0);
}
void convertRuns(PackedRunEntry* dst, const RunEntry* src, const uint16_t* names, int n) {
    for (int i = 0; i < n; i++) dst[i] = packRunEntry(src[i], names ? names[i] : 0);
}

// Legacy saves only kept bitmasks, so discovery order falls back to index order.
void rebuildOrder(JournalSave& j) {
    j.enemyOrderCount = j.bossOrderCount = j.itemOrderCount = 0;
    for (int i = 0; i < (int)Data::ENEMIES.size(); i++)
        if (j.enemiesDiscovered & (1ULL << i)) j.enemyOrder[j.enemyOrderCount++] = (uint8_t)i;
    for (int i = 0; i < (int)Data::BOSSES.size(); i++)
        if (j.bossesDiscovered & (1u << i)) j.bossOrder[j.bossOrderCount++] = (uint8_t)i;
    for (int i = 0; i < WEAPON_COUNT; i++)
        if (j.weaponsDiscovered & (1ULL << i)) j.itemOrder[j.itemOrderCount++] = (uint8_t)i;
    for (int i = 0; i < CONSUMABLE_COUNT + ARTIFACT_COUNT; i++)
        if (j.itemsDiscovered & (1ULL << i)) j.itemOrder[j.itemOrderCount++] = (uint8_t)(WEAPON_COUNT + i);
}

int unifiedItemIndex(const char* id) {
    for (int i = 0; i < WEAPON_COUNT; i++)
        if (std::string_view(id) == Data::WEAPONS[i].id) return i;
    for (int i = 0; i < CONSUMABLE_COUNT; i++)
        if (std::string_view(id) == Data::CONSUMABLES[i].id) return WEAPON_COUNT + Data::journalIndexOfConsumable(i);
    for (int i = 0; i < ARTIFACT_COUNT; i++)
        if (std::string_view(id) == Data::ARTIFACTS[i].id) return WEAPON_COUNT + Data::journalIndexOfArtifact(i);
    return -1;
}

uint32_t checksumOf(const SaveData& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveData, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

uint32_t checksumOfV4(const SaveV4& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV4, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

uint32_t checksumOfV5(const SaveV5& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV5, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

uint32_t checksumOfV6(const SaveV6& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV6, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

uint32_t checksumOfV7(const SaveV7& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV7, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

uint32_t checksumOfV8(const SaveV8& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV8, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static_assert(sizeof(SaveData) <= 512, "save must fit the smallest (512 byte) cartridge EEPROM");

uint32_t checksumOfV9(const SaveV9& d) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&d);
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < offsetof(SaveV9, checksum); i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

} // namespace

void SaveManager::init() {
    fatReady_ = fatInitDefault();
    // Only probe cartridge backup memory when the ROM carries a real game code (emulator build). Homebrew ('####') ROMs run from a flash
    // cart, where slot-1 SPI traffic is meaningless and saves live on the SD card instead.
    const char c0 = __NDSHeader->gameCode[0];
    cartType_ = 0;
    if (c0 != '#' && c0 != 0) {
        sysSetCardOwner(BUS_OWNER_ARM9);
        cartType_ = cardEepromGetType();
    }
    load();
}

// Validates a raw save image (current v8 with checksum, or legacy v1-v7) and converts it into `out`.
bool SaveManager::accept(const uint8_t* buf, size_t len, SaveData& out) {
    if (len < sizeof(uint32_t) + sizeof(uint16_t)) return false;
    uint32_t magic;
    uint16_t ver;
    std::memcpy(&magic, buf, sizeof(magic));
    std::memcpy(&ver, buf + sizeof(magic), sizeof(ver));
    if (magic != 0x474C4D52u) return false;
    if (ver == 10) {
        if (len < sizeof(SaveData)) return false;
        SaveData tmp;
        std::memcpy(&tmp, buf, sizeof(tmp));
        if (tmp.checksum != checksumOf(tmp) || tmp.leaderboardCount > LEADERBOARD_MAX || tmp.leaderboardEasyCount > LEADERBOARD_MAX ||
            tmp.allRunsCount > LEADERBOARD_MAX) return false;
        out = tmp;
        return true;
    }
    if (ver == 9) {
        if (len < sizeof(SaveV9)) return false;
        SaveV9 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV9(old) || old.leaderboardCount > LEADERBOARD_MAX || old.leaderboardEasyCount > LEADERBOARD_MAX ||
            old.allRunsCount > LEADERBOARD_MAX) return false;
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        std::memcpy(tmp.leaderboard, old.leaderboard, sizeof(tmp.leaderboard));
        tmp.leaderboardCount = old.leaderboardCount;
        std::memcpy(tmp.leaderboardEasy, old.leaderboardEasy, sizeof(tmp.leaderboardEasy));
        tmp.leaderboardEasyCount = old.leaderboardEasyCount;
        tmp.runsCompletedEasy = old.runsCompletedEasy;
        std::memcpy(tmp.allRuns, old.allRuns, sizeof(tmp.allRuns));
        tmp.allRunsCount = old.allRunsCount;
        tmp.achievements = old.achievements;
        tmp.totalDeaths = old.totalDeaths;
        tmp.spikeStabs = old.spikeStabs;
        out = tmp;
        return true;
    }
    if (ver == 8) {
        if (len < sizeof(SaveV8)) return false;
        SaveV8 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV8(old) || old.leaderboardCount > LEGACY_LEADERBOARD_MAX ||
            old.leaderboardEasyCount > LEGACY_LEADERBOARD_MAX || old.allRunsCount > LEGACY_LEADERBOARD_MAX) return false;
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        convertBoard(tmp.leaderboard, old.leaderboard, old.leaderboardNames, old.leaderboardCount);
        tmp.leaderboardCount = old.leaderboardCount;
        convertBoard(tmp.leaderboardEasy, old.leaderboardEasy, old.leaderboardEasyNames, old.leaderboardEasyCount);
        tmp.leaderboardEasyCount = old.leaderboardEasyCount;
        tmp.runsCompletedEasy = old.runsCompletedEasy;
        convertRuns(tmp.allRuns, old.allRuns, old.allRunsNames, old.allRunsCount);
        tmp.allRunsCount = old.allRunsCount;
        tmp.achievements = old.achievements;
        tmp.totalDeaths = old.totalDeaths;
        tmp.spikeStabs = old.spikeStabs;
        out = tmp;
        return true;
    }
    if (ver == 7) {
        if (len < sizeof(SaveV7)) return false;
        SaveV7 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV7(old) || old.leaderboardCount > LEGACY_LEADERBOARD_MAX || old.leaderboardEasyCount > LEGACY_LEADERBOARD_MAX ||
            old.allRunsCount > LEGACY_LEADERBOARD_MAX) return false;
        SaveData tmp; // entries recorded before names existed keep name 0 ("---")
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        convertBoard(tmp.leaderboard, old.leaderboard, nullptr, old.leaderboardCount);
        tmp.leaderboardCount = old.leaderboardCount;
        convertBoard(tmp.leaderboardEasy, old.leaderboardEasy, nullptr, old.leaderboardEasyCount);
        tmp.leaderboardEasyCount = old.leaderboardEasyCount;
        tmp.runsCompletedEasy = old.runsCompletedEasy;
        convertRuns(tmp.allRuns, old.allRuns, nullptr, old.allRunsCount);
        tmp.allRunsCount = old.allRunsCount;
        tmp.achievements = old.achievements;
        tmp.totalDeaths = old.totalDeaths;
        tmp.spikeStabs = old.spikeStabs;
        out = tmp;
        return true;
    }
    if (ver == 6) {
        if (len < sizeof(SaveV6)) return false;
        SaveV6 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV6(old) || old.leaderboardCount > LEGACY_LEADERBOARD_MAX || old.leaderboardEasyCount > LEGACY_LEADERBOARD_MAX ||
            old.allRunsCount > LEGACY_LEADERBOARD_MAX) return false;
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        convertBoard(tmp.leaderboard, old.leaderboard, nullptr, old.leaderboardCount);
        tmp.leaderboardCount = old.leaderboardCount;
        convertBoard(tmp.leaderboardEasy, old.leaderboardEasy, nullptr, old.leaderboardEasyCount);
        tmp.leaderboardEasyCount = old.leaderboardEasyCount;
        tmp.runsCompletedEasy = old.runsCompletedEasy;
        convertRuns(tmp.allRuns, old.allRuns, nullptr, old.allRunsCount);
        tmp.allRunsCount = old.allRunsCount;
        out = tmp;
        return true;
    }
    if (ver == 5) {
        if (len < sizeof(SaveV5)) return false;
        SaveV5 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV5(old) || old.leaderboardCount > LEGACY_LEADERBOARD_MAX || old.leaderboardEasyCount > LEGACY_LEADERBOARD_MAX) return false;
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        convertBoard(tmp.leaderboard, old.leaderboard, nullptr, old.leaderboardCount);
        tmp.leaderboardCount = old.leaderboardCount;
        convertBoard(tmp.leaderboardEasy, old.leaderboardEasy, nullptr, old.leaderboardEasyCount);
        tmp.leaderboardEasyCount = old.leaderboardEasyCount;
        tmp.runsCompletedEasy = old.runsCompletedEasy;
        out = tmp;
        return true;
    }
    if (ver == 4) {
        if (len < sizeof(SaveV4)) return false;
        SaveV4 old;
        std::memcpy(&old, buf, sizeof(old));
        if (old.checksum != checksumOfV4(old) || old.leaderboardCount > LEGACY_LEADERBOARD_MAX) return false;
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        tmp.nyar = old.nyar;
        convertBoard(tmp.leaderboard, old.leaderboard, nullptr, old.leaderboardCount);
        tmp.leaderboardCount = old.leaderboardCount; // older runs had no difficulty split; they stay on the Normal board
        out = tmp;
        return true;
    }
    if (ver == 3 && len >= offsetof(SaveV9, nyar)) {
        SaveV9 old{};
        std::memcpy(static_cast<void*>(&old), buf, offsetof(SaveV9, nyar));
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        tmp.journal = old.journal;
        out = tmp;
        return true;
    }
    if ((ver == 2 || ver == 1) && len >= sizeof(SaveV2)) {
        SaveV2 old{};
        std::memcpy(&old, buf, sizeof(old));
        SaveData tmp;
        tmp.settings = upgradeSettings(old.settings);
        JournalSave& j = tmp.journal;
        j.enemiesDiscovered = old.journal.enemiesDiscovered;
        j.bossesDiscovered = old.journal.bossesDiscovered;
        j.weaponsDiscovered = old.journal.weaponsDiscovered;
        j.itemsDiscovered = old.journal.itemsDiscovered;
        j.bestSoloTimeMs = old.journal.bestSoloTimeMs;
        j.runsCompleted = old.journal.runsCompleted;
        j.runsAttempted = old.journal.runsAttempted;
        rebuildOrder(j);
        out = tmp;
        return true;
    }
    return false;
}

bool SaveManager::readFat(SaveData& out) {
    if (!fatReady_) return false;
    FILE* f = std::fopen(SAVE_PATH, "rb");
    if (!f) return false;
    uint8_t buf[sizeof(SaveData)];
    size_t n = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    return accept(buf, n, out);
}

bool SaveManager::readCart(SaveData& out) {
    if (cartType_ <= 0) return false;
    uint8_t buf[sizeof(SaveData)];
    cardReadEeprom(0, buf, sizeof(buf), cartType_);
    return accept(buf, sizeof(buf), out);
}

// Flash carts with an SD card keep a file; plain cartridges / emulators keep it in the cartridge's backup memory.
void SaveManager::load() {
    SaveData tmp;
    if (readFat(tmp) || readCart(tmp)) {
        data_ = tmp;
        // Name 0 is an anonymous entry; everything else was typed by the player
        for (int i = 0; i < LEADERBOARD_MAX; i++) {
            if (data_.leaderboard[i].name) data_.leaderboard[i].name = sanitizeName((uint16_t)data_.leaderboard[i].name);
            if (data_.leaderboardEasy[i].name) data_.leaderboardEasy[i].name = sanitizeName((uint16_t)data_.leaderboardEasy[i].name);
            if (data_.allRuns[i].name) data_.allRuns[i].name = sanitizeName((uint16_t)data_.allRuns[i].name);
        }
    }
}

void SaveManager::persist() {
    data_.version = 10;
    data_.checksum = checksumOf(data_);
    dirty_ = false;
    if (data_.checksum == lastWrittenChecksum_) return; // nothing changed since the last write
    lastWrittenChecksum_ = data_.checksum;
    if (fatReady_) {
        FILE* f = std::fopen(SAVE_PATH, "wb");
        if (f) {
            std::fwrite(&data_, 1, sizeof(data_), f);
            std::fclose(f);
        }
    }
    if (cartType_ > 0) {
        if (cartType_ == 3) cardEepromSectorErase(0);
        cardWriteEeprom(0, reinterpret_cast<uint8_t*>(&data_), sizeof(data_), cartType_);
    }
}

void SaveManager::addLeaderboardEntry(BoardDifficulty d, uint32_t elapsedMs, uint32_t kills, uint16_t name) {
    const bool easy = d == BoardDifficulty::easy;
    PackedBoardEntry* board = easy ? data_.leaderboardEasy : data_.leaderboard;
    uint8_t& count = easy ? data_.leaderboardEasyCount : data_.leaderboardCount;
    const PackedBoardEntry e = packBoardEntry(elapsedMs, kills, name ? sanitizeName(name) : 0);
    int n = count;
    int pos = n;
    for (int i = 0; i < n; i++) {
        if (e.centis < board[i].centis) { pos = i; break; }
    }
    if (pos >= LEADERBOARD_MAX) return;
    if (n < LEADERBOARD_MAX) n++;
    for (int i = n - 1; i > pos; i--) board[i] = board[i - 1];
    board[pos] = e;
    count = (uint8_t)n;
    persist();
}

void SaveManager::removeLeaderboardEntry(BoardDifficulty d, int i) {
    const bool easy = d == BoardDifficulty::easy;
    PackedBoardEntry* board = easy ? data_.leaderboardEasy : data_.leaderboard;
    uint8_t& count = easy ? data_.leaderboardEasyCount : data_.leaderboardCount;
    if (i < 0 || i >= count) return;
    for (int k = i; k < count - 1; k++) board[k] = board[k + 1];
    count--;
    board[count] = PackedBoardEntry{};
    persist();
}

void SaveManager::removeAllRunsEntry(int i) {
    int n = data_.allRunsCount;
    if (i < 0 || i >= n) return;
    for (int k = i; k < n - 1; k++) data_.allRuns[k] = data_.allRuns[k + 1];
    data_.allRunsCount = (uint8_t)(n - 1);
    data_.allRuns[n - 1] = PackedRunEntry{};
    persist();
}

int SaveManager::addAllRunsEntry(const RunEntry& e, uint16_t name) {
    const PackedRunEntry p = packRunEntry(e, name ? sanitizeName(name) : 0);
    int n = data_.allRunsCount;
    int pos = n;
    for (int i = 0; i < n; i++) {
        const PackedRunEntry& o = data_.allRuns[i];
        bool better = p.levels != o.levels ? p.levels > o.levels : p.rooms != o.rooms ? p.rooms > o.rooms : p.kills > o.kills;
        if (better) { pos = i; break; }
    }
    if (pos >= LEADERBOARD_MAX) return -1;
    if (n < LEADERBOARD_MAX) n++;
    for (int i = n - 1; i > pos; i--) data_.allRuns[i] = data_.allRuns[i - 1];
    data_.allRuns[pos] = p;
    data_.allRunsCount = (uint8_t)n;
    persist();
    return pos;
}

void SaveManager::discoverEnemy(const char* id) {
    if (!id) return;
    for (size_t i = 0; i < Data::ENEMIES.size(); i++) {
        if (std::string_view(id) == Data::ENEMIES[i].id) {
            uint64_t bit = 1ULL << i;
            if ((data_.journal.enemiesDiscovered & bit) == 0) {
                data_.journal.enemiesDiscovered |= bit;
                data_.journal.enemyOrder[data_.journal.enemyOrderCount++] = (uint8_t)i;
                dirty_ = true;
                Ach::checkJournal();
            }
            return;
        }
    }
}

void SaveManager::discoverBoss(const char* id) {
    if (!id) return;
    for (size_t i = 0; i < Data::BOSSES.size(); i++) {
        if (std::string_view(id) == Data::BOSSES[i].id) {
            uint16_t bit = (uint16_t)(1u << i);
            if ((data_.journal.bossesDiscovered & bit) == 0) {
                data_.journal.bossesDiscovered |= bit;
                data_.journal.bossOrder[data_.journal.bossOrderCount++] = (uint8_t)i;
                dirty_ = true;
                Ach::checkJournal();
            }
            return;
        }
    }
}

void SaveManager::discoverItem(const char* id) {
    if (!id) return;
    int u = unifiedItemIndex(id);
    if (u < 0 || isItemDiscovered(u)) return;
    if (u < WEAPON_COUNT) data_.journal.weaponsDiscovered |= (1ULL << u);
    else data_.journal.itemsDiscovered |= (1ULL << (u - WEAPON_COUNT));
    data_.journal.itemOrder[data_.journal.itemOrderCount++] = (uint8_t)u;
    dirty_ = true;
    Ach::checkJournal();
}

bool SaveManager::isItemDiscovered(int u) const {
    if (u < 0) return false;
    if (u < WEAPON_COUNT) return isWeaponDiscovered(u);
    return isOtherItemDiscovered(u - WEAPON_COUNT);
}

void SaveManager::unlockAllJournal() {
    for (const auto& e : Data::ENEMIES) discoverEnemy(e.id);
    for (const auto& b : Data::BOSSES) discoverBoss(b.id);
    for (const auto& w : Data::WEAPONS) discoverItem(w.id);
    for (const auto& c : Data::CONSUMABLES) discoverItem(c.id);
    for (const auto& a : Data::ARTIFACTS) discoverItem(a.id);
}
