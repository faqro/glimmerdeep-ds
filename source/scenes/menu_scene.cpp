#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../game/achievements.hpp"
#include "../core/rng.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../gfx/asset_ids.hpp"
#include "splash.h"
#include <nds.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>

SceneManager g_scenes;

void SceneManager::start(SceneId id) {
    g_save.flushIfDirty();
    current_ = id;
    SceneUi::resetBackdrop();
    g_audio.stopAllGameplayLoops();
    switch (id) {
        case SceneId::menu:        menuSceneEnter(); break;
        case SceneId::journal:     SceneUi::setSplash(false); journalSceneEnter(); break;
        case SceneId::leaderboard: SceneUi::setSplash(false); leaderboardSceneEnter(); break;
        case SceneId::settings:    SceneUi::setSplash(false); settingsSceneEnter(); break;
        case SceneId::gameover:    SceneUi::setSplash(false); gameoverSceneEnter(); break;
        case SceneId::credits:     creditsSceneEnter(); break;
        case SceneId::achievements: SceneUi::setSplash(false); achievementsSceneEnter(); break;
        case SceneId::nameentry:   SceneUi::setSplash(false); nameentrySceneEnter(); break;
        default: break;
    }
}

void SceneManager::startNewRun(bool tutorial, uint32_t seed, bool tutorialReturnToMenu) {
    current_ = SceneId::game;
    tutorialReturnToMenu_ = tutorial && tutorialReturnToMenu;
    runUsedCheats_ = g_save.settings().cheatMode != CheatMode::off;
    SceneUi::setSplash(false);
    SceneUi::resetBackdrop();
    gameSceneEnter(tutorial, seed);
}

int SceneManager::recordAllRuns(uint16_t name) {
    RunEntry e;
    e.levels = (uint8_t)lastResult_.levelsCompleted;
    e.rooms = (uint16_t)std::min(lastResult_.roomsCompleted, 65535);
    e.kills = (uint16_t)std::min<uint32_t>(lastResult_.kills, 65535);
    e.easy = difficulty_ == Difficulty::easy ? 1 : 0;
    return g_save.addAllRunsEntry(e, name);
}

void SceneManager::beginNameEntry(bool victory) {
    nameEntryVictory_ = victory;
    start(SceneId::nameentry);
}

void SceneManager::finishNameEntry(uint16_t name, bool skip) {
    if (nameEntryVictory_) {
        // A victory is always recorded; skipping the prompt just leaves it anonymous
        const RunResult& res = lastResult_;
        const BoardDifficulty board = difficulty_ == Difficulty::easy ? BoardDifficulty::easy : BoardDifficulty::normal;
        g_save.addLeaderboardEntry(board, res.elapsedMs, res.kills, name);
        lastRunRank_ = recordAllRuns(name);
        lastRunEntered_ = true;
        g_save.persist();
        start(SceneId::credits);
        return;
    }
    if (!skip) {
        lastRunRank_ = recordAllRuns(name);
        lastRunEntered_ = true;
        g_save.persist();
    }
    start(SceneId::gameover);
}

void SceneManager::finishRun(const RunResult& res) {
    lastResult_ = res;
    lastRunEntered_ = false;
    lastRunRank_ = -1;
    g_save.journal().runsAttempted++;
    const bool recordable = res.victory && !runUsedCheats_;
    if (recordable) {
        if (difficulty_ == Difficulty::easy) {
            g_save.runsCompletedEasy()++;
        } else {
            g_save.journal().runsCompleted++;
            if (g_save.journal().bestSoloTimeMs == 0 || res.elapsedMs < g_save.journal().bestSoloTimeMs) {
                g_save.journal().bestSoloTimeMs = res.elapsedMs;
            }
        }
    }
    g_save.persist();
    g_audio.stopBossLaughLoop();
    if (recordable) beginNameEntry(true);
    else start(res.victory ? SceneId::credits : SceneId::gameover);
}

void SceneManager::finishTutorial() {
    g_save.settings().tutorialCompleted = true;
    g_save.persist();
    g_audio.playSfx(SfxId::unlock);
    if (tutorialReturnToMenu_) {
        tutorialReturnToMenu_ = false;
        start(SceneId::menu);
    } else {
        startNewRun(false, getDailySeed(0));
    }
}

void SceneManager::update() {
    switch (current_) {
        case SceneId::menu:        menuSceneUpdate(); break;
        case SceneId::game:        gameSceneUpdate(); break;
        case SceneId::journal:     journalSceneUpdate(); break;
        case SceneId::leaderboard: leaderboardSceneUpdate(); break;
        case SceneId::settings:    settingsSceneUpdate(); break;
        case SceneId::gameover:    gameoverSceneUpdate(); break;
        case SceneId::credits:     creditsSceneUpdate(); break;
        case SceneId::achievements: achievementsSceneUpdate(); break;
        case SceneId::nameentry:   nameentrySceneUpdate(); break;
    }
}

void SceneManager::render() {
    switch (current_) {
        case SceneId::menu:        menuSceneRender(); break;
        case SceneId::game:        gameSceneRender(); break;
        case SceneId::journal:     journalSceneRender(); break;
        case SceneId::leaderboard: leaderboardSceneRender(); break;
        case SceneId::settings:    settingsSceneRender(); break;
        case SceneId::gameover:    gameoverSceneRender(); break;
        case SceneId::credits:     creditsSceneRender(); break;
        case SceneId::achievements: achievementsSceneRender(); break;
        case SceneId::nameentry:   nameentrySceneRender(); break;
    }
}

// ---- MenuScene ----
namespace {

constexpr int MENU_BTN_COUNT = 5;
const char* const MENU_LABELS[MENU_BTN_COUNT] = { "PLAY SOLO", "JOURNAL", "ACHIEVEMENTS", "LEADERBOARD", "SETTINGS" };
constexpr const char* GAME_VERSION = "v1.8.2";

constexpr int BTN_TX = 6, BTN_W = 20, BTN_TY0 = 4, BTN_STEP = 3;

int s_menuFocus = 0;
bool s_difficultyPrompt = false;
int s_diffFocus = 1; // 0 = EASY, 1 = NORMAL, 2 = BACK
constexpr int DIFF_BTN_TX = 6, DIFF_BTN_W = 20, DIFF_BTN_TY0 = 8, DIFF_BTN_STEP = 4;
const char* const DIFF_LABELS[3] = { "EASY", "NORMAL", "BACK" };

// Phaser menu runs in 360x270, the DS top screen is 256x192 (x0.711)
constexpr int FIREFLY_COUNT = 20;
struct Firefly { int xQ8, yQ8, vxQ8, vyQ8, phase; };
Firefly s_flies[FIREFLY_COUNT];
int s_sparkIdx = 0;

void dimSplashPalette() {
    // Phaser draws a 0.65 alpha black rectangle over the splash
    for (int i = 0; i < 16; i++) { // splash art uses palette entries 0..11 only; the rest of the palette belongs to the text layer
        uint16_t c = splashPal[i];
        int r = (c & 31) * 35 / 100, g = ((c >> 5) & 31) * 35 / 100, b = ((c >> 10) & 31) * 35 / 100;
        // The baked-in title lettering stays bright like Phaser's separate white title drawn above the dimmed art
        if ((c & 31) >= 29 && ((c >> 5) & 31) >= 29 && ((c >> 10) & 31) >= 29) { r = c & 31; g = (c >> 5) & 31; b = (c >> 10) & 31; }
        BG_PALETTE[i] = (uint16_t)(r | (g << 5) | (b << 10));
    }
}

void redrawMenuSub() {
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(true, 2, "GLIMMERDEEP", Gfx::COL_WHITE);
    if (s_difficultyPrompt) {
        Gfx::drawTextCentered(true, 5, "SELECT DIFFICULTY", Gfx::COL_YELLOW);
        for (int i = 0; i < 3; i++) {
            SceneUi::drawButton(DIFF_BTN_TX, DIFF_BTN_TY0 + i * DIFF_BTN_STEP, DIFF_BTN_W, DIFF_LABELS[i], i == s_diffFocus);
        }
        Gfx::drawTextCentered(true, 21, "EASY: half damage taken", Gfx::COL_GRAY);
        SceneUi::drawTextRight(true, 31, 23, GAME_VERSION, Gfx::COL_GRAY);
        return;
    }
    for (int i = 0; i < MENU_BTN_COUNT; i++) {
        SceneUi::drawButton(BTN_TX, BTN_TY0 + i * BTN_STEP, BTN_W, MENU_LABELS[i], i == s_menuFocus);
    }
    if (g_save.settings().showControlHints) {
        Gfx::drawTextCentered(true, 20, "D-Pad: Navigate", Gfx::COL_GRAY);
        Gfx::drawTextCentered(true, 21, "A: Select | B: Back", Gfx::COL_GRAY);
    }
    SceneUi::drawTextRight(true, 31, 23, GAME_VERSION, Gfx::COL_GRAY);
}

void activateMenu(int idx) {
    g_audio.playSfx(SfxId::pickup);
    switch (idx) {
        case 0:
            s_difficultyPrompt = true;
            s_diffFocus = 1;
            redrawMenuSub();
            break;
        case 1: g_scenes.start(SceneId::journal); break;
        case 2: g_scenes.start(SceneId::achievements); break;
        case 3: g_scenes.start(SceneId::leaderboard); break;
        case 4: g_scenes.start(SceneId::settings); break;
    }
}

void startRunWithDifficulty(Difficulty d) {
    g_audio.playSfx(SfxId::pickup);
    s_difficultyPrompt = false;
    g_scenes.setDifficulty(d);
    auto cm = g_save.settings().cheatMode;
    bool tester = (cm == CheatMode::tester || cm == CheatMode::immortal_tester);
    if (!tester && !g_save.settings().tutorialCompleted) {
        g_scenes.startNewRun(true, getDailySeed(0), false);
    } else {
        g_scenes.startNewRun(false, getDailySeed(0));
    }
}

void activateDifficulty(int idx) {
    if (idx == 2) {
        g_audio.playSfx(SfxId::swing);
        s_difficultyPrompt = false;
        redrawMenuSub();
        return;
    }
    startRunWithDifficulty(idx == 0 ? Difficulty::easy : Difficulty::normal);
}

void initFireflies() {
    for (auto& f : s_flies) {
        int px = 16 + std::rand() % (344 - 16 + 1);
        int py = 16 + std::rand() % (232 - 16 + 1);
        f.xQ8 = (px * 256 * 256 / 360);
        f.yQ8 = (py * 192 * 256 / 270);
        f.vxQ8 = (std::rand() % 49) - 24;
        f.vyQ8 = (std::rand() % 37) - 18;
        f.phase = std::rand() & 0x7FFF;
    }
}

} // namespace

void menuSceneEnter() {
    g_audio.stopAllGameplayLoops();
    g_audio.stopBossLaughLoop();
    g_audio.setMusicTrack(MusicTrack::menu);
    SceneUi::setSplash(true);
    dimSplashPalette();
    BG_PALETTE_SUB[0] = RGB15(1, 1, 4);
    s_menuFocus = 0;
    s_difficultyPrompt = false;
    s_sparkIdx = Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE;
    std::srand((unsigned)std::time(nullptr));
    initFireflies();
    Gfx::clearText(false);
    // Achievements earned at the end of the last run (victory/defeat skip the in-game toast)
    Ach::Id achId;
    if (Ach::popPending(achId)) {
        int more = 0;
        Ach::Id dropped;
        while (Ach::popPending(dropped)) more++;
        char buf[48];
        if (more > 0) std::snprintf(buf, sizeof(buf), "Achievement: %s (+%d)", Ach::DEFS[achId].name, more);
        else std::snprintf(buf, sizeof(buf), "Achievement: %s", Ach::DEFS[achId].name);
        Gfx::drawTextCentered(false, 21, buf, Gfx::COL_YELLOW);
    }
    redrawMenuSub();
}

void menuSceneUpdate() {
    if (s_difficultyPrompt) {
        if (g_input.down & KEY_UP) {
            s_diffFocus = (s_diffFocus + 2) % 3;
            g_audio.playSfx(SfxId::swing);
            redrawMenuSub();
        } else if (g_input.down & KEY_DOWN) {
            s_diffFocus = (s_diffFocus + 1) % 3;
            g_audio.playSfx(SfxId::swing);
            redrawMenuSub();
        } else if (g_input.interactDown()) {
            activateDifficulty(s_diffFocus);
            return;
        } else if (g_input.attackDown()) {
            activateDifficulty(2);
            return;
        }
        for (int i = 0; i < 3; i++) {
            if (SceneUi::touchInTiles(DIFF_BTN_TX, DIFF_BTN_TY0 + i * DIFF_BTN_STEP, DIFF_BTN_W, 3)) {
                s_diffFocus = i;
                activateDifficulty(i);
                return;
            }
        }
        return;
    }
    if (g_input.down & KEY_UP) {
        s_menuFocus = (s_menuFocus + MENU_BTN_COUNT - 1) % MENU_BTN_COUNT;
        g_audio.playSfx(SfxId::swing);
        redrawMenuSub();
    } else if (g_input.down & KEY_DOWN) {
        s_menuFocus = (s_menuFocus + 1) % MENU_BTN_COUNT;
        g_audio.playSfx(SfxId::swing);
        redrawMenuSub();
    } else if (g_input.interactDown()) {
        activateMenu(s_menuFocus);
        return;
    }

    for (int i = 0; i < MENU_BTN_COUNT; i++) {
        if (SceneUi::touchInTiles(BTN_TX, BTN_TY0 + i * BTN_STEP, BTN_W, 3)) {
            s_menuFocus = i;
            activateMenu(i);
            return;
        }
    }

    // Firefly drift (phase += dt*3 rad/s -> ~260 angle units/frame)
    for (auto& f : s_flies) {
        f.phase = (f.phase + 260) & 0x7FFF;
        f.xQ8 += f.vxQ8;
        f.yQ8 += f.vyQ8;
        if (f.xQ8 < 6 * 256) f.xQ8 = 250 * 256;
        if (f.xQ8 > 250 * 256) f.xQ8 = 6 * 256;
        if (f.yQ8 < 6 * 256) f.yQ8 = 186 * 256;
        if (f.yQ8 > 186 * 256) f.yQ8 = 6 * 256;
    }
}

void menuSceneRender() {
    Gfx::g_renderer.beginFrame();

    for (int i = 0; i < FIREFLY_COUNT; i++) {
        const Firefly& f = s_flies[i];
        int a = sinLerp(f.phase);
        if (a < 0) a = -a;
        // alpha = 0.35 + 0.45 * |sin(phase)|; OAM blend is a fixed 50%, so bright phases draw opaque
        bool faint = a < 2400;
        Gfx::Renderer::SpriteFx fx;
        fx.tint = (i % 2 == 0) ? 0xf49ac1u : 0x66ffd9u;
        fx.blend = faint;
        Gfx::g_renderer.drawTopProjEx(f.xQ8 >> 8, f.yQ8 >> 8, s_sparkIdx, fx);
    }
    Gfx::g_renderer.endFrame();
}
