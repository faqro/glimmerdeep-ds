#pragma once

#include "wiistero/config.hpp"

// MQTT-over-WebSocket strategy ("@trystero-p2p/mqtt" 0.27.0).
//   - default brokers: wiistero::defaultMqttBrokers() (all 4 are used by default)
//   - MQTT 3.1.1, WebSocket subprotocol "mqtt", QoS 0, clean session, keepalive 60 s
//   - broker URLs may carry credentials: wss://user:pass@host/path
// Nostr and MQTT rooms never see each other: both peers must use the same strategy.
namespace wiistero {
namespace transports {
inline SignalingStrategy mqtt() { return SignalingStrategy::MQTT; }
constexpr uint32_t kMqttDefaultRedundancy = 4;
} // namespace transports
} // namespace wiistero
