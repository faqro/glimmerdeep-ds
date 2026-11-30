#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>
#include <cstdio>

// Local stand-in for Phaser's LeaderboardScene (Steam/Play Games global boards don't exist on DS): solo speedrun tab only.
namespace {

constexpr int BTN_TX = 9, BTN_TY = 15, BTN_W = 14;

void formatTime(uint32_t ms, char* out, size_t n) {
    if (ms == 0) {
        std::snprintf(out, n, "--:--.--");
        return;
    }
    uint32_t totalCs = ms / 10;
    uint32_t cs = totalCs % 100;
    uint32_t totalSec = totalCs / 100;
    std::snprintf(out, n, "%02lu:%02lu.%02lu", (unsigned long)(totalSec / 60), (unsigned long)(totalSec % 60), (unsigned long)cs);
}

} // namespace

void leaderboardSceneEnter() {
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    Gfx::g_renderer.clearSubUi();

    const auto& j = g_save.journal();
    char buf[40], t[16];

    Gfx::drawTextCentered(false, 1, "LEADERBOARDS", Gfx::COL_PINK);
    Gfx::drawTextCentered(false, 3, "SOLO SPEEDRUN", Gfx::COL_MINT);
    formatTime(j.bestSoloTimeMs, t, sizeof(t));
    std::snprintf(buf, sizeof(buf), "YOUR BEST: %s", t);
    Gfx::drawText(false, 2, 5, buf, Gfx::COL_MINT);
    std::snprintf(buf, sizeof(buf), "CLEARS: %u", (unsigned)j.runsCompleted);
    SceneUi::drawTextRight(false, 30, 5, buf, Gfx::COL_YELLOW);

    int count = g_save.leaderboardCount();
    if (count == 0) {
        Gfx::drawTextCentered(false, 13, "NO RUNS RECORDED YET", Gfx::COL_PURPLE);
    } else {
        for (int i = 0; i < count; i++) {
            const auto& e = g_save.leaderboardEntry(i);
            formatTime(e.elapsedMs, t, sizeof(t));
            std::snprintf(buf, sizeof(buf), "%2d. Wanderer  %s  %3lu", i + 1, t, (unsigned long)e.kills);
            Gfx::drawText(false, 2, 8 + i, buf, i == 0 ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
        }
        Gfx::drawText(false, 2, 7, "#   NAME      TIME      KILLS", Gfx::COL_PURPLE);
    }

    SceneUi::drawButton(BTN_TX, BTN_TY, BTN_W, "BACK", true);
}

void leaderboardSceneUpdate() {
    if (g_input.interactDown() || g_input.attackDown() || g_input.pauseDown() ||
        SceneUi::touchInTiles(BTN_TX, BTN_TY, BTN_W, 3)) {
        g_audio.playSfx(SfxId::hit);
        g_scenes.start(SceneId::menu);
    }
}

void leaderboardSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
