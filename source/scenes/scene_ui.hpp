#pragma once
#include <cstdint>
#include "../gfx/font.hpp"

// Shared helpers for the non-gameplay scenes (menu / journal / settings / game over / credits).
namespace SceneUi {

// Backdrop colours (BG palette entry 0) stand in for Phaser's full-screen background rectangles.
void setBackdrop(uint16_t topRgb15, uint16_t subRgb15);
void resetBackdrop();

// Word-wraps `text` into a block `maxCols` wide starting at (tx, ty). Returns the number of lines drawn.
int drawWrapped(bool sub, int tx, int ty, int maxCols, int maxLines, const char* text,
                Gfx::TextColor color, bool centered = false);

void drawTextRight(bool sub, int rightCol, int ty, const char* text, Gfx::TextColor color);

// Phaser ui_btn / ui_btn_hover equivalent on the bottom screen (3 tiles tall, label centred).
void drawButton(int tx, int ty, int w, const char* label, bool highlighted, Gfx::TextColor normal = Gfx::COL_WHITE);

bool touchInTiles(int tx, int ty, int w, int h);

// Splash (title art) mode wrapper that only touches the renderer when the mode actually changes.
void setSplash(bool on);

} // namespace SceneUi
