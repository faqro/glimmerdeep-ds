#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "wiistero/types.hpp"

namespace wiistero {

namespace detail {
struct ActionCore;
struct RequestCore;
} // namespace detail

struct SendOptions {
    /// Empty = broadcast to every active peer. Otherwise only these peer IDs.
    std::vector<std::string> targets;
    /// Optional metadata delivered to the receiver in PeerContext::metadata (<= ~16 KB).
    std::optional<Json> metadata;
    /// Called per peer with 0..1 as data is handed to the data channel.
    std::function<void(double progress, const PeerContext&)> onProgress;
    /// Called once all targets finished (or failed).
    std::function<void(const Status&)> onComplete;
    CancelToken cancel;
};

/// A named message channel, equivalent to `room.makeAction(name)`.
/// Handles are cheap to copy. Names are 1-32 UTF-8 bytes and must not start with "@_".
class Action {
public:
    using MessageHandler = std::function<void(const Payload&, const PeerContext&)>;
    /// Simple raw form: (peerId, data, length). Text/JSON payloads are delivered as their UTF-8 bytes.
    using RawHandler = std::function<void(const std::string& peerId, const uint8_t* data, size_t length)>;
    /// Return false to reject an incoming transfer before it is received. Runs on the network
    /// thread; keep it short and thread-safe.
    using ReceiveGate = std::function<bool(const ReceiveContext&)>;
    using ProgressHandler = std::function<void(double progress, const PeerContext&)>;

    Action() = default;
    bool valid() const { return static_cast<bool>(core_); }
    const std::string& name() const;

    /// Queues `data` for every active peer (or SendOptions::targets). Returns false if the
    /// action is invalid or the room has been left. Delivery results arrive through onComplete.
    bool send(const Payload& data, SendOptions options = {});
    bool send(const std::string& text, SendOptions options = {});
    bool send(const char* text, SendOptions options = {});
    bool send(const Json& value, SendOptions options = {});
    bool send(const uint8_t* data, size_t length, SendOptions options = {});
    bool send(const Bytes& data, SendOptions options = {});

    bool sendTo(const std::string& peerId, const Payload& data, SendOptions options = {});
    bool sendTo(const std::string& peerId, const uint8_t* data, size_t length, SendOptions options = {});
    bool sendTo(const std::string& peerId, const std::string& text, SendOptions options = {});
    bool sendTo(const std::string& peerId, const Json& value, SendOptions options = {});

    /// Handlers run from Room::update()/Client::update() on the thread that calls it.
    Unsubscribe onMessage(MessageHandler handler);
    Unsubscribe onBytes(RawHandler handler);
    void onReceive(ReceiveGate gate);
    Unsubscribe onReceiveProgress(ProgressHandler handler);

private:
    friend class Room;
    explicit Action(std::shared_ptr<detail::ActionCore> core) : core_(std::move(core)) {}
    std::shared_ptr<detail::ActionCore> core_;
};

struct RequestOptions {
    std::string target; ///< peer ID to ask (required)
    std::optional<Json> metadata;
    uint32_t timeoutMs = 0; ///< 0 = no timeout
    std::function<void(double progress, const PeerContext&)> onProgress;
    CancelToken cancel;
};

struct RequestResult {
    Status status;
    Payload payload; ///< valid when status.ok
};

/// `room.makeAction(name, {kind: 'request'})`: request/response over the same wire format.
class RequestAction {
public:
    /// Handler returns the response. Throwing/returning std::nullopt sends an error response.
    using RequestHandler = std::function<std::optional<Payload>(const Payload&, const PeerContext&)>;
    using ResultCallback = std::function<void(const RequestResult&)>;

    RequestAction() = default;
    bool valid() const { return static_cast<bool>(core_); }

    bool request(const Payload& data, RequestOptions options, ResultCallback callback);
    void onRequest(RequestHandler handler);
    void onReceive(Action::ReceiveGate gate);

private:
    friend class Room;
    explicit RequestAction(std::shared_ptr<detail::RequestCore> core) : core_(std::move(core)) {}
    std::shared_ptr<detail::RequestCore> core_;
};

} // namespace wiistero
