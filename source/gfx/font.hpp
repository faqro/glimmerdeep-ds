#pragma once
#include <nds.h>
#include <cstdint>

namespace Gfx {

enum TextColor : uint8_t {
    COL_WHITE = 0,
    COL_YELLOW = 1,
    COL_CYAN = 2,
    COL_PINK = 3,
    COL_RED = 4,
    COL_GRAY = 5,
    COL_GREEN = 6,
    COL_PURPLE = 7,
    COL_MINT = 8,     // 0x66ffd9 (default toast)
    COL_ROSE = 9,     // 0xff5d8f
    COL_ORANGE = 10,  // 0xffb326 (secret rarity)
    COL_BLUE = 11,    // 0x5eb8ff (rare)
    COL_LGREEN = 12,  // 0x55ff88 (uncommon)
    COL_VIOLET = 13,  // 0xc084fc (super rare)
    COL_SKY = 14,     // 0x6ef3ff
};

void initFont(int mainBgId, int subBgId);
// Copies the text layers composed in RAM to VRAM; call during VBlank
void commitText();
void restoreTextPalettes();

// Extra 8x8 text-layer tiles built next to the glyphs (use palette 0; colors come from shared palette indices 2..15)
inline constexpr uint16_t TILE_SOLID_BASE = 96;    // 14 tiles: solid fill of palette index 2..15
inline constexpr uint16_t TILE_BAR5_BASE = 110;    // 9 tiles: dark 5px bar, k/8 filled with index 1 (text color of the tile palette)
inline constexpr uint16_t TILE_BOSSBAR_BASE = 119; // 9 tiles: same, filled with shared index 15
inline constexpr uint16_t TILE_BAR3_BASE = 128;    // 9 tiles: dark 3px bar, k/8 filled with index 1
inline constexpr uint16_t TILE_CELL_BASE = 137;    // 14 tiles: 7x7 square of palette index 2..15 with transparent gap
inline constexpr int FRAME_COLOR_COUNT = 8;        // 2x2 framed map cells: visited, unvisited, boss, merchant, heal, treasure, current, anvil
inline constexpr uint16_t TILE_FRAME_BASE = 153;   // FRAME_COLOR_COUNT * 4 tiles (TL, TR, BL, BR)
inline constexpr uint16_t TILE_BADGE_BASE = 185;   // 4 tiles: 6x6 badge with dark stroke in shared index 11..14
inline constexpr uint16_t TILE_CORR_BASE = 189;    // 4 tiles: corridor pieces H-top, H-bottom, V-left, V-right (2px line across the tile seam)
inline constexpr uint16_t TILE_BOXED_BASE = 193;   // 96 glyph tiles with a dark panel behind the letters
inline constexpr uint16_t TILE_PANEL_BASE = 289;   // 9 tiles: bordered panel (fill, T, B, L, R, TL, TR, BL, BR)
inline constexpr uint16_t TILE_DYN_BASE = 300;     // pool of tiles composed at runtime by drawTextPx/drawEllipsePx (main text layer only)
inline constexpr uint16_t TILE_DYN_END = 512;

void setTextTile(bool sub, int tx, int ty, uint16_t tile, uint8_t pal = 0);
void setTextSharedColor(bool sub, int idx, uint16_t rgb15);
void drawTextBoxed(bool sub, int tx, int ty, const char* text, TextColor color = COL_WHITE);
void clearText(bool sub);
void clearTextRect(bool sub, int tx, int ty, int w, int h);
void drawText(bool sub, int tx, int ty, const char* text, TextColor color = COL_WHITE);
// Top screen only: label at a pixel position (px,py = top-left of the 5x7 glyph box) with a custom glyph advance (6 = Phaser size-6 text).
void drawTextPx(int px, int py, const char* text, TextColor color = COL_WHITE, int adv = 6, uint8_t bgIdx = 0);
// Static-label cache for drawTextPx/drawEllipsePx: when `key` matches the previous frame the composed tiles (still resident in VRAM)
// are re-applied to the map and true is returned, so the caller skips drawing. Otherwise drawing is recorded until endTextCache().
bool beginTextCache(uint32_t key);
void endTextCache();
void invalidateTextCache();
void drawEllipsePx(int cx, int cy, int rx, int ry, uint8_t fillIdx, uint8_t strokeIdx, uint8_t pal, uint8_t bgIdx = 0);
void drawPanel(int tx, int ty, int w, int h, uint8_t pal);
void drawTextCentered(bool sub, int ty, const char* text, TextColor color = COL_WHITE);

} // namespace Gfx
