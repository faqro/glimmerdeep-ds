#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../core/rng.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../gfx/asset_ids.hpp"
#include "splash.h"
#include <nds.h>
#include <cstdio>
#include <cstdlib>

SceneManager g_scenes;

void SceneManager::start(SceneId id) {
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
        default: break;
    }
}

void SceneManager::startNewRun(bool tutorial, uint32_t seed, bool tutorialReturnToMenu) {
    current_ = SceneId::game;
    tutorialReturnToMenu_ = tutorial && tutorialReturnToMenu;
    SceneUi::setSplash(false);
    SceneUi::resetBackdrop();
    gameSceneEnter(tutorial, seed);
}

void SceneManager::finishRun(const RunResult& res) {
    lastResult_ = res;
    g_save.journal().runsAttempted++;
    if (res.victory) {
        g_save.journal().runsCompleted++;
        g_save.addLeaderboardEntry(res.elapsedMs, res.kills);
        if (g_save.journal().bestSoloTimeMs == 0 || res.elapsedMs < g_save.journal().bestSoloTimeMs) {
            g_save.journal().bestSoloTimeMs = res.elapsedMs;
        }
    }
    g_save.persist();
    g_audio.stopBossLaughLoop();
    start(res.victory ? SceneId::credits : SceneId::gameover);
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
    }
}

// ---- MenuScene ----
namespace {

constexpr int MENU_BTN_COUNT = 4;
const char* const MENU_LABELS[MENU_BTN_COUNT] = { "PLAY SOLO", "JOURNAL", "LEADERBOARD", "SETTINGS" };
constexpr const char* GAME_VERSION = "v1.8.0";

constexpr int BTN_TX = 6, BTN_W = 20, BTN_TY0 = 5, BTN_STEP = 4;

int s_menuFocus = 0;

// Phaser menu runs in 360x270, the DS top screen is 256x192 (x0.711)
constexpr int FIREFLY_COUNT = 20;
struct Firefly { int xQ8, yQ8, vxQ8, vyQ8, phase; };
Firefly s_flies[FIREFLY_COUNT];
int s_previewMs = 0;
int s_previewFrame = 0;
int s_glowMs = 0;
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
        case 0: {
            auto cm = g_save.settings().cheatMode;
            bool tester = (cm == CheatMode::tester || cm == CheatMode::immortal_tester);
            if (!tester && !g_save.settings().tutorialCompleted) {
                g_scenes.startNewRun(true, getDailySeed(0), false);
            } else {
                g_scenes.startNewRun(false, getDailySeed(0));
            }
            break;
        }
        case 1: g_scenes.start(SceneId::journal); break;
        case 2: g_scenes.start(SceneId::leaderboard); break;
        case 3: g_scenes.start(SceneId::settings); break;
    }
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
    s_previewMs = 0;
    s_previewFrame = 0;
    s_glowMs = 0;
    s_sparkIdx = Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE;
    std::srand((unsigned)std::time(nullptr));
    initFireflies();
    Gfx::clearText(false);
    // Phaser character card (360x270 -> 256x192): panel, preview ellipse, NAME label and the fixed 'Wanderer' name box
    BG_PALETTE[14 * 16 + 1] = RGB15(31, 31, 31); // palette row 0 is shared with the splash art, so white text uses row 14 here
    Gfx::drawPanel(3, 7, 11, 12, 14);
    Gfx::drawEllipsePx(68, 94, 16, 5, 4, 11, 14, 2);
    Gfx::drawTextBoxed(false, 6, 15, "NAME:", Gfx::COL_PURPLE);
    Gfx::drawPanel(4, 16, 9, 2, 14);
    Gfx::drawTextPx(40, 132, "Wanderer", Gfx::COL_SKY, 7, 2);
    redrawMenuSub();
}

void menuSceneUpdate() {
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
    s_previewMs += 17;
    if (s_previewMs >= 350) { s_previewMs -= 350; s_previewFrame ^= 1; }
    s_glowMs = (s_glowMs + 17) % 3600;
}

void menuSceneRender() {
    Gfx::g_renderer.beginFrame();

    // Left character card (Phaser centre 96,114 -> DS 68,81): glow pulses 0.18..0.32 over 1800 ms yoyo
    int t = s_glowMs < 1800 ? s_glowMs : 3600 - s_glowMs;
    uint32_t glowTint = t < 600 ? 0x1b4d41 : (t < 1200 ? 0x246650 : 0x2f8870);
    Gfx::g_renderer.drawTopGlow(68, 81, 256, glowTint, true);
    Gfx::g_renderer.drawTopPlayerSized(68, 81, s_previewFrame, 364); // Phaser setScale(2) x 0.711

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
