#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "wiistero/action.hpp"
#include "wiistero/config.hpp"
#include "wiistero/types.hpp"

namespace wiistero {

class Client;
namespace detail {
struct RoomShared;
}

/// A joined Trystero-compatible room.
///
/// Thread model: networking runs on a worker thread; all user callbacks are queued and run
/// inside update() on the calling thread. Methods may be called from the game thread.
class Room {
public:
    explicit Room(Client& client);
    ~Room();
    Room(const Room&) = delete;
    Room& operator=(const Room&) = delete;

    /// Joins `roomId` (same appId + roomId + strategy as Trystero peers to find each other).
    /// Returns false if already joined, the config is invalid, or identity setup failed.
    bool join(const std::string& roomId);
    /// Announces departure to peers and closes every connection. Safe to call twice.
    void leave();
    /// True after join() succeeded and until leave().
    bool isConnected() const;

    const std::string& roomId() const;
    std::string getPeerId() const;
    std::string getUserId() const;
    SelfInfo getSelf() const;
    /// Peer IDs of authenticated, active peers (Trystero's Object.keys(room.getPeers())).
    std::vector<std::string> getPeers() const;
    std::vector<PeerInfo> getPeerInfos() const;
    /// userId -> peer IDs (excludes the local user).
    std::map<std::string, std::vector<std::string>> getUsers() const;

    /// Round-trip time over the data channel in milliseconds (room.ping(peerId)).
    void ping(const std::string& peerId, std::function<void(const Status&, uint32_t roundTripMs)> callback,
              uint32_t timeoutMs = 0);

    Action makeAction(const std::string& name);
    RequestAction makeRequestAction(const std::string& name);

    Unsubscribe onPeerJoin(std::function<void(const PeerEvent&)> handler);
    Unsubscribe onPeerLeave(std::function<void(const PeerEvent&)> handler);
    Unsubscribe onUserJoin(std::function<void(const UserEvent&)> handler);
    Unsubscribe onUserLeave(std::function<void(const UserEvent&)> handler);
    Unsubscribe onError(std::function<void(const ErrorInfo&)> handler);
    Unsubscribe onConnectionState(std::function<void(const ConnectionStateEvent&)> handler);
    Unsubscribe onRelayState(std::function<void(const RelayStateEvent&)> handler);

    /// Dispatches queued events and action messages to user callbacks.
    void update();

private:
    friend class Client;
    std::shared_ptr<detail::RoomShared> shared_;
    Client& client_;
};

} // namespace wiistero
