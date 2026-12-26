#include "text_input.hpp"
#include "../core/audio.hpp"
#include "../core/input.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../scenes/scene_ui.hpp"
#include <nds.h>
#include <nds/cothread.h>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace NetUi {

void yieldVBlank() {
    cothread_yield_irq(IRQ_VBLANK);
    Gfx::commitFrame();
    g_audio.update(); // screens with their own frame loop (keyboard, Wi-Fi setup) must keep the music stream fed
}

namespace {

static const char* const kLower[4] = {
    "1234567890",
    "qwertyuiop",
    "asdfghjkl-",
    "zxcvbnm_. "
};
static const char* const kUpper[4] = {
    "!@#$%^&*()",
    "QWERTYUIOP",
    "ASDFGHJKL_",
    "ZXCVBNM+/ "
};
static const char* const kSym[4] = {
    "1234567890",
    "~`|\\[]{}:;",
    "\"'<>,.?/=-",
    "!@#$%^&*+ "
};

int rowLen(int page, int r) {
    if (page == 0) return (int)std::strlen(kLower[r]);
    if (page == 1) return (int)std::strlen(kUpper[r]);
    return (int)std::strlen(kSym[r]);
}

char keyChar(int page, int r, int c) {
    const char* s = page == 0 ? kLower[r] : page == 1 ? kUpper[r] : kSym[r];
    return s[c];
}

void drawKeyBox(int tx, int ty, int w, const char* lbl, bool sel) {
    Gfx::clearTextRect(true, tx, ty, w, 3);
    Gfx::g_renderer.fillSubRect(tx, ty, w, 3, sel ? Gfx::RT_UI_SLOT_SEL : Gfx::RT_UI_SLOT);
    int len = (int)std::strlen(lbl);
    Gfx::drawText(true, tx + (w - len) / 2, ty + 1, lbl, sel ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
}

} // namespace

bool textInput(const char* title, const char* initial, int maxLen, char* out, size_t outCap,
               const char* allowedChars, bool secret) {
    if (!out || outCap == 0) return false;
    char buf[96] = {};
    int maxC = maxLen;
    if (maxC >= (int)sizeof(buf)) maxC = (int)sizeof(buf) - 1;
    if (maxC >= (int)outCap) maxC = (int)outCap - 1;
    if (initial && initial[0]) {
        std::snprintf(buf, (size_t)maxC + 1, "%s", initial);
    }
    int len = (int)std::strlen(buf);
    const bool restricted = (allowedChars != nullptr && allowedChars[0] != '\0');
    const int allowedLen = restricted ? (int)std::strlen(allowedChars) : 0;

    int page = 0; // 0 lower, 1 upper, 2 sym
    int curR = 0, curC = 0;
    bool dirty = true;

    const int cols = restricted ? 8 : 10;
    const int keyW = 3;
    const int startX = restricted ? 4 : 1;
    const int startY = 7;

    auto numRows = [&]() { return restricted ? (allowedLen + cols - 1) / cols : 4; };

    auto redraw = [&]() {
        dirty = false;
        Gfx::clearText(true);
        Gfx::g_renderer.clearSubUi();
        Gfx::drawTextCentered(true, 1, title ? title : "INPUT", Gfx::COL_YELLOW);

        Gfx::g_renderer.fillSubRect(1, 3, 30, 3, Gfx::RT_UI_SLOT);
        char shown[30];
        if (secret && len > 0) {
            int showN = len > 26 ? 26 : len;
            for (int i = 0; i < showN; i++) shown[i] = '*';
            shown[showN] = '\0';
        } else {
            int off = len > 26 ? len - 26 : 0;
            std::snprintf(shown, sizeof(shown), "%s_", buf + off);
        }
        Gfx::drawText(true, 2, 4, shown, Gfx::COL_WHITE);

        int nr = numRows();
        for (int r = 0; r < nr; r++) {
            for (int c = 0; c < cols; c++) {
                char ch = 0;
                if (restricted) {
                    int idx = r * cols + c;
                    if (idx >= allowedLen) continue;
                    ch = allowedChars[idx];
                } else {
                    if (c >= rowLen(page, r)) continue;
                    ch = keyChar(page, r, c);
                }
                char lbl[4];
                if (ch == ' ') std::snprintf(lbl, sizeof(lbl), "SP");
                else { lbl[0] = ch; lbl[1] = '\0'; }
                bool sel = (curR == r && curC == c);
                drawKeyBox(startX + c * keyW, startY + r * 2, keyW, lbl, sel);
            }
        }

        const int actY = 20;
        const int actRow = nr;
        if (!restricted) {
            const char* modeLbl = page == 0 ? "abc" : page == 1 ? "ABC" : "#$@";
            drawKeyBox(1, actY, 6, modeLbl, curR == actRow && curC == 0);
            drawKeyBox(8, actY, 6, "DEL", curR == actRow && curC == 1);
            drawKeyBox(15, actY, 7, "BACK", curR == actRow && curC == 2);
            drawKeyBox(23, actY, 8, "OK", curR == actRow && curC == 3);
        } else {
            drawKeyBox(2, actY, 8, "DEL", curR == actRow && curC == 0);
            drawKeyBox(11, actY, 9, "CANCEL", curR == actRow && curC == 1);
            drawKeyBox(21, actY, 9, "OK", curR == actRow && curC == 2);
        }
    };

    auto pushChar = [&](char ch) {
        if (len >= maxC) return;
        buf[len++] = restricted ? (char)std::toupper((unsigned char)ch) : ch;
        buf[len] = '\0';
        dirty = true;
    };

    for (;;) {
        if (dirty) redraw();
        yieldVBlank();
        g_input.update();

        int nr = numRows();
        int actRow = nr;
        int actCount = restricted ? 3 : 4;

        bool handledTouch = false;
        if (g_input.touchDown) {
            for (int r = 0; r < nr && !handledTouch; r++) {
                for (int c = 0; c < cols; c++) {
                    char ch = 0;
                    if (restricted) {
                        int idx = r * cols + c;
                        if (idx >= allowedLen) continue;
                        ch = allowedChars[idx];
                    } else {
                        if (c >= rowLen(page, r)) continue;
                        ch = keyChar(page, r, c);
                    }
                    if (SceneUi::touchInTiles(startX + c * keyW, startY + r * 2, keyW, 2)) {
                        curR = r;
                        curC = c;
                        pushChar(ch);
                        handledTouch = true;
                        break;
                    }
                }
            }
            if (!handledTouch) {
                const int actY = 20;
                if (!restricted) {
                    if (SceneUi::touchInTiles(1, actY, 6, 3)) { page = (page + 1) % 3; dirty = true; }
                    else if (SceneUi::touchInTiles(8, actY, 6, 3)) { if (len > 0) { buf[--len] = '\0'; dirty = true; } }
                    else if (SceneUi::touchInTiles(15, actY, 7, 3)) return false;
                    else if (SceneUi::touchInTiles(23, actY, 8, 3)) {
                        std::snprintf(out, outCap, "%s", buf);
                        return true;
                    }
                } else {
                    if (SceneUi::touchInTiles(2, actY, 8, 3)) { if (len > 0) { buf[--len] = '\0'; dirty = true; } }
                    else if (SceneUi::touchInTiles(11, actY, 9, 3)) return false;
                    else if (SceneUi::touchInTiles(21, actY, 9, 3)) {
                        std::snprintf(out, outCap, "%s", buf);
                        return true;
                    }
                }
            }
            continue;
        }

        if (g_input.down & KEY_UP) {
            curR = (curR + nr) % (nr + 1);
            int maxCol = (curR == actRow) ? actCount : cols;
            if (curC >= maxCol) curC = maxCol - 1;
            dirty = true;
        } else if (g_input.down & KEY_DOWN) {
            curR = (curR + 1) % (nr + 1);
            int maxCol = (curR == actRow) ? actCount : cols;
            if (curC >= maxCol) curC = maxCol - 1;
            dirty = true;
        } else if (g_input.down & KEY_LEFT) {
            int maxCol = (curR == actRow) ? actCount : cols;
            curC = (curC + maxCol - 1) % maxCol;
            dirty = true;
        } else if (g_input.down & KEY_RIGHT) {
            int maxCol = (curR == actRow) ? actCount : cols;
            curC = (curC + 1) % maxCol;
            dirty = true;
        } else if (g_input.down & KEY_START) {
            std::snprintf(out, outCap, "%s", buf);
            return true;
        } else if (g_input.down & KEY_B) {
            if (len > 0) { buf[--len] = '\0'; dirty = true; }
            else return false;
        } else if ((g_input.down & KEY_Y) && !restricted) {
            page = (page + 1) % 3;
            dirty = true;
        } else if (g_input.down & KEY_A) {
            if (curR < nr) {
                if (restricted) {
                    int idx = curR * cols + curC;
                    if (idx < allowedLen) pushChar(allowedChars[idx]);
                } else if (curC < rowLen(page, curR)) {
                    pushChar(keyChar(page, curR, curC));
                }
            } else {
                if (!restricted) {
                    if (curC == 0) { page = (page + 1) % 3; dirty = true; }
                    else if (curC == 1) { if (len > 0) { buf[--len] = '\0'; dirty = true; } }
                    else if (curC == 2) return false;
                    else { std::snprintf(out, outCap, "%s", buf); return true; }
                } else {
                    if (curC == 0) { if (len > 0) { buf[--len] = '\0'; dirty = true; } }
                    else if (curC == 1) return false;
                    else { std::snprintf(out, outCap, "%s", buf); return true; }
                }
            }
        }
    }
}

} // namespace NetUi
