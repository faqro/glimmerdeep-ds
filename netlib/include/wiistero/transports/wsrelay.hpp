#pragma once

#include "wiistero/config.hpp"

// WebSocket relay strategy ("@trystero-p2p/ws-relay" 0.27.0): a self-hosted pub/sub server speaking JSON over a plain WebSocket.
//   - no default relays: RelayConfig::urls (ws:// or wss://) is required
//   - client -> server {"type":"subscribe"|"unsubscribe"|"publish","topic":...,"payload":...}, server -> client {"topic","payload"}
//   - topics are Trystero's hashed room/self topics (base64url), so a server may restrict them to [A-Za-z0-9_-]
// Rooms on different strategies never see each other: both peers must use the same strategy and relay.
namespace wiistero {
namespace transports {
inline SignalingStrategy wsRelay() { return SignalingStrategy::WsRelay; }
} // namespace transports
} // namespace wiistero
