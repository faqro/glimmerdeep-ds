#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>
#include <cstdio>

// Local stand-in for Phaser's LeaderboardScene (Steam/Play Games global boards don't exist on DS): solo speedrun tabs, one per difficulty,
// plus an ALL RUNS tab ranking how far every recorded run got.
namespace {

constexpr int BTN_TX = 9, BTN_TY = 15, BTN_W = 14;
constexpr int TAB_TY = 9, TAB_W = 10, TAB_EASY_TX = 1, TAB_NORMAL_TX = 11, TAB_ALL_TX = 21;
enum Tab { TAB_EASY = 0, TAB_NORMAL, TAB_ALL, TAB_COUNT };
int s_tab = TAB_NORMAL;

BoardDifficulty boardOf(int tab) { return tab == TAB_EASY ? BoardDifficulty::easy : BoardDifficulty::normal; }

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

void drawAllRuns() {
    char buf[40];
    Gfx::drawTextCentered(false, 3, "ALL RUNS - FURTHEST", Gfx::COL_MINT);
    int count = g_save.allRunsCount();
    if (count == 0) {
        Gfx::drawTextCentered(false, 13, "NO RUNS RECORDED YET", Gfx::COL_PURPLE);
        return;
    }
    const auto& best = g_save.allRunsEntry(0);
    std::snprintf(buf, sizeof(buf), "BEST: %u FLOORS, %u ROOMS", (unsigned)best.levels, (unsigned)best.rooms);
    Gfx::drawText(false, 2, 5, buf, Gfx::COL_MINT);
    Gfx::drawText(false, 2, 7, "#   NAME      LVLS ROOMS KILLS", Gfx::COL_PURPLE);
    for (int i = 0; i < count; i++) {
        const auto& e = g_save.allRunsEntry(i);
        char nm[NAME_LEN + 1];
        formatName(g_save.allRunsName(i), nm);
        std::snprintf(buf, sizeof(buf), "%2d. %-8s  %-4u %-5u %-4u%s", i + 1, nm, (unsigned)e.levels, (unsigned)e.rooms, (unsigned)e.kills, e.easy ? "E" : "");
        Gfx::drawText(false, 2, 8 + i, buf, i == 0 ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
    }
}

void drawLeaderboard() {
    Gfx::clearText(false);
    Gfx::drawTextCentered(false, 1, "LEADERBOARDS", Gfx::COL_PINK);
    if (s_tab == TAB_ALL) {
        drawAllRuns();
        return;
    }
    const BoardDifficulty board = boardOf(s_tab);
    const bool easy = board == BoardDifficulty::easy;
    const auto& j = g_save.journal();
    char buf[40], t[16];

    Gfx::drawTextCentered(false, 3, easy ? "SOLO SPEEDRUN - EASY" : "SOLO SPEEDRUN - NORMAL", Gfx::COL_MINT);

    int count = g_save.leaderboardCount(board);
    formatTime(easy ? (count ? g_save.leaderboardEntry(board, 0).elapsedMs : 0) : j.bestSoloTimeMs, t, sizeof(t));
    std::snprintf(buf, sizeof(buf), "YOUR BEST: %s", t);
    Gfx::drawText(false, 2, 5, buf, Gfx::COL_MINT);
    std::snprintf(buf, sizeof(buf), "CLEARS: %u", (unsigned)(easy ? g_save.runsCompletedEasy() : j.runsCompleted));
    SceneUi::drawTextRight(false, 30, 5, buf, Gfx::COL_YELLOW);

    if (count == 0) {
        Gfx::drawTextCentered(false, 13, "NO RUNS RECORDED YET", Gfx::COL_PURPLE);
    } else {
        for (int i = 0; i < count; i++) {
            const auto& e = g_save.leaderboardEntry(board, i);
            formatTime(e.elapsedMs, t, sizeof(t));
            char nm[NAME_LEN + 1];
            formatName(g_save.leaderboardName(board, i), nm);
            std::snprintf(buf, sizeof(buf), "%2d. %-8s  %s  %3lu", i + 1, nm, t, (unsigned long)e.kills);
            Gfx::drawText(false, 2, 8 + i, buf, i == 0 ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
        }
        Gfx::drawText(false, 2, 7, "#   NAME      TIME      KILLS", Gfx::COL_PURPLE);
    }
}

void drawButtons() {
    Gfx::g_renderer.clearSubUi();
    SceneUi::drawButton(TAB_EASY_TX, TAB_TY, TAB_W, "EASY", s_tab == TAB_EASY);
    SceneUi::drawButton(TAB_NORMAL_TX, TAB_TY, TAB_W, "NORMAL", s_tab == TAB_NORMAL);
    SceneUi::drawButton(TAB_ALL_TX, TAB_TY, TAB_W, "ALL RUNS", s_tab == TAB_ALL);
    SceneUi::drawButton(BTN_TX, BTN_TY, BTN_W, "BACK", false);
}

void selectTab(int tab) {
    if (tab == s_tab) return;
    s_tab = tab;
    g_audio.playSfx(SfxId::swing);
    drawLeaderboard();
    drawButtons();
}

} // namespace

void leaderboardSceneEnter() {
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    s_tab = g_scenes.difficulty() == Difficulty::easy ? TAB_EASY : TAB_NORMAL;
    drawLeaderboard();
    drawButtons();
}

void leaderboardSceneUpdate() {
    if (g_input.down & (KEY_LEFT | KEY_L)) selectTab(s_tab > 0 ? s_tab - 1 : s_tab);
    else if (g_input.down & (KEY_RIGHT | KEY_R)) selectTab(s_tab < TAB_COUNT - 1 ? s_tab + 1 : s_tab);

    if (SceneUi::touchInTiles(TAB_EASY_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_EASY);
    } else if (SceneUi::touchInTiles(TAB_NORMAL_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_NORMAL);
    } else if (SceneUi::touchInTiles(TAB_ALL_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_ALL);
    } else if (g_input.interactDown() || g_input.attackDown() || g_input.pauseDown() ||
        SceneUi::touchInTiles(BTN_TX, BTN_TY, BTN_W, 3)) {
        g_audio.playSfx(SfxId::hit);
        g_scenes.start(SceneId::menu);
    }
}

void leaderboardSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
