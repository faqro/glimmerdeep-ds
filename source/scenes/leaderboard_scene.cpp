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

constexpr int BTN_TY = 15, ACT_TX = 3, BACK_TX = 17, ACT_W = 12;
constexpr int TAB_TY = 9, TAB_W = 10, TAB_EASY_TX = 1, TAB_NORMAL_TX = 11, TAB_ALL_TX = 21;
enum Tab { TAB_EASY = 0, TAB_NORMAL, TAB_ALL, TAB_COUNT };
int s_tab = TAB_NORMAL;
int s_cursor = 0;
bool s_confirm = false; // "delete this entry?" step
bool s_pick = false;    // opened to free a slot for the run being recorded

BoardDifficulty boardOf(int tab) { return tab == TAB_EASY ? BoardDifficulty::easy : BoardDifficulty::normal; }

int entryCount() { return s_tab == TAB_ALL ? g_save.allRunsCount() : g_save.leaderboardCount(boardOf(s_tab)); }

void drawCursor(int count) {
    if (count > 0) Gfx::drawText(false, 1, 8 + s_cursor, ">", Gfx::COL_PINK);
}

// Line 5: status prompts take over from the best/clears summary
bool drawPrompt() {
    if (s_confirm) {
        Gfx::drawTextCentered(false, 5, "DELETE THIS ENTRY?", Gfx::COL_PINK);
        return true;
    }
    if (s_pick) {
        Gfx::drawTextCentered(false, 5, "BOARD FULL: DELETE ONE", Gfx::COL_PINK);
        return true;
    }
    return false;
}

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
    if (!drawPrompt()) Gfx::drawText(false, 2, 5, buf, Gfx::COL_MINT);
    Gfx::drawText(false, 2, 7, "#   NAME      LVLS ROOMS KILLS", Gfx::COL_PURPLE);
    for (int i = 0; i < count; i++) {
        const auto& e = g_save.allRunsEntry(i);
        char nm[NAME_LEN + 1];
        formatName(g_save.allRunsName(i), nm);
        std::snprintf(buf, sizeof(buf), "%2d. %-8s  %-4u %-5u %-4u%s", i + 1, nm, (unsigned)e.levels, (unsigned)e.rooms, (unsigned)e.kills, e.easy ? "E" : "");
        Gfx::drawText(false, 2, 8 + i, buf, i == s_cursor ? Gfx::COL_PINK : (i == 0 ? Gfx::COL_YELLOW : Gfx::COL_WHITE));
    }
    drawCursor(count);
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

    Gfx::drawTextCentered(false, 3, easy ? "SOLO SPEEDRUN - EASY" : "SOLO SPEEDRUN - HARD", Gfx::COL_MINT);

    int count = g_save.leaderboardCount(board);
    formatTime(easy ? (count ? g_save.leaderboardEntry(board, 0).elapsedMs : 0) : j.bestSoloTimeMs, t, sizeof(t));
    std::snprintf(buf, sizeof(buf), "YOUR BEST: %s", t);
    if (!drawPrompt()) {
        Gfx::drawText(false, 2, 5, buf, Gfx::COL_MINT);
        std::snprintf(buf, sizeof(buf), "CLEARS: %u", (unsigned)(easy ? g_save.runsCompletedEasy() : j.runsCompleted));
        SceneUi::drawTextRight(false, 30, 5, buf, Gfx::COL_YELLOW);
    }

    if (count == 0) {
        Gfx::drawTextCentered(false, 13, "NO RUNS RECORDED YET", Gfx::COL_PURPLE);
    } else {
        for (int i = 0; i < count; i++) {
            const auto& e = g_save.leaderboardEntry(board, i);
            formatTime(e.elapsedMs, t, sizeof(t));
            char nm[NAME_LEN + 1];
            formatName(g_save.leaderboardName(board, i), nm);
            std::snprintf(buf, sizeof(buf), "%2d. %-8s  %s  %3lu", i + 1, nm, t, (unsigned long)e.kills);
            Gfx::drawText(false, 2, 8 + i, buf, i == s_cursor ? Gfx::COL_PINK : (i == 0 ? Gfx::COL_YELLOW : Gfx::COL_WHITE));
        }
        Gfx::drawText(false, 2, 7, "#   NAME      TIME      KILLS", Gfx::COL_PURPLE);
        drawCursor(count);
    }
}

void drawButtons() {
    Gfx::g_renderer.clearSubUi();
    if (s_confirm) {
        SceneUi::drawButton(ACT_TX, BTN_TY, ACT_W, "YES", false);
        SceneUi::drawButton(BACK_TX, BTN_TY, ACT_W, "NO", false);
        return;
    }
    if (!s_pick) {
        SceneUi::drawButton(TAB_EASY_TX, TAB_TY, TAB_W, "EASY", s_tab == TAB_EASY);
        SceneUi::drawButton(TAB_NORMAL_TX, TAB_TY, TAB_W, "HARD", s_tab == TAB_NORMAL);
        SceneUi::drawButton(TAB_ALL_TX, TAB_TY, TAB_W, "ALL RUNS", s_tab == TAB_ALL);
    }
    SceneUi::drawButton(ACT_TX, BTN_TY, ACT_W, "DELETE", false);
    SceneUi::drawButton(BACK_TX, BTN_TY, ACT_W, s_pick ? "SKIP" : "BACK", false);
}

void redraw() {
    drawLeaderboard();
    drawButtons();
}

void selectTab(int tab) {
    if (tab == s_tab) return;
    s_tab = tab;
    s_cursor = 0;
    g_audio.playSfx(SfxId::swing);
    redraw();
}

void askDelete() {
    if (entryCount() == 0) return;
    s_confirm = true;
    g_audio.playSfx(SfxId::swing);
    redraw();
}

void cancelDelete() {
    s_confirm = false;
    g_audio.playSfx(SfxId::swing);
    redraw();
}

void doDelete() {
    s_confirm = false;
    if (s_tab == TAB_ALL) g_save.removeAllRunsEntry(s_cursor);
    else g_save.removeLeaderboardEntry(boardOf(s_tab), s_cursor);
    g_audio.playSfx(SfxId::hit);
    if (s_pick) {
        g_scenes.pickResolved(true);
        return;
    }
    const int n = entryCount();
    if (s_cursor >= n) s_cursor = n > 0 ? n - 1 : 0;
    redraw();
}

void leave(bool deleted) {
    g_audio.playSfx(SfxId::hit);
    if (s_pick) g_scenes.pickResolved(deleted);
    else g_scenes.start(SceneId::menu);
}

} // namespace

void leaderboardSceneEnter() {
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    const auto pick = g_scenes.pickTarget();
    s_pick = pick != SceneManager::PickTarget::none;
    s_confirm = false;
    s_cursor = 0;
    if (pick == SceneManager::PickTarget::allRuns) s_tab = TAB_ALL;
    else if (pick == SceneManager::PickTarget::board) s_tab = g_scenes.currentBoard() == BoardDifficulty::easy ? TAB_EASY : TAB_NORMAL;
    else s_tab = g_scenes.difficulty() == Difficulty::easy ? TAB_EASY : TAB_NORMAL;
    redraw();
}

void leaderboardSceneUpdate() {
    if (s_confirm) {
        if (g_input.interactDown() || SceneUi::touchInTiles(ACT_TX, BTN_TY, ACT_W, 3)) doDelete();
        else if (g_input.attackDown() || SceneUi::touchInTiles(BACK_TX, BTN_TY, ACT_W, 3)) cancelDelete();
        return;
    }

    const int count = entryCount();
    if (count > 0 && (g_input.down & (KEY_UP | KEY_DOWN))) {
        s_cursor = (s_cursor + ((g_input.down & KEY_DOWN) ? 1 : count - 1)) % count;
        g_audio.playSfx(SfxId::swing);
        drawLeaderboard();
    }
    if (!s_pick) {
        if (g_input.down & (KEY_LEFT | KEY_L)) selectTab(s_tab > 0 ? s_tab - 1 : s_tab);
        else if (g_input.down & (KEY_RIGHT | KEY_R)) selectTab(s_tab < TAB_COUNT - 1 ? s_tab + 1 : s_tab);
    }

    if (!s_pick && SceneUi::touchInTiles(TAB_EASY_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_EASY);
    } else if (!s_pick && SceneUi::touchInTiles(TAB_NORMAL_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_NORMAL);
    } else if (!s_pick && SceneUi::touchInTiles(TAB_ALL_TX, TAB_TY, TAB_W, 3)) {
        selectTab(TAB_ALL);
    } else if (g_input.interactDown() || SceneUi::touchInTiles(ACT_TX, BTN_TY, ACT_W, 3)) {
        askDelete();
    } else if (g_input.attackDown() || (!s_pick && g_input.pauseDown()) || SceneUi::touchInTiles(BACK_TX, BTN_TY, ACT_W, 3)) {
        leave(false);
    }
}

void leaderboardSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
