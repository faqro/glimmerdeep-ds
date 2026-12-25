#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wiistero {

enum class SignalingStrategy {
    Nostr, ///< Trystero's default strategy (package "trystero" / "@trystero-p2p/nostr")
    MQTT,  ///< "@trystero-p2p/mqtt"
    /// "@trystero-p2p/ws-relay": a self-hosted WebSocket pub/sub relay. It has no default relays: set RelayConfig::urls.
    WsRelay,
    /// "@trystero-p2p/supabase": a Supabase Realtime project. `appId` is the project URL and RelayConfig::supabaseKey the
    /// anon (public) key, exactly like Trystero's config; RelayConfig::urls is ignored.
    Supabase,
    /// "@trystero-p2p/firebase": a Firebase Realtime Database. `appId` is the database URL (with the same optional
    /// `firebasePath`), reached through the database's REST API. RelayConfig::urls is ignored.
    Firebase,
    /// "@trystero-p2p/torrent": WebTorrent trackers (wss://). Default trackers are Trystero's; RelayConfig::urls overrides them.
    Torrent,
    /// A signaling backend supplied by the application: RelayConfig::customFactory (see wiistero/transports/custom.hpp).
    /// This is how a game that uses Trystero's createTopicStrategy() with its own transport can be joined.
    Custom
};

class TopicTransport;

struct RelayConfig {
    /// Overrides the default relay/broker list. Entries are ws:// or wss:// URLs. Required for SignalingStrategy::WsRelay,
    /// which has no default relays; entries are the endpoints handed to RelayConfig::customFactory for Custom.
    std::vector<std::string> urls;
    /// How many of the default relays to use (0 = strategy default: 5 for Nostr, 4 for MQTT, 3 for Torrent).
    /// Ignored when `urls` is set, exactly like Trystero's relayConfig.redundancy.
    uint32_t redundancy = 0;
    bool automaticReconnect = true;
    bool warnOnRelayFailure = true;
    /// Supabase: the project's anon (public) key (Trystero's relayConfig.supabaseKey). Required for SignalingStrategy::Supabase.
    std::string supabaseKey;
    /// Firebase: the node under which rooms live (Trystero's relayConfig.firebasePath). Empty = "__trystero__".
    std::string firebasePath;
    /// Firebase: an ID token or database secret, sent as the `auth` query parameter. Empty = unauthenticated access, which
    /// is what Trystero's own default configuration uses (the database rules must allow it).
    std::string firebaseAuth;
    /// Custom: creates the transport for one endpoint of `urls` (or one transport with an empty URL when `urls` is empty).
    /// Called on the networking thread when a room is joined.
    std::function<std::unique_ptr<TopicTransport>(const std::string& url)> customFactory;
};

struct IceServer {
    std::vector<std::string> urls; ///< stun:, stuns:, turn: or turns: URLs
    std::string username;
    std::string credential;
};

/// Which side of the DTLS handshake Wiistero takes when it sends the SDP offer.
enum class DtlsRole {
    /// Offers say `a=setup:actpass` (RFC 8829) and the answerer picks the role. Current browsers answer `active`, so
    /// Wiistero becomes the DTLS *server*, and mbedTLS cannot reassemble the fragmented ClientHello that Chrome's
    /// BoringSSL sends: the connection then fails with "SSL - The requested feature is not available".
    Standard,
    /// Offers say `a=setup:active`: the browser answers `passive` and Wiistero is always the DTLS client, whichever
    /// side's offer wins Trystero's offer/answer race. Technically outside JSEP, but accepted by Chrome. Default.
    Client,
};

struct IceConfig {
    /// Google x3 + Cloudflare STUN (Trystero 0.27.0 defaults).
    bool useDefaultServers = true;
    /// Extra STUN/TURN servers. Equivalent to Trystero's turnConfig (appended after the defaults).
    std::vector<IceServer> additionalServers;
    /// RTCConfiguration.iceTransportPolicy = "relay".
    bool relayOnly = false;
    /// DTLS role taken by the offerer. See DtlsRole; set Standard to send spec-conformant `actpass` offers.
    DtlsRole dtlsRole = DtlsRole::Client;
    uint32_t gatheringTimeoutMs = 15000;
    /// Accepted for configuration parity with browsers (rtcConfig.iceCandidatePoolSize). No effect.
    uint32_t candidatePoolSize = 0;
    /// Also forward libdatachannel/libjuice's per-packet diagnostics (ICE checks, DTLS, SCTP) to the log handler at
    /// Debug level. Very chatty; for diagnosing connection problems. Takes effect at the first connection.
    bool verboseLogging = false;
};

struct TlsConfig {
    bool verifyPeer = true;
    /// PEM bundle of trusted CAs. If empty, the platform trust store is used where available
    /// (Windows root store, /etc/ssl on Linux). Platforms without a trust store (consoles): supply a bundle
    /// (for example Mozilla's cacert.pem) or set verifyPeer=false.
    std::string caBundlePem;
};

/// Resource limits (Wiistero limits, not Trystero protocol constants; tune per game).
struct ResourceLimits {
    /// Most simultaneous remote peers (connected or still handshaking). Further connections are dropped.
    uint32_t maxPeers = 8;
    /// Action deliveries buffered between update() calls. Messages beyond this are dropped and an
    /// "message-queue-full" error is reported. Size it for (message rate x time between update() calls).
    uint32_t maxQueuedMessages = 4096;
    /// Largest single action payload sent or accepted. Trystero's own default is 256 MiB: far too large for a console.
    uint32_t maxMessageBytes = 1024 * 1024;
    /// Half-open WebRTC negotiations tolerated at once (Trystero uses 64).
    uint32_t maxPendingConnections = 64;
    /// Per-peer data channel send buffer high-water mark; senders pause above it (backpressure).
    uint32_t maxBufferedBytesPerPeer = 512 * 1024;
    /// Total bytes reserved for in-flight chunked receives across all peers.
    uint64_t maxReceiveBytes = 4ull * 1024 * 1024;
};

/// Wall-clock handling. Nostr events carry a creation time and peers subscribe with `since: now`, so a clock that
/// is off by hours makes a peer invisible. Some consoles store LOCAL time (no timezone), so by default Wiistero
/// learns the correction from the HTTP Date header of the relay connection.
struct ClockConfig {
    /// Seconds added to the system clock. Non-zero pins the correction and turns relay-based learning off.
    int64_t offsetSeconds = 0;
    /// Learn the correction from relay handshakes (ignored when offsetSeconds is non-zero).
    bool syncFromRelays = true;
};

struct IdentityStorage {
    /// Persistent-identity hooks. If both are unset and `identityPath` is empty the identity is ephemeral.
    std::function<bool(std::string& userKey)> load;
    std::function<bool(const std::string& userKey)> save;
};

struct WiisteroConfig {
    std::string appId;
    std::string password; ///< Optional room password (PBKDF2-SHA256, 600000 iterations).

    SignalingStrategy strategy = SignalingStrategy::Nostr;

    RelayConfig relay;
    IceConfig ice;
    TlsConfig tls;
    ResourceLimits limits;
    ClockConfig clock;

    /// Trystero's trickleIce option. false = wait for ICE gathering to finish and send one complete SDP (non-trickle).
    bool trickleIce = true;

    /// Reuse one userId across sessions. Needs `identityPath` or `identityStorage`.
    bool persistentIdentity = true;
    std::string identityPath;
    IdentityStorage identityStorage;
    /// Import a specific user identity ("trystero_uk_..." key exported by Trystero's exportUserIdentity).
    std::string identityKey;

    /// Optional cap on distinct users in the room (Trystero's maxUsers). 0 = unlimited.
    uint32_t maxUsers = 0;

    /// Passive rooms listen for announcements but never announce themselves (Trystero's `passive`).
    bool passive = false;

    /// Run networking on a dedicated worker thread (default). Callbacks still only run from update().
    bool useWorkerThread = true;
};

/// Default relay lists copied from the pinned Trystero 0.27.0 packages.
const std::vector<std::string>& defaultNostrRelays();
const std::vector<std::string>& defaultMqttBrokers();
/// WebTorrent trackers of @trystero-p2p/torrent 0.27.0 (three of them are used by default, in this order).
const std::vector<std::string>& defaultTorrentTrackers();
/// Default ICE servers: stun.l.google.com, stun1, stun2 (19302) and stun.cloudflare.com:3478.
std::vector<IceServer> defaultIceServers();

} // namespace wiistero
