#pragma once
#include <cstdint>

namespace Gfx {

// Floor-themed replacements for the mushroom prop on floors 2-6 (12x14 each), from PixelArtGenerator's decoArt.
// Index = levelIndex - 1: crystal cluster, teal bracket fungus, acid urn, golden gear, withered thorn rose.
// Palette letters in `keys` map to `colors` (0xRRGGBB) by position; '.' is transparent.
struct DecoArt {
    const char* rows[14];
    int rowCount;
    const char* keys;
    uint32_t colors[6];
};

inline constexpr int DECO_W = 12, DECO_H = 14, DECO_MAX_COLORS = 6;

inline constexpr DecoArt DECO_ART[5] = {
    { { ".....oo.....",
        "....oCCo.oo.",
        "...oCwCCooCo",
        ".o.oCCCCoCCo",
        "oCooCCwCCCCo",
        "oCCoCCCCCCDo",
        "oCCCCCCCCDDo",
        "oCCCCCCDDDo.",
        ".oCCCDDDDoo.",
        "..ooDDDDoo..",
        ".oBBBBBBBBo.",
        "oBBBBBBBBBBo",
        ".oooooooooo." },
      13, "oCwDB", { 0x0e1a33, 0x6ef3ff, 0xffffff, 0x2f8fc9, 0x4a6fa5 } },
    { { "............",
        "..oooooooo..",
        ".oTTwTTTTTo.",
        "oTTTTTTwTTTo",
        "oSSSSSSSSSSo",
        ".ooooSSooooo",
        "....oSSo.oo.",
        "....oSSooTTo",
        "..oo.oSSoooo",
        ".oMMMMSSMMo.",
        "oMMMMMMMMMMo",
        ".oooooooooo." },
      12, "oTwSM", { 0x100d24, 0x34d399, 0xd1fae5, 0xecfdf5, 0x3f6b4f } },
    { { ".....o.o....",
        "....oAo.oo..",
        "...oAwAoAAo.",
        ".oooooooooo.",
        ".oAAwAAAAAo.",
        ".oCCPCCCCCo.",
        "oCCCCCCPCCCo",
        "oCCPCCCCCCCo",
        "oCCCCCCCCPCo",
        ".oCCCCCCCCo.",
        "..oDDDDDDo..",
        "..oooooooo.." },
      12, "oAwCPD", { 0x0b1f1a, 0xa6ff4d, 0xf7ffd9, 0xb45309, 0x5eead4, 0x78350f } },
    { { ".....oo.....",
        "..oo.GG.oo..",
        ".oGGoGGoGGo.",
        "..oGGGGGGo..",
        "ooGGwGGoGGoo",
        "oGGGGooGGGGo",
        "ooGGwGGoGGoo",
        "..oGGGGGGo..",
        ".oGGoGGoGGo.",
        "..oo.GG.oo..",
        ".....oo.....",
        "..oSSSSSSo..",
        ".oSSSSSSSSo.",
        ".oooooooooo." },
      14, "oGwS", { 0x100d24, 0xffd275, 0xfff3c4, 0x82556b } },
    { { "....oooo....",
        "...oMMMMo...",
        "..oMmMMmMo..",
        "..oMMhhMMo..",
        "..oMmMMmMo..",
        "...oMMMMo...",
        "....oSSo..o.",
        ".o..oSSo.oo.",
        "oo.oSSSo....",
        ".oooSSoo.o..",
        "....oSSo.oo.",
        "..oooSSooo..",
        ".oSSSSSSSSo.",
        ".oooooooooo." },
      14, "oMmhS", { 0x0b0917, 0xff47b6, 0xc026a0, 0xffd1ec, 0x5b3a70 } },
};

// Palette index 1..DECO_MAX_COLORS of the pixel (x, y) of floor `levelIndex` (1..5); 0 = transparent
inline int decoPixel(int levelIndex, int x, int y) {
    const DecoArt& a = DECO_ART[levelIndex - 1];
    if (x < 0 || x >= DECO_W || y < 0 || y >= a.rowCount) return 0;
    const char ch = a.rows[y][x];
    for (int k = 0; a.keys[k]; k++) {
        if (a.keys[k] == ch) return k + 1;
    }
    return 0;
}

} // namespace Gfx
