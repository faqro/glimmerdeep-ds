#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>
#include <cstdio>

// Arcade-style initials entry shown after beating the game and when entering a lost run on the All Runs board.
// Touch the on-screen keys, or use the D-pad + A. B deletes, START confirms.
namespace {

constexpr int KEY_COLS = 8, KEY_ROWS = 4, KEY_COUNT = NAME_ALPHABET; // 32 keys
constexpr int KEY_TX0 = 4, KEY_TY0 = 2, KEY_STEP_X = 3, KEY_STEP_Y = 4, KEY_W = 2;
constexpr int BTN_TY = 18, BTN_W = 8;
constexpr int BTN_TX[3] = { 2, 12, 22 };
constexpr int FOCUS_DEL = KEY_COUNT, FOCUS_OK = KEY_COUNT + 1, FOCUS_SKIP = KEY_COUNT + 2, FOCUS_COUNT = KEY_COUNT + 3;

uint8_t s_name[NAME_LEN];
int s_len = 0;
int s_focus = 1; // starts on "A"
bool s_victory = false;

// Remembered between prompts in the same session so repeat entries are one press
uint8_t s_lastName[NAME_LEN];
int s_lastLen = 0;

void formatTime(uint32_t ms, char* out, size_t n) {
    uint32_t totalCs = ms / 10;
    uint32_t cs = totalCs % 100;
    uint32_t totalSec = totalCs / 100;
    std::snprintf(out, n, "%02lu:%02lu.%02lu", (unsigned long)(totalSec / 60), (unsigned long)(totalSec % 60), (unsigned long)cs);
}

uint16_t currentName() {
    uint8_t idx[NAME_LEN];
    for (int i = 0; i < NAME_LEN; i++) idx[i] = i < s_len ? s_name[i] : 0;
    return packName(idx);
}

void drawTop() {
    Gfx::clearText(false);
    const auto& r = g_scenes.lastResult();
    char buf[48];
    if (s_victory) {
        Gfx::drawTextCentered(false, 3, "EVERHEART RESTORED!", Gfx::COL_MINT);
        char t[16];
        formatTime(r.elapsedMs, t, sizeof(t));
        std::snprintf(buf, sizeof(buf), "Time %s   Kills %lu", t, (unsigned long)r.kills);
        Gfx::drawTextCentered(false, 5, buf, Gfx::COL_YELLOW);
    } else {
        Gfx::drawTextCentered(false, 3, "THE LIGHT FADED...", Gfx::COL_PINK);
        std::snprintf(buf, sizeof(buf), "Floors Cleared: %d  Rooms: %d", r.levelsCompleted, r.roomsCompleted);
        Gfx::drawTextCentered(false, 5, buf, Gfx::COL_YELLOW);
    }
    char rec[40];
    g_scenes.recordLine(s_victory, rec, sizeof(rec));
    Gfx::drawTextCentered(false, 7, rec, Gfx::COL_MINT);
    Gfx::drawTextCentered(false, 9, "ENTER YOUR NAME", Gfx::COL_WHITE);

    char slots[NAME_LEN * 3 + 1];
    char marker[NAME_LEN * 3 + 1];
    int n = 0;
    for (int i = 0; i < NAME_LEN; i++) {
        slots[n] = (i < s_len && s_name[i]) ? nameChar(s_name[i]) : '_';
        marker[n++] = (i == s_len) ? '^' : ' ';
        if (i < NAME_LEN - 1) {
            slots[n] = ' ';
            marker[n++] = ' ';
            slots[n] = ' ';
            marker[n++] = ' ';
        }
    }
    slots[n] = marker[n] = '\0';
    Gfx::drawTextCentered(false, 12, slots, Gfx::COL_YELLOW);
    Gfx::drawTextCentered(false, 13, marker, Gfx::COL_PINK);
    Gfx::drawTextCentered(false, 17, s_victory ? "Your clear goes on the leaderboards" : "Your run goes on the ALL RUNS board", Gfx::COL_GRAY);
    Gfx::drawTextCentered(false, 20, "A: Type  B: Delete  START: OK", Gfx::COL_GRAY);
}

void drawKeyboard() {
    Gfx::g_renderer.clearSubUi();
    for (int k = 0; k < KEY_COUNT; k++) {
        const int c = k % KEY_COLS, r = k / KEY_COLS;
        char label[3] = { nameChar(k), '\0', '\0' };
        if (k == 0) { label[0] = 'S'; label[1] = 'P'; }
        SceneUi::drawButton(KEY_TX0 + c * KEY_STEP_X, KEY_TY0 + r * KEY_STEP_Y, KEY_W, label, s_focus == k);
    }
    SceneUi::drawButton(BTN_TX[0], BTN_TY, BTN_W, "DEL", s_focus == FOCUS_DEL);
    SceneUi::drawButton(BTN_TX[1], BTN_TY, BTN_W, "OK", s_focus == FOCUS_OK);
    SceneUi::drawButton(BTN_TX[2], BTN_TY, BTN_W, s_victory ? "SKIP" : "CANCEL", s_focus == FOCUS_SKIP);
}

void redraw() {
    drawTop();
    drawKeyboard();
}

void typeKey(int k) {
    if (s_len >= NAME_LEN) {
        g_audio.playSfx(SfxId::hit);
        return;
    }
    s_name[s_len++] = (uint8_t)k;
    g_audio.playSfx(SfxId::pickup);
    redraw();
}

void deleteKey() {
    if (s_len == 0) {
        g_audio.playSfx(SfxId::hit);
        return;
    }
    s_len--;
    g_audio.playSfx(SfxId::swing);
    redraw();
}

void confirm(bool skip) {
    uint16_t name = 0;
    if (!skip) {
        name = sanitizeName(currentName());
        for (int i = 0; i < NAME_LEN; i++) s_lastName[i] = i < s_len ? s_name[i] : 0;
        s_lastLen = s_len;
    }
    g_audio.playSfx(skip ? SfxId::swing : SfxId::unlock);
    g_scenes.finishNameEntry(name, skip);
}

void activate(int f) {
    if (f < KEY_COUNT) typeKey(f);
    else if (f == FOCUS_DEL) deleteKey();
    else if (f == FOCUS_OK) confirm(false);
    else confirm(true);
}

void moveFocus(int dx, int dy) {
    int f = s_focus;
    if (f < KEY_COUNT) {
        int c = f % KEY_COLS, r = f / KEY_COLS;
        if (dx) {
            c = (c + dx + KEY_COLS) % KEY_COLS;
        } else if (dy > 0 && r == KEY_ROWS - 1) {
            f = c < 3 ? FOCUS_DEL : (c < 6 ? FOCUS_OK : FOCUS_SKIP);
            s_focus = f;
            return;
        } else {
            r = (r + dy + KEY_ROWS) % KEY_ROWS;
        }
        s_focus = r * KEY_COLS + c;
        return;
    }
    if (dx) {
        s_focus = KEY_COUNT + ((f - KEY_COUNT + dx + 3) % 3);
    } else if (dy < 0) {
        const int col = (f - KEY_COUNT) * 3 + 1; // DEL -> col 1, OK -> col 4, SKIP -> col 7
        s_focus = (KEY_ROWS - 1) * KEY_COLS + col;
    } else {
        s_focus = (f - KEY_COUNT) * 3 + 1; // wrap to the top row: DEL -> col 1, OK -> col 4, SKIP -> col 7
    }
}

constexpr int NAME_READY_MS = 500;
int s_nameReadyMs = 0;
bool s_nameWaitRelease = false;

} // namespace

void nameentrySceneEnter() {
    g_audio.stopAllGameplayLoops();
    g_audio.stopBossLaughLoop();
    g_audio.setMusicTrack(MusicTrack::menu);
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    s_victory = g_scenes.nameEntryIsVictory();
    s_nameReadyMs = 0;
    s_nameWaitRelease = (g_input.held & (KEY_A | KEY_B)) != 0;
    s_len = s_lastLen;
    for (int i = 0; i < NAME_LEN; i++) s_name[i] = s_lastName[i];
    s_focus = s_len > 0 ? FOCUS_OK : 1; // 1 = the "A" key
    redraw();
}

void nameentrySceneUpdate() {
    if (s_nameReadyMs < NAME_READY_MS) {
        s_nameReadyMs += 17;
        if (g_input.held & (KEY_A | KEY_B)) s_nameWaitRelease = true;
        return;
    }
    if (s_nameWaitRelease) {
        if ((g_input.held & (KEY_A | KEY_B)) == 0) s_nameWaitRelease = false;
        return;
    }
    int dx = 0, dy = 0;
    if (g_input.down & KEY_LEFT) dx = -1;
    else if (g_input.down & KEY_RIGHT) dx = 1;
    else if (g_input.down & KEY_UP) dy = -1;
    else if (g_input.down & KEY_DOWN) dy = 1;
    if (dx || dy) {
        moveFocus(dx, dy);
        g_audio.playSfx(SfxId::swing);
        drawKeyboard();
    }

    // Touch: keys, then DEL / OK / SKIP-CANCEL
    for (int k = 0; k < KEY_COUNT; k++) {
        const int c = k % KEY_COLS, r = k / KEY_COLS;
        if (SceneUi::touchInTiles(KEY_TX0 + c * KEY_STEP_X, KEY_TY0 + r * KEY_STEP_Y, KEY_STEP_X, 3)) {
            s_focus = k;
            typeKey(k);
            return;
        }
    }
    for (int b = 0; b < 3; b++) {
        if (SceneUi::touchInTiles(BTN_TX[b], BTN_TY, BTN_W, 3)) {
            s_focus = FOCUS_DEL + b;
            activate(s_focus);
            return;
        }
    }

    if (g_input.pauseDown()) confirm(false);
    else if (g_input.interactDown()) activate(s_focus);
    else if (g_input.attackDown()) deleteKey();
}

void nameentrySceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
