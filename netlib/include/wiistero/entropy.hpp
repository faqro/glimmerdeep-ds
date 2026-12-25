#pragma once

#include <cstddef>
#include <cstdint>

namespace wiistero {

/// Mixes extra entropy (controller input timing, clock jitter, ...) into the library's CSPRNG. Strongly
/// recommended on platforms without a documented hardware RNG; call it before Client::initialize() and
/// periodically afterwards. Thread-safe.
void addEntropy(const uint8_t* data, size_t length);

} // namespace wiistero
