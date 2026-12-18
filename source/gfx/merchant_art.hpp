#pragma once
#include <cstdint>

namespace Gfx {

// The 5 merchants (16x22 sprite, art in the top 15 rows) from PixelArtGenerator's merchantBase/withRows/merchantVariants:
// 0 Mimi, 1 Bram (blue shirt, brown beard), 2 Odette (green shirt), 3 Gus (orange shirt, moustache), 4 Pip (purple shirt, long white beard).
// Letters of `kMerchantKeys` map to MerchantArt::colors (0xRRGGBB) by position; '.' is transparent. 'X' is the variant's facial hair.
inline constexpr int MERCHANT_COUNT = 5, MERCHANT_W = 16, MERCHANT_H = 15, MERCHANT_COLORS = 7;
inline constexpr const char* kMerchantKeys = "oHTSCGX";
inline constexpr const char* MERCHANT_NAMES[MERCHANT_COUNT] = { "Mimi", "Bram", "Odette", "Gus", "Pip" };
inline constexpr const char* MERCHANT_SHOP_TITLES[MERCHANT_COUNT] = {
    "MIMI'S MAGICAL WARES", "BRAM'S MAGICAL WARES", "ODETTE'S MAGICAL WARES", "GUS'S MAGICAL WARES", "PIP'S MAGICAL WARES",
};

struct MerchantArt {
    const char* rows[MERCHANT_H];
    uint32_t colors[MERCHANT_COLORS];
};

inline constexpr MerchantArt MERCHANT_ART[MERCHANT_COUNT] = {
    { { ".....oooooo.....",
        "....oHHHHHHo....",
        "...oHHHHHHHHo...",
        "..oHHHHHHHHHHo..",
        ".oTTTTTTTTTTTTo.",
        "..oSSSSSSSSSSo..",
        "..oSSoSSSSSoSo..",
        "..oSSSSSSSSSSo..",
        "...oCCCCCCCCo...",
        "..oCCCCCCCCCCo..",
        "..oCCGGGGGGCCo..",
        "..oCCCCCCCCCCo..",
        "..oCCCCCCCCCCo..",
        "...oCCooooCCo...",
        "...ooo....ooo..." },
      { 0x100d24, 0x5b3a70, 0xffd275, 0xffe5d9, 0xe0569c, 0xffd275, 0 } },
    { { ".....oooooo.....",
        "....oHHHHHHo....",
        "...oHHHHHHHHo...",
        "..oHHHHHHHHHHo..",
        ".oTTTTTTTTTTTTo.",
        "..oSSSSSSSSSSo..",
        "..oSSoSSSSSoSo..",
        "..oSXXXXXXXXSo..",
        "...oCXXXXXXCo...",
        "..oCCCCCCCCCCo..",
        "..oCCGGGGGGCCo..",
        "..oCCCCCCCCCCo..",
        "..oCCCCCCCCCCo..",
        "...oCCooooCCo...",
        "...ooo....ooo..." },
      { 0x100d24, 0x1e3a8a, 0xffd275, 0xf1d0b0, 0x3b82f6, 0xffd275, 0x5b3a1e } },
    { { ".....oooooo.....",
        "....oHHHHHHo....",
        "...oHHHHHHHHo...",
        "..oHHHHHHHHHHo..",
        ".oTTTTTTTTTTTTo.",
        "..oSSSSSSSSSSo..",
        "..oSSoSSSSSoSo..",
        "..oSSSSSSSSSSo..",
        "...oCCCCCCCCo...",
        "..oCCCCCCCCCCo..",
        "..oCCGGGGGGCCo..",
        "..oCCCCCCCCCCo..",
        "..oCCCCCCCCCCo..",
        "...oCCooooCCo...",
        "...ooo....ooo..." },
      { 0x100d24, 0x14532d, 0xfde68a, 0xe0ac69, 0x22c55e, 0xfde68a, 0 } },
    { { ".....oooooo.....",
        "....oHHHHHHo....",
        "...oHHHHHHHHo...",
        "..oHHHHHHHHHHo..",
        ".oTTTTTTTTTTTTo.",
        "..oSSSSSSSSSSo..",
        "..oSSoSSSSSoSo..",
        "..oSSXXSSXXSSo..",
        "...oCCCCCCCCo...",
        "..oCCCCCCCCCCo..",
        "..oCCGGGGGGCCo..",
        "..oCCCCCCCCCCo..",
        "..oCCCCCCCCCCo..",
        "...oCCooooCCo...",
        "...ooo....ooo..." },
      { 0x100d24, 0x7c2d12, 0xfbbf24, 0xf1c27d, 0xf97316, 0xfde68a, 0x2b1a0e } },
    { { ".....oooooo.....",
        "....oHHHHHHo....",
        "...oHHHHHHHHo...",
        "..oHHHHHHHHHHo..",
        ".oTTTTTTTTTTTTo.",
        "..oSSSSSSSSSSo..",
        "..oSSoSSSSSoSo..",
        "..oSXXXXXXXXSo..",
        "...oXXXXXXXXo...",
        "..oCCXXXXXXCCo..",
        "..oCCGGGGGGCCo..",
        "..oCCCCCCCCCCo..",
        "..oCCCCCCCCCCo..",
        "...oCCooooCCo...",
        "...ooo....ooo..." },
      { 0x100d24, 0x4c1d95, 0xfcd34d, 0x8d5524, 0xa855f7, 0xfcd34d, 0xe5e7eb } },
};

// Palette index 1..MERCHANT_COLORS of the pixel (0 = transparent / outside the art)
inline int merchantPixel(int id, int x, int y) {
    if (id < 0 || id >= MERCHANT_COUNT || x < 0 || x >= MERCHANT_W || y < 0 || y >= MERCHANT_H) return 0;
    const char c = MERCHANT_ART[id].rows[y][x];
    for (int i = 0; i < MERCHANT_COLORS; i++) if (kMerchantKeys[i] == c) return i + 1;
    return 0;
}

} // namespace Gfx
