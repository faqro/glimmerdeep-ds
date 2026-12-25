#pragma once

#include "wiistero/config.hpp"

// Firebase Realtime Database strategy ("@trystero-p2p/firebase" 0.27.0), spoken over the database's REST + server-sent-events API.
//   - WiisteroConfig::appId = the database URL, RelayConfig::firebasePath = root node (default "__trystero__"),
//     RelayConfig::firebaseAuth = optional auth token
// Rooms on different strategies never see each other: both peers must use the same strategy and database.
namespace wiistero {
namespace transports {
inline SignalingStrategy firebase() { return SignalingStrategy::Firebase; }
} // namespace transports
} // namespace wiistero
