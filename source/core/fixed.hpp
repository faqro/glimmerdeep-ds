#pragma once
#include <nds.h>
#include <cstdint>
#include <cstdlib>

// Q12 fixed-point (1.0 == 4096) matching libnds sinLerp/cosLerp (1<<12)
using fx32 = int32_t;
inline constexpr int FX_SHIFT = 12;
inline constexpr fx32 FX_ONE = 1 << FX_SHIFT;

inline constexpr fx32 toFx(int v) { return v << FX_SHIFT; }
inline constexpr int toInt(fx32 v) { return v >> FX_SHIFT; }
inline constexpr fx32 fxMul(fx32 a, fx32 b) { return (fx32)(((int64_t)a * b) >> FX_SHIFT); }
inline constexpr fx32 fxDiv(fx32 a, fx32 b) { return b == 0 ? 0 : (fx32)(((int64_t)a << FX_SHIFT) / b); }

// libnds angle: 0..32767 == 0..2*PI (BRAD_PI == 16384)
inline constexpr int BRAD_FULL = 32768; // does not fit int16_t
inline constexpr int16_t BRAD_HALF = 16384;
inline constexpr int16_t BRAD_QUARTER = 8192;

inline fx32 fxSin(int16_t brad) { return sinLerp(brad); }
inline fx32 fxCos(int16_t brad) { return cosLerp(brad); }

// atan(t) for t in [0, 4096] (Q12) -> brads in [0, 4096] (45 deg); max error ~0.25 deg
inline int32_t fxAtanOctant(int32_t t) {
    int64_t coefQ = 1276LL * 4096 + 346LL * t;
    int64_t prodQ = ((int64_t)(t - 4096) * coefQ) >> 12;
    int64_t innerQ = 4096LL * 4096 - prodQ;
    return (int32_t)(((int64_t)t * innerQ) >> 24);
}

// Fast integer atan2 returning libnds binary radians (0..32767)
[[gnu::noinline]] inline int16_t fxAtan2(int32_t dy, int32_t dx) {
    if (dx == 0 && dy == 0) return 0;
    int32_t ax = std::abs(dx);
    int32_t ay = std::abs(dy);
    int32_t ang; // angle within the first quadrant
    // Q12 ratio of the smaller to the larger magnitude: exact in 32 bits (hardware divider) unless the operand is huge
    const bool steep = ay > ax;
    const int32_t num = steep ? ax : ay, den = steep ? ay : ax;
    const int32_t t = num < (1 << 19) ? div32(num << 12, den) : (int32_t)(((int64_t)num * 4096) / den);
    ang = steep ? BRAD_QUARTER - fxAtanOctant(t) : fxAtanOctant(t);
    int32_t res;
    if (dx >= 0) res = dy >= 0 ? ang : BRAD_FULL - ang;
    else res = dy >= 0 ? BRAD_HALF - ang : BRAD_HALF + ang;
    return (int16_t)(res & (BRAD_FULL - 1));
}

inline int32_t iDistSq(int32_t dx, int32_t dy) { return dx * dx + dy * dy; }
inline int32_t iSqrt(int32_t v) { return v <= 0 ? 0 : swiSqrt(v); }
inline int clampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
