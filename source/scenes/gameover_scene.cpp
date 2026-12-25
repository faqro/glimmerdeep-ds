#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>
#include <cstdio>

namespace {

constexpr int BTN_TX = 9, BTN_W = 14;
constexpr int ENTER_TY = 8, MENU_TY = 12;
constexpr int BTN_FADE_MS = 250;
constexpr int BTN_READY_MS = 500;
int s_glowMs = 0;
int s_readyMs = 0;
int s_drawnStage = 0;   // 0 = hidden, 1 = dimmed fade-in, 2 = active
bool s_waitRelease = false;
int s_focus = 0;        // 0 = ENTER RUN, 1 = MAIN MENU
bool s_canEnter = false; // defeat without cheats
bool s_entered = false;

void goMenu() {
    g_audio.playSfx(SfxId::pickup);
    g_scenes.start(SceneId::menu);
}

void drawButtons() {
    Gfx::g_renderer.clearSubUi();
    Gfx::clearText(true);
    if (s_drawnStage == 0) return;
    const bool ready = s_drawnStage >= 2;
    const Gfx::TextColor normalCol = ready ? Gfx::COL_WHITE : Gfx::COL_GRAY;
    if (s_canEnter) {
        SceneUi::drawButton(BTN_TX, ENTER_TY, BTN_W, s_entered ? "RUN ENTERED" : "ENTER RUN",
                            ready && s_focus == 0 && !s_entered, normalCol);
    }
    SceneUi::drawButton(BTN_TX, MENU_TY, BTN_W, "MAIN MENU", ready && s_focus == 1, normalCol);
}

void enterRun() {
    if (!s_canEnter || s_entered) return;
    g_audio.playSfx(SfxId::pickup);
    g_scenes.beginNameEntry(false); // name prompt, then back here with the rank
}

} // namespace

void gameoverSceneEnter() {
    g_audio.stopAllGameplayLoops();
    g_audio.stopBossLaughLoop();
    g_audio.setMusicTrack(MusicTrack::menu);
    SceneUi::setBackdrop(RGB15(1, 1, 2), RGB15(1, 1, 2));
    s_glowMs = 0;
    s_readyMs = 0;
    s_drawnStage = 0;
    s_waitRelease = (g_input.held & (KEY_A | KEY_B)) != 0;

    const auto& r = g_scenes.lastResult();
    s_canEnter = !r.victory && g_scenes.canEnterLastRun();
    s_entered = g_scenes.lastRunEntered();
    s_focus = (s_canEnter && !s_entered) ? 0 : 1;
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    Gfx::g_renderer.clearSubUi();

    Gfx::drawTextCentered(false, 7, r.victory ? "EVERHEART RESTORED!" : "THE LIGHT FADED...",
                          r.victory ? Gfx::COL_MINT : Gfx::COL_PINK);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "Floor Reached: %d / 6", r.levelReached);
    Gfx::drawTextCentered(false, 11, buf, Gfx::COL_WHITE);
    std::snprintf(buf, sizeof(buf), "Shards Gathered: %d", r.shards);
    Gfx::drawTextCentered(false, 13, buf, Gfx::COL_SKY);
    std::snprintf(buf, sizeof(buf), "Foes Banished: %lu", (unsigned long)r.kills);
    Gfx::drawTextCentered(false, 15, buf, Gfx::COL_YELLOW);
    if (s_canEnter) {
        std::snprintf(buf, sizeof(buf), "Floors Cleared: %d  Rooms: %d", r.levelsCompleted, r.roomsCompleted);
        Gfx::drawTextCentered(false, 17, buf, Gfx::COL_MINT);
        if (!s_entered) {
            g_scenes.recordLine(false, buf, sizeof(buf));
            Gfx::drawTextCentered(false, 19, buf, Gfx::COL_YELLOW);
        }
    }
    if (s_entered) {
        const int rank = g_scenes.lastRunRank();
        if (rank >= 0) std::snprintf(buf, sizeof(buf), "ENTERED ON ALL RUNS: #%d", rank + 1);
        else std::snprintf(buf, sizeof(buf), "NOT ENOUGH TO PLACE ON ALL RUNS");
        Gfx::drawTextCentered(false, 19, buf, rank >= 0 ? Gfx::COL_MINT : Gfx::COL_PURPLE);
    }

    drawButtons();
}

void gameoverSceneUpdate() {
    s_glowMs = (s_glowMs + 17) % 3600;
    if (s_readyMs < BTN_READY_MS) {
        s_readyMs += 17;
        const int stage = s_readyMs >= BTN_READY_MS ? 2 : s_readyMs >= BTN_FADE_MS ? 1 : 0;
        if (stage != s_drawnStage) {
            s_drawnStage = stage;
            drawButtons();
        }
        if (g_input.held & (KEY_A | KEY_B)) s_waitRelease = true;
        return;
    }
    if (s_waitRelease) {
        if ((g_input.held & (KEY_A | KEY_B)) == 0) s_waitRelease = false;
        return;
    }
    if (s_canEnter && !s_entered && (g_input.down & (KEY_UP | KEY_DOWN))) {
        s_focus ^= 1;
        g_audio.playSfx(SfxId::swing);
        drawButtons();
    }
    if (s_canEnter && !s_entered && SceneUi::touchInTiles(BTN_TX, ENTER_TY, BTN_W, 3)) {
        enterRun();
    } else if (SceneUi::touchInTiles(BTN_TX, MENU_TY, BTN_W, 3) || g_input.attackDown() ||
               (g_input.interactDown() && s_focus == 1)) {
        goMenu();
    } else if (g_input.interactDown() && s_focus == 0) {
        enterRun();
    }
}

void gameoverSceneRender() {
    Gfx::g_renderer.beginFrame();
    // glow_soft (scale 3.5) behind the panel, alpha pulsing 0.35..0.55 over 1800 ms
    const bool victory = g_scenes.lastResult().victory;
    int t = s_glowMs < 1800 ? s_glowMs : 3600 - s_glowMs;
    uint32_t tint;
    if (victory) tint = t < 900 ? 0x3d7a69 : 0x4d9b86;
    else tint = t < 900 ? 0x6b2455 : 0x87306b;
    Gfx::g_renderer.drawTopGlow(128, 64, 256, tint, true);
    Gfx::g_renderer.endFrame();
}
