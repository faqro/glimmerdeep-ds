#pragma once
#include <cstdint>
#include <cstddef>
#include "../core/save.hpp"

enum class SceneId : uint8_t {
    menu = 0,
    game,
    journal,
    leaderboard,
    settings,
    gameover,
    credits,
    achievements,
    nameentry,
    coop,
    lobby
};

struct RunResult {
    bool victory = false;
    int levelReached = 1;
    uint32_t kills = 0;
    uint32_t elapsedMs = 0;
    int shards = 0;
    int levelsCompleted = 0; // floors fully completed (7 on victory)
    int roomsCompleted = 0;  // rooms visited and cleared across the whole run
};

// Easy: every hit on the player deals half damage (down to quarter hearts); healing is unchanged.
enum class Difficulty : uint8_t { normal = 0, easy };

class SceneManager {
public:
    void start(SceneId id);
    // tutorialReturnToMenu: tutorial started from Settings > REPLAY TUTORIAL returns to the menu when finished/skipped
    void startNewRun(bool tutorial, uint32_t seed, bool tutorialReturnToMenu = false);
    void startMultiplayerRun(uint32_t seed, int levelIndex);
    // Solo victory goes straight to the credits (CreditsScene), defeat to the game-over screen
    void finishRun(const RunResult& res);
    void finishMultiplayerRun(const RunResult& res);
    // Tutorial exit door / SKIP: marks the tutorial complete, then menu (replay) or a fresh floor-1 run
    void finishTutorial();
    void update();
    void render();

    SceneId current() const { return current_; }
    const RunResult& lastResult() const { return lastResult_; }
    bool tutorialReturnToMenu() const { return tutorialReturnToMenu_; }
    // True when the current run started with any cheat enabled (never recorded on the leaderboard / best time)
    bool runUsedCheats() const { return runUsedCheats_; }
    // Defeats are entered from the game-over screen (ENTER RUN), victories right after the final boss: both go through the name-entry screen.
    bool canEnterLastRun() const { return !runUsedCheats_; }
    void beginNameEntry(bool victory);
    bool nameEntryIsVictory() const { return nameEntryVictory_; }
    // Called by the name-entry screen. name = packed initials (0 = anonymous); skip = don't record a defeat at all.
    void finishNameEntry(uint16_t name, bool skip);
    bool lastRunEntered() const { return lastRunEntered_; }
    int lastRunRank() const { return lastRunRank_; }
    // Text like "RECORD: 12:34.56" for the name-entry / game-over screens (fastest clear on this difficulty, or furthest run on defeat)
    void recordLine(bool victory, char* out, size_t n) const;
    // Set while the leaderboard scene is asking the player to free a slot on a full board for the run being recorded
    enum class PickTarget : uint8_t { none = 0, board, allRuns };
    PickTarget pickTarget() const { return pickTarget_; }
    // deleted = an entry was removed, so the pending run can be recorded; false = don't record it on this board
    void pickResolved(bool deleted);
    BoardDifficulty currentBoard() const { return difficulty_ == Difficulty::easy ? BoardDifficulty::easy : BoardDifficulty::normal; }
    // Chosen on the PLAY prompt; stays in effect for the tutorial and the run that follows it
    Difficulty difficulty() const { return difficulty_; }
    void setDifficulty(Difficulty d) { difficulty_ = d; }

private:
    Difficulty difficulty_ = Difficulty::normal;
    SceneId current_ = SceneId::menu;
    RunResult lastResult_{};
    bool tutorialReturnToMenu_ = false;
    bool runUsedCheats_ = false;
    bool nameEntryVictory_ = false;
    bool lastRunEntered_ = false;
    int lastRunRank_ = -1;
    int recordAllRuns(uint16_t name);
    void showScene(); // draws the freshly entered scene and presents it
    void advanceRecording();
    PickTarget pickTarget_ = PickTarget::none;
    uint16_t recName_ = 0;
    int recStage_ = 0; // 0 = speedrun board, 1 = ALL RUNS, 2 = done
};

extern SceneManager g_scenes;

// Scene lifecycle hooks
void menuSceneEnter();
void menuSceneUpdate();
void menuSceneRender();

void gameSceneEnter(bool tutorial, uint32_t seed);
void gameSceneEnterMp(uint32_t seed, int levelIndex);
void gameSceneUpdate();
void gameSceneRender();

void coopSceneEnter();
void coopSceneUpdate();
void coopSceneRender();

void lobbySceneEnter();
void lobbySceneUpdate();
void lobbySceneRender();

void journalSceneEnter();
void journalSceneUpdate();
void journalSceneRender();

void leaderboardSceneEnter();
void leaderboardSceneUpdate();
void leaderboardSceneRender();

void settingsSceneEnter();
void settingsSceneUpdate();
void settingsSceneRender();

void gameoverSceneEnter();
void gameoverSceneUpdate();
void gameoverSceneRender();

void creditsSceneEnter();
void creditsSceneUpdate();
void creditsSceneRender();

void achievementsSceneEnter();
void achievementsSceneUpdate();
void achievementsSceneRender();

void nameentrySceneEnter();
void nameentrySceneUpdate();
void nameentrySceneRender();
