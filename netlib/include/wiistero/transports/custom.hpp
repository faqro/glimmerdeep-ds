#pragma once

#include <functional>
#include <string>
#include <vector>

#include "wiistero/config.hpp"

// Custom signaling strategy: the C++ counterpart of Trystero's createTopicStrategy() (@trystero-p2p/core).
//
// Rooms are found through a publish/subscribe service that is addressed by *topics*:
//   - every peer subscribes to two topics: the room topic (everybody in the room) and its own peer topic (direct messages)
//   - a peer announces itself by publishing a short JSON message to the room topic (isAnnouncement = true), repeatedly
//     (Wiistero calls publish() again about every minute, after reconnects and whenever its relay becomes ready)
//   - offers, answers and candidates are published to the *other* peer's topic
// Topics and messages are opaque strings produced by Wiistero (topics are base64url hashes, messages are JSON with the SDP
// encrypted); the transport only has to move them and must deliver every message to every subscriber of the topic except the
// one that published it (delivery to the publisher itself is also harmless).
//
// Usage:
//   cfg.strategy = wiistero::SignalingStrategy::Custom;
//   cfg.relay.urls = {"my-backend://room-service"};   // optional: one transport per entry, the entry is passed to the factory
//   cfg.relay.customFactory = [](const std::string& url) { return std::make_unique<MyTransport>(url); };
// Both sides of a room must use the same backend (for example a Trystero game whose createTopicStrategy() publishes to the
// same service), the same appId and the same room ID, like every other strategy.
//
// Threading: all member functions are called on Wiistero's networking thread, and `receive` must also be called there, from
// inside poll() (or from the other member functions). The transport must not block for long.
namespace wiistero {

class TopicTransport {
public:
    virtual ~TopicTransport() = default;

    using Receive = std::function<void(const std::string& topic, const std::string& message)>;

    /// Starts the transport and subscribes to `topics`, delivering incoming messages through `receive`. Called once per room.
    virtual void subscribe(const std::vector<std::string>& topics, Receive receive) = 0;
    /// Sends `message` to everybody subscribed to `topic`. Announcements (isAnnouncement) are repeated by Wiistero, so a
    /// transport may drop messages while it is not connected; a transport that wants to replay the latest announcement
    /// after reconnecting can remember the last one per topic.
    virtual void publish(const std::string& topic, const std::string& message, bool isAnnouncement) = 0;
    /// Called every networking tick (a few milliseconds apart): drive sockets and timers here.
    virtual void poll() {}
    /// True once the transport is connected and subscribed; Wiistero starts announcing when this turns true.
    virtual bool ready() const = 0;
    /// True if the transport could never connect (for example an invalid endpoint); contributes to the relay-failed error.
    virtual bool failed() const { return false; }
    /// Releases everything. Called when the room is left.
    virtual void close() {}
};

namespace transports {
inline SignalingStrategy custom() { return SignalingStrategy::Custom; }
} // namespace transports

} // namespace wiistero
