#pragma once

#include "wiistero/config.hpp"

// WebTorrent tracker strategy ("@trystero-p2p/torrent" 0.27.0): peers announce pre-generated SDP offers to a tracker.
//   - RelayConfig::urls = WebSocket trackers (defaultTorrentTrackers() when empty); trickle ICE is always off
// Rooms on different strategies never see each other: both peers must use the same strategy.
namespace wiistero {
namespace transports {
inline SignalingStrategy torrent() { return SignalingStrategy::Torrent; }
} // namespace transports
} // namespace wiistero
