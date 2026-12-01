#pragma once
#include <cstdint>

enum class SceneId : uint8_t {
    menu = 0,
    game,
    journal,
    leaderboard,
    settings,
    gameover,
    credits,
    achievements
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
    // Solo victory goes straight to the credits (CreditsScene), defeat to the game-over screen
    void finishRun(const RunResult& res);
    // Tutorial exit door / SKIP: marks the tutorial complete, then menu (replay) or a fresh floor-1 run
    void finishTutorial();
    void update();
    void render();

    SceneId current() const { return current_; }
    const RunResult& lastResult() const { return lastResult_; }
    bool tutorialReturnToMenu() const { return tutorialReturnToMenu_; }
    // True when the current run started with any cheat enabled (never recorded on the leaderboard / best time)
    bool runUsedCheats() const { return runUsedCheats_; }
    // Records the last (lost) run on the All Runs board; returns its 0-based rank or -1 if it didn't place. Does nothing if cheats were used.
    int enterLastRunOnAllRuns();
    // Chosen on the PLAY prompt; stays in effect for the tutorial and the run that follows it
    Difficulty difficulty() const { return difficulty_; }
    void setDifficulty(Difficulty d) { difficulty_ = d; }

private:
    Difficulty difficulty_ = Difficulty::normal;
    SceneId current_ = SceneId::menu;
    RunResult lastResult_{};
    bool tutorialReturnToMenu_ = false;
    bool runUsedCheats_ = false;
};

extern SceneManager g_scenes;

// Scene lifecycle hooks
void menuSceneEnter();
void menuSceneUpdate();
void menuSceneRender();

void gameSceneEnter(bool tutorial, uint32_t seed);
void gameSceneUpdate();
void gameSceneRender();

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
