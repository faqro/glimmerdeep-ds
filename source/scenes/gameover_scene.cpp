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

constexpr int BTN_TX = 9, BTN_TY = 12, BTN_W = 14;
int s_glowMs = 0;

void goMenu() {
    g_audio.playSfx(SfxId::pickup);
    g_scenes.start(SceneId::menu);
}

} // namespace

void gameoverSceneEnter() {
    g_audio.stopAllGameplayLoops();
    g_audio.stopBossLaughLoop();
    g_audio.setMusicTrack(MusicTrack::menu);
    SceneUi::setBackdrop(RGB15(1, 1, 2), RGB15(1, 1, 2));
    s_glowMs = 0;

    const auto& r = g_scenes.lastResult();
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

    // Controller-style focus: the single MAIN MENU button is always highlighted
    SceneUi::drawButton(BTN_TX, BTN_TY, BTN_W, "MAIN MENU", true);
}

void gameoverSceneUpdate() {
    s_glowMs = (s_glowMs + 17) % 3600;
    if (g_input.interactDown() || g_input.attackDown() || SceneUi::touchInTiles(BTN_TX, BTN_TY, BTN_W, 3)) {
        goMenu();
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
