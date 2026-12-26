#pragma once
#include <cstddef>
#include <cstdint>

// The online-only code (Wiistero, libdatachannel, mbedTLS, usrsctp, dswifi and the co-op glue) is linked into an overlay at
// the top of main RAM (tools/link_online.py) and stays on the card until CO-OP is first opened. Until then single-player
// uses that memory for audio samples.
namespace Overlay {

void reserve();  // call once at boot, before the heap grows into the region
bool loaded();
bool load();     // copies nitro:/online.ovl into place and runs its static constructors (kept until power-off)
uint8_t* region();
size_t regionSize();

} // namespace Overlay
