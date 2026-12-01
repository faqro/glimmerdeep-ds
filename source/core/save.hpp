#pragma once
#include <cstdint>
#include <cstddef>

enum class CheatMode : uint8_t {
    off = 0,
    immortal,
    tester,
    immortal_tester
};

struct GameSettings {
    bool muted = false;
    uint8_t musicVolume = 100; // 0..100
    uint8_t sfxVolume = 100;   // 0..100
    bool screenShake = true;
    bool reservedParticles = false; // formerly the particle quality toggle; kept so the save layout stays compatible
    bool showControlHints = true;
    bool speedrunCounter = false;
    bool autoFaceMove = false;
    bool tutorialCompleted = false;
    CheatMode cheatMode = CheatMode::off;
};

struct JournalSave {
    uint64_t enemiesDiscovered = 0; // bitmask for 37 enemies
    uint16_t bossesDiscovered = 0;  // bitmask for 7 bosses
    uint64_t weaponsDiscovered = 0; // bitmask for 39 weapons
    uint64_t itemsDiscovered = 0;   // bitmask for 29 consumables+artifacts
    uint32_t bestSoloTimeMs = 0;
    uint16_t runsCompleted = 0;
    uint16_t runsAttempted = 0;
    // Discovery order (JournalSystem keeps discovered ids in insertion order and the journal sorts by it)
    uint8_t enemyOrder[40]{};
    uint8_t bossOrder[8]{};
    uint8_t itemOrder[80]{}; // unified index: weapons 0..38, then consumables, then artifacts
    uint8_t enemyOrderCount = 0;
    uint8_t bossOrderCount = 0;
    uint8_t itemOrderCount = 0;
};

struct NyarHistorySave {
    uint32_t fought = 0;
    uint32_t beaten = 0;
};

struct LeaderboardEntry {
    uint32_t elapsedMs = 0;
    uint32_t kills = 0;
};

constexpr int LEADERBOARD_MAX = 10;

// "All Runs" board entry: how far a run got, win or lose
struct RunEntry {
    uint16_t rooms = 0;
    uint16_t kills = 0;
    uint8_t levels = 0;    // floors completed
    uint8_t easy = 0;      // 1 = Easy difficulty
};

// Normal and Easy keep separate leaderboards
enum class BoardDifficulty : uint8_t { normal = 0, easy };

struct SaveData {
    uint32_t magic = 0x474C4D52; // "GLMR"
    uint16_t version = 7;
    GameSettings settings;
    JournalSave journal;
    // Everything below is absent from v3 saves
    NyarHistorySave nyar;
    LeaderboardEntry leaderboard[LEADERBOARD_MAX]; // Normal
    uint8_t leaderboardCount = 0;
    // Everything below is absent from v4 saves
    LeaderboardEntry leaderboardEasy[LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount = 0;
    uint16_t runsCompletedEasy = 0;
    // Everything below is absent from v5 saves
    RunEntry allRuns[LEADERBOARD_MAX];
    uint8_t allRunsCount = 0;
    // Everything below is absent from v6 saves
    uint32_t achievements = 0; // bit per Ach::Id
    uint16_t totalDeaths = 0;
    uint16_t spikeStabs = 0;
    uint32_t checksum = 0;
};

class SaveManager {
public:
    void init();
    void load();
    void persist();
    // Journal discoveries only mark the save dirty; the slow SD/EEPROM write happens at a safe moment (room change, pause, scene change)
    void flushIfDirty() { if (dirty_) persist(); }
    void markDirty() { dirty_ = true; }

    GameSettings& settings() { return data_.settings; }
    const GameSettings& settings() const { return data_.settings; }
    JournalSave& journal() { return data_.journal; }
    const JournalSave& journal() const { return data_.journal; }

    NyarHistorySave& nyar() { return data_.nyar; }

    // Solo speedrun victories, fastest first (local replacement for the Steam leaderboard)
    int leaderboardCount(BoardDifficulty d) const { return d == BoardDifficulty::easy ? data_.leaderboardEasyCount : data_.leaderboardCount; }
    const LeaderboardEntry& leaderboardEntry(BoardDifficulty d, int i) const {
        return d == BoardDifficulty::easy ? data_.leaderboardEasy[i] : data_.leaderboard[i];
    }
    void addLeaderboardEntry(BoardDifficulty d, uint32_t elapsedMs, uint32_t kills);
    uint16_t& runsCompletedEasy() { return data_.runsCompletedEasy; }
    uint16_t runsCompletedEasy() const { return data_.runsCompletedEasy; }

    // "All Runs": furthest runs first (most floors completed, then most rooms completed). Returns the 0-based rank, or -1 if it didn't place.
    int allRunsCount() const { return data_.allRunsCount; }
    const RunEntry& allRunsEntry(int i) const { return data_.allRuns[i]; }
    int addAllRunsEntry(const RunEntry& e);

    uint32_t& achievements() { return data_.achievements; }
    uint16_t& totalDeaths() { return data_.totalDeaths; }
    uint16_t& spikeStabs() { return data_.spikeStabs; }

    void discoverEnemy(const char* id);
    void discoverBoss(const char* id);
    void discoverItem(const char* id);
    void unlockAllJournal();
    bool isEnemyDiscovered(int idx) const { return (data_.journal.enemiesDiscovered & (1ULL << idx)) != 0; }
    bool isBossDiscovered(int idx) const { return (data_.journal.bossesDiscovered & (1u << idx)) != 0; }
    bool isWeaponDiscovered(int idx) const { return (data_.journal.weaponsDiscovered & (1ULL << idx)) != 0; }
    bool isOtherItemDiscovered(int idx) const { return (data_.journal.itemsDiscovered & (1ULL << idx)) != 0; }
    // Unified item index (weapons, then consumables, then artifacts), as stored in journal().itemOrder
    bool isItemDiscovered(int unifiedIdx) const;

private:
    SaveData data_;
    bool fatReady_ = false;
    bool dirty_ = false;
    uint32_t lastWrittenChecksum_ = 0;
    int cartType_ = -1; // cardEepromGetType(): -1/0 = no backup memory
    bool readFat(SaveData& out);
    bool readCart(SaveData& out);
    bool accept(const uint8_t* buf, size_t len, SaveData& out);
};

extern SaveManager g_save;
