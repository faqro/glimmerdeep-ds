#pragma once

#include <cstdint>

namespace wiistero {

/// Unix time in seconds as Wiistero sees it: the system clock plus the correction (see ClockConfig).
/// Use it instead of time(): some consoles have no timezone, so their clock reads local time rather than UTC.
int64_t unixTime();

/// Sets the correction in seconds and stops relay-based clock learning. Same as ClockConfig::offsetSeconds,
/// but can be called at any time.
void setClockOffset(int64_t seconds);

} // namespace wiistero
