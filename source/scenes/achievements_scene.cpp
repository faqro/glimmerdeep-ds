#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../game/achievements.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>
#include <cstdio>
#include <cstring>

// Local port of the Steamworks achievements list (co-op achievements are omitted on DS).
namespace {

constexpr int VISIBLE = 10;
constexpr int LIST_TY = 4;
constexpr int DESC_TY = 16, DESC_COLS = 28, DESC_LINES = 3;
constexpr int BTN_TX = 9, BTN_TY = 15, BTN_W = 14;
constexpr int NAV_TY = 9, NAV_W = 14, PREV_TX = 1, NEXT_TX = 17;

int s_sel = 0;
int s_top = 0;

void drawList() {
    Gfx::clearText(false);
    char buf[48];
    Gfx::drawTextCentered(false, 1, "ACHIEVEMENTS", Gfx::COL_PINK);
    std::snprintf(buf, sizeof(buf), "%d / %d UNLOCKED", Ach::unlockedCount(), (int)Ach::VISIBLE_COUNT);
    Gfx::drawTextCentered(false, 2, buf, Gfx::COL_YELLOW);

    if (s_sel < s_top) s_top = s_sel;
    if (s_sel >= s_top + VISIBLE) s_top = s_sel - VISIBLE + 1;
    for (int i = 0; i < VISIBLE; i++) {
        const int idx = s_top + i;
        if (idx >= Ach::VISIBLE_COUNT) break;
        const Ach::Id id = Ach::visibleId(idx);
        const bool done = Ach::isUnlocked(id);
        const bool sel = idx == s_sel;
        std::snprintf(buf, sizeof(buf), "%c[%c] %s", sel ? '>' : ' ', done ? 'X' : ' ', Ach::DEFS[id].name);
        Gfx::drawText(false, 1, LIST_TY + i, buf, sel ? Gfx::COL_YELLOW : (done ? Gfx::COL_MINT : Gfx::COL_GRAY));
    }
    if (s_top > 0) Gfx::drawText(false, 30, LIST_TY, "^", Gfx::COL_PURPLE);
    if (s_top + VISIBLE < Ach::VISIBLE_COUNT) Gfx::drawText(false, 30, LIST_TY + VISIBLE - 1, "v", Gfx::COL_PURPLE);

    // Selected achievement: description word-wrapped to the screen width
    const Ach::Id selId = Ach::visibleId(s_sel);
    const char* desc = Ach::DEFS[selId].desc;
    int line = 0;
    while (*desc && line < DESC_LINES) {
        int len = (int)std::strlen(desc);
        int cut = len;
        if (len > DESC_COLS) {
            cut = DESC_COLS;
            while (cut > 0 && desc[cut] != ' ') cut--;
            if (cut == 0) cut = DESC_COLS;
        }
        std::snprintf(buf, sizeof(buf), "%.*s", cut, desc);
        Gfx::drawText(false, 2, DESC_TY + line, buf, Gfx::COL_SKY);
        desc += cut;
        while (*desc == ' ') desc++;
        line++;
    }

    if (selId == Ach::PERSISTENT) {
        std::snprintf(buf, sizeof(buf), "Deaths: %u / 100", (unsigned)g_save.totalDeaths());
        Gfx::drawText(false, 2, 20, buf, Gfx::COL_WHITE);
    } else if (selId == Ach::PINCUSHION) {
        std::snprintf(buf, sizeof(buf), "Stabs: %u / 50", (unsigned)g_save.spikeStabs());
        Gfx::drawText(false, 2, 20, buf, Gfx::COL_WHITE);
    }
    Gfx::drawText(false, 2, 21, Ach::isUnlocked(selId) ? "UNLOCKED" : "LOCKED",
                  Ach::isUnlocked(selId) ? Gfx::COL_MINT : Gfx::COL_GRAY);
}

void drawButtons() {
    Gfx::g_renderer.clearSubUi();
    SceneUi::drawButton(PREV_TX, NAV_TY, NAV_W, "PREV", false);
    SceneUi::drawButton(NEXT_TX, NAV_TY, NAV_W, "NEXT", false);
    SceneUi::drawButton(BTN_TX, BTN_TY, BTN_W, "BACK", false);
}

void moveSel(int delta) {
    int n = s_sel + delta;
    if (n < 0) n = 0;
    if (n >= Ach::VISIBLE_COUNT) n = Ach::VISIBLE_COUNT - 1;
    if (n == s_sel) return;
    s_sel = n;
    g_audio.playSfx(SfxId::swing);
    drawList();
}

} // namespace

void achievementsSceneEnter() {
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    s_sel = 0;
    s_top = 0;
    drawList();
    drawButtons();
}

void achievementsSceneUpdate() {
    if (g_input.down & KEY_UP) moveSel(-1);
    else if (g_input.down & KEY_DOWN) moveSel(1);
    else if (g_input.down & KEY_L) moveSel(-VISIBLE);
    else if (g_input.down & KEY_R) moveSel(VISIBLE);

    if (SceneUi::touchInTiles(PREV_TX, NAV_TY, NAV_W, 3)) {
        moveSel(-1);
    } else if (SceneUi::touchInTiles(NEXT_TX, NAV_TY, NAV_W, 3)) {
        moveSel(1);
    } else if (g_input.interactDown() || g_input.attackDown() || g_input.pauseDown() ||
               SceneUi::touchInTiles(BTN_TX, BTN_TY, BTN_W, 3)) {
        g_audio.playSfx(SfxId::hit);
        g_scenes.start(SceneId::menu);
    }
}

void achievementsSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
