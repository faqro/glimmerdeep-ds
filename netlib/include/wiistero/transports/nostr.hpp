#pragma once

#include "wiistero/config.hpp"

// Nostr strategy (package "trystero" / "@trystero-p2p/nostr" 0.27.0).
//   - default relay list: wiistero::defaultNostrRelays() (30 relays, 5 chosen per appId by default,
//     shuffled with the same seeded shuffle Trystero uses so both sides pick the same relays)
//   - config:  cfg.strategy = SignalingStrategy::Nostr;
//              cfg.relay.urls / cfg.relay.redundancy to override (Trystero's relayConfig)
namespace wiistero {
namespace transports {
inline SignalingStrategy nostr() { return SignalingStrategy::Nostr; }
constexpr uint32_t kNostrDefaultRedundancy = 5;
} // namespace transports
} // namespace wiistero
