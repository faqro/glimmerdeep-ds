#pragma once

#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "wiistero/config.hpp"
#include "wiistero/http.hpp"
#include "wiistero/identity.hpp"
#include "wiistero/room.hpp"

namespace wiistero {

namespace detail {
class Engine;
struct HttpCallbackQueue;
}

/// Owns the networking worker, identity and configuration shared by rooms.
class Client {
public:
    explicit Client(WiisteroConfig config);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;

    /// Initializes networking and cryptography and starts the worker. Never blocks on the network.
    bool initialize();
    bool isInitialized() const;
    const WiisteroConfig& config() const { return config_; }

    /// Convenience: create a Room and join it.
    std::shared_ptr<Room> joinRoom(const std::string& roomId);

    /// Runtime signaling failover (nostr <-> mqtt): leaves `room`, then rejoins the same roomId with
    /// `strategy` and returns the new Room. Register actions and handlers again on the result.
    /// `config.relay.urls` is kept as is; if you configured explicit URLs they belong to one backend, so use the
    /// overload below to name the URLs of the new one.
    std::shared_ptr<Room> reconnectWithStrategy(const std::shared_ptr<Room>& room, SignalingStrategy strategy);

    /// Same, with the relay URL list to use from now on (empty = the strategy's default relays/brokers).
    std::shared_ptr<Room> reconnectWithStrategy(const std::shared_ptr<Room>& room, SignalingStrategy strategy,
                                                std::vector<std::string> relayUrls);

    /// Dispatches callbacks for every room created by this client.
    void update();

    /// Leaves all rooms and stops the worker.
    void shutdown();

    /// Strategy used by rooms joined from now on. Leaves `config.relay.urls` untouched: with explicit URLs
    /// configured, use the overload below (or setRelayUrls) so they match the new backend.
    void setStrategy(SignalingStrategy strategy) { config_.strategy = strategy; }

    /// Strategy and relay URLs (Nostr relays or MQTT brokers; empty = defaults) used by rooms joined from now on.
    /// One initialized Client can therefore serve both backends without being re-created.
    void setStrategy(SignalingStrategy strategy, std::vector<std::string> relayUrls) {
        config_.strategy = strategy;
        config_.relay.urls = std::move(relayUrls);
    }

    /// Relay URLs used by rooms joined from now on (empty = the strategy's defaults). Rooms already joined keep theirs.
    void setRelayUrls(std::vector<std::string> relayUrls) { config_.relay.urls = std::move(relayUrls); }

    /// Last initialization error message (empty if none).
    const std::string& lastError() const { return lastError_; }

    /// The user ID shared by every room of this client (valid after initialize()).
    std::string userId() const { return user_ ? user_->userId() : std::string(); }
    /// Exports the user identity in Trystero's "trystero_uk_..." format (empty if unavailable).
    std::string exportIdentity() const { return user_ ? user_->exportKey() : std::string(); }

private:
    friend class Room;
    friend HttpCancel httpRequest(Client& client, HttpRequest req, HttpCallback onDone);
    WiisteroConfig config_;
    std::shared_ptr<detail::Engine> engine_;
    std::shared_ptr<detail::HttpCallbackQueue> httpQueue_;
    std::shared_ptr<UserIdentity> user_;
    std::mutex roomsMutex_;
    std::vector<Room*> rooms_;
    std::set<std::string> joinedKeys_;
    std::string lastError_;
    bool initialized_ = false;
};

using WiisteroClient = Client;

} // namespace wiistero
