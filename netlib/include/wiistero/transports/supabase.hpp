#pragma once

#include "wiistero/config.hpp"

// Supabase Realtime strategy ("@trystero-p2p/supabase" 0.27.0): Phoenix broadcast channels over a WebSocket.
//   - WiisteroConfig::appId = the Supabase project URL, RelayConfig::supabaseKey = the anon public key
// Rooms on different strategies never see each other: both peers must use the same strategy and project.
namespace wiistero {
namespace transports {
inline SignalingStrategy supabase() { return SignalingStrategy::Supabase; }
} // namespace transports
} // namespace wiistero
