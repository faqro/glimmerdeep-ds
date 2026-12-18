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
    // Everything below is absent from v9 and older saves (they load with it off)
    bool autoAim = false;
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

constexpr int LEADERBOARD_MAX = 15;
constexpr int LEGACY_LEADERBOARD_MAX = 10; // board size in saves up to v8

// Leaderboard names are arcade-style initials: NAME_LEN characters of 5 bits each packed into a uint16 (0 = unnamed, shown as "---").
// Alphabet: index 0 = space, 1..26 = A..Z, then . - ! ? *
constexpr int NAME_LEN = 3;
constexpr int NAME_ALPHABET = 32;
inline char nameChar(int idx) {
    static const char kChars[NAME_ALPHABET + 1] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ.-!?*";
    return kChars[idx & 31];
}
inline uint16_t packName(const uint8_t idx[NAME_LEN]) {
    uint16_t v = 0;
    for (int i = 0; i < NAME_LEN; i++) v = (uint16_t)(v | ((idx[i] & 31) << (5 * i)));
    return v;
}
inline void unpackName(uint16_t v, uint8_t idx[NAME_LEN]) {
    for (int i = 0; i < NAME_LEN; i++) idx[i] = (uint8_t)((v >> (5 * i)) & 31);
}
// Writes NAME_LEN characters + NUL; an unnamed entry (0) or all-space name reads "---"
inline void formatName(uint16_t v, char out[NAME_LEN + 1]) {
    uint8_t idx[NAME_LEN];
    unpackName(v, idx);
    bool any = false;
    for (int i = 0; i < NAME_LEN; i++) { out[i] = nameChar(idx[i]); if (idx[i]) any = true; }
    out[NAME_LEN] = '\0';
    if (!any) for (int i = 0; i < NAME_LEN; i++) out[i] = '-';
}

// Player-typed names: only letters, digits, spaces, underscores and dashes survive, leading/trailing spaces are clipped, and a name
// without at least one letter or digit falls back. Writes at most cap-1 characters + NUL.
inline void sanitizeUsername(const char* raw, char* out, size_t cap, const char* fallback = "Wanderer") {
    if (cap == 0) return;
    size_t n = 0;
    bool alnum = false;
    for (const char* p = raw; p && *p && n + 1 < cap; p++) {
        const char c = *p;
        const bool an = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!an && c != ' ' && c != '_' && c != '-') continue;
        if (c == ' ' && n == 0) continue;
        out[n++] = c;
        if (an) alnum = true;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    if (!alnum) {
        n = 0;
        for (const char* p = fallback; p && *p && n + 1 < cap; p++) out[n++] = *p;
    }
    out[n] = '\0';
}

// Applies sanitizeUsername to a packed name; the fallback "Wanderer" is cut to the NAME_LEN initials ("WAN")
inline uint16_t sanitizeName(uint16_t v) {
    char raw[NAME_LEN + 1];
    char clean[NAME_LEN + 1];
    uint8_t idx[NAME_LEN];
    unpackName(v, idx);
    for (int i = 0; i < NAME_LEN; i++) raw[i] = nameChar(idx[i]);
    raw[NAME_LEN] = '\0';
    sanitizeUsername(raw, clean, sizeof(clean));
    for (int i = 0; i < NAME_LEN; i++) {
        uint8_t k = 0; // anything outside the alphabet, and the padding past the end, packs as a space
        char c = clean[i];
        if (!c) { idx[i] = 0; for (int j = i + 1; j < NAME_LEN; j++) idx[j] = 0; break; }
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        for (int j = 1; j < NAME_ALPHABET; j++) if (nameChar(j) == c) { k = (uint8_t)j; break; }
        idx[i] = k;
    }
    return packName(idx);
}

// "All Runs" board entry: how far a run got, win or lose
struct RunEntry {
    uint16_t rooms = 0;
    uint16_t kills = 0;
    uint8_t levels = 0;    // floors completed
    uint8_t easy = 0;      // 1 = Easy difficulty
};

// On-disk board entries (name included) are bit-packed so 45 of them still fit the 512-byte cartridge EEPROM. Values saturate at the field maximum.
struct __attribute__((packed)) PackedBoardEntry {
    uint64_t centis : 21; // clear time in 1/100 s
    uint64_t kills : 12;
    uint64_t name : 15;
};
struct __attribute__((packed)) PackedRunEntry {
    uint64_t levels : 3;
    uint64_t rooms : 10;
    uint64_t kills : 12;
    uint64_t easy : 1;
    uint64_t name : 15;
};
static_assert(sizeof(PackedBoardEntry) == 6 && sizeof(PackedRunEntry) == 6, "packed entries must be 6 bytes");

inline PackedBoardEntry packBoardEntry(uint32_t elapsedMs, uint32_t kills, uint16_t name) {
    PackedBoardEntry p{};
    uint32_t cs = elapsedMs / 10;
    p.centis = cs > 0x1FFFFFu ? 0x1FFFFFu : cs;
    p.kills = kills > 0xFFFu ? 0xFFFu : kills;
    p.name = name;
    return p;
}
inline PackedRunEntry packRunEntry(const RunEntry& e, uint16_t name) {
    PackedRunEntry p{};
    p.levels = e.levels > 7 ? 7 : e.levels;
    p.rooms = e.rooms > 0x3FFu ? 0x3FFu : e.rooms;
    p.kills = e.kills > 0xFFFu ? 0xFFFu : e.kills;
    p.easy = e.easy ? 1 : 0;
    p.name = name;
    return p;
}

// Normal and Easy keep separate leaderboards
enum class BoardDifficulty : uint8_t { normal = 0, easy };

struct SaveData {
    uint32_t magic = 0x474C4D52; // "GLMR"
    uint16_t version = 10;
    GameSettings settings;
    JournalSave journal;
    // Everything below is absent from v3 saves
    NyarHistorySave nyar;
    PackedBoardEntry leaderboard[LEADERBOARD_MAX]; // Normal
    uint8_t leaderboardCount = 0;
    // Everything below is absent from v4 saves
    PackedBoardEntry leaderboardEasy[LEADERBOARD_MAX];
    uint8_t leaderboardEasyCount = 0;
    uint16_t runsCompletedEasy = 0;
    // Everything below is absent from v5 saves
    PackedRunEntry allRuns[LEADERBOARD_MAX];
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
    LeaderboardEntry leaderboardEntry(BoardDifficulty d, int i) const {
        const PackedBoardEntry& p = d == BoardDifficulty::easy ? data_.leaderboardEasy[i] : data_.leaderboard[i];
        return { (uint32_t)p.centis * 10u, (uint32_t)p.kills };
    }
    void addLeaderboardEntry(BoardDifficulty d, uint32_t elapsedMs, uint32_t kills, uint16_t name);
    uint16_t leaderboardName(BoardDifficulty d, int i) const {
        return (uint16_t)(d == BoardDifficulty::easy ? data_.leaderboardEasy[i].name : data_.leaderboard[i].name);
    }
    uint16_t& runsCompletedEasy() { return data_.runsCompletedEasy; }
    uint16_t runsCompletedEasy() const { return data_.runsCompletedEasy; }

    // "All Runs": furthest runs first (most floors completed, then most rooms completed). Returns the 0-based rank, or -1 if it didn't place.
    int allRunsCount() const { return data_.allRunsCount; }
    RunEntry allRunsEntry(int i) const {
        const PackedRunEntry& p = data_.allRuns[i];
        RunEntry e;
        e.levels = (uint8_t)p.levels;
        e.rooms = (uint16_t)p.rooms;
        e.kills = (uint16_t)p.kills;
        e.easy = (uint8_t)p.easy;
        return e;
    }
    uint16_t allRunsName(int i) const { return (uint16_t)data_.allRuns[i].name; }
    int addAllRunsEntry(const RunEntry& e, uint16_t name);
    void removeAllRunsEntry(int i);
    void removeLeaderboardEntry(BoardDifficulty d, int i);
    bool leaderboardFull(BoardDifficulty d) const { return leaderboardCount(d) >= LEADERBOARD_MAX; }
    bool allRunsFull() const { return data_.allRunsCount >= LEADERBOARD_MAX; }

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
    // Unified item index (weapons, the first 22 consumables, artifacts, then later consumables), as stored in journal().itemOrder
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
