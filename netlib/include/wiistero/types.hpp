#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "wiistero/json.hpp"

namespace wiistero {

using Bytes = std::vector<uint8_t>;
using Unsubscribe = std::function<void()>;

/// Action payload. Matches Trystero's three wire formats: text (string), JSON value, binary.
struct Payload {
    enum class Kind : uint8_t { Text = 0, Json = 1, Binary = 2 };
    Kind kind = Kind::Text;
    std::string text;
    wiistero::Json json;
    Bytes bytes;

    static Payload fromText(std::string s) { Payload p; p.kind = Kind::Text; p.text = std::move(s); return p; }
    static Payload fromJson(wiistero::Json j) { Payload p; p.kind = Kind::Json; p.json = std::move(j); return p; }
    static Payload fromBinary(Bytes b) { Payload p; p.kind = Kind::Binary; p.bytes = std::move(b); return p; }
    static Payload fromBinary(const uint8_t* data, size_t len) { return fromBinary(Bytes(data, data + len)); }

    /// Bytes as sent on the wire: UTF-8 for text, serialized JSON for JSON, raw for binary.
    Bytes toBytes() const;
    size_t byteLength() const;
    bool isText() const { return kind == Kind::Text; }
    bool isJson() const { return kind == Kind::Json; }
    bool isBinary() const { return kind == Kind::Binary; }
};

enum class ErrorKind { None, Aborted, Disconnected, Timeout, Rejected, Failed };

struct Status {
    bool ok = true;
    ErrorKind kind = ErrorKind::None;
    std::string message;
    explicit operator bool() const { return ok; }
    static Status success() { return {}; }
    static Status failure(ErrorKind k, std::string m) { Status s; s.ok = false; s.kind = k; s.message = std::move(m); return s; }
};

/// Cooperative cancellation (AbortSignal equivalent). Copies share state.
class CancelToken {
public:
    CancelToken() : flag_(std::make_shared<bool>(false)) {}
    void cancel() { *flag_ = true; }
    bool cancelled() const { return *flag_; }

private:
    std::shared_ptr<bool> flag_;
};

/// Sender context passed to action handlers (`ctx` in Trystero).
struct PeerContext {
    std::string peerId;
    std::string userId;
    std::optional<Json> metadata;
};

struct ReceiveContext : PeerContext {
    uint64_t byteLength = 0;
};

struct PeerInfo {
    std::string peerId;
    std::string userId;
    bool direct = true;
    int hops = 1;
};

struct SelfInfo {
    std::string peerId;
    std::string userId;
    std::string roomId;
    bool persistentIdentity = false;
};

struct PeerEvent {
    std::string peerId;
    std::string userId;
};

struct UserEvent {
    std::string userId;
    std::string peerId; ///< the peer that triggered the event
};

/// Error codes follow Trystero 0.27.0: "relay-failed", "peer-connect-failed", "decrypt-failed",
/// "handshake-failed", "room-full", "peer-error", "identity-failed".
struct ErrorInfo {
    std::string code;
    std::string message;
    std::string peerId;
    std::string appId;
    std::string roomId;
    bool turnConfigured = false;
};

enum class ConnectionState { New, Connecting, Connected, Disconnected, Failed, Closed };
enum class RelayState { Connecting, Connected, Disconnected, Failed };

const char* toString(ConnectionState s);
const char* toString(RelayState s);

struct ConnectionStateEvent {
    std::string peerId;
    ConnectionState state = ConnectionState::New;
};

struct RelayStateEvent {
    std::string url;
    RelayState state = RelayState::Connecting;
};

} // namespace wiistero
