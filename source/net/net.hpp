#pragma once
// Peer-to-peer co-op client for Nintendo DS over Wiistero (Trystero 0.27.0 compatible), wire-compatible with
// glimmerdeep's MultiplayerSystem.ts and glimmerdeep-3ds: same appId, room naming ("gd-" + invite code), action
// names and JSON payloads.
//
// DS constraints:
// - Join-only: DS users cannot create online games and can NEVER become host in a host-migration situation.
//   To guarantee unmodified web/3DS/Wii/Wii U/Vita peers also never elect a DS as host, DS advertises a max-safe
//   joinedAt sentinel and `noHost: true`.
// - Strictly isolated: no Wiistero Client, Room, log handler, or Wi-Fi is initialized until entering online mode
//   and calling joinGame(). Leaving online mode calls shutdown() and frees all Wiistero allocations.
//
// To keep up, the DS asks the others for the "lite" feed and not to be used as a relay unless needed (lite_feed.hpp),
// and drops what it cannot use from older peers before it is parsed.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include "online_gate.hpp"
#include "lite_feed.hpp"
#include "wiistero/wiistero.hpp"

namespace Net {

using Json = wiistero::Json;

// DS is strictly join-only: never host.
enum class Mode : uint8_t { solo = 0, client };
enum class Backend : uint8_t { nostr = 0, mqtt };

inline constexpr int MAX_PLAYERS = 4;
// Safe inside JS IEEE-754 double (Number.MAX_SAFE_INTEGER is 9007199254740991) and int64_t.
// Unmodified web/3DS peers sort host-migration and room-authority candidates by joinedAt ascending,
// so any non-DS peer is always preferred over a DS.
inline constexpr int64_t NO_HOST_JOINED_AT = 9007199254740000LL;

struct LobbyPlayer {
    std::string peerId;
    std::string uid;
    std::string name;
    std::string paletteId;
    bool ready = false;
    bool isHost = false;
    bool noHost = false;
    int64_t joinedAt = 0;
    Lite::Caps caps;
};

// No skin choice on DS: the local player is sent as this skin, and everyone is drawn with its art
inline constexpr const char* DS_PALETTE_ID = "indigo";

// Persistent multiplayer settings (fat:/wiistero/net.cfg)
struct Settings {
    std::string name = "DS";
    Backend backend = Backend::nostr;
    std::string nostrRelays; // optional space/comma-separated wss:// overrides
    std::string mqttBrokers;
    bool verboseLog = false;
};

class Session {
public:
    Mode mode = Mode::solo;
    Backend backend = Backend::nostr;
    std::string inviteCode;
    std::string localPeerId = "local";
    std::string localUid;
    std::string localName = "DS";
    int64_t localJoinedAt = NO_HOST_JOINED_AT;
    std::vector<LobbyPlayer> players;
    std::string connectionError;
    bool runActive = false;

    // ---- life cycle ----
    Settings& settings() { return settings_; }
    void loadSettings();
    void saveSettings();
    bool ensureStarted();
    const std::string& lastError() const { return lastError_; }
    void joinGame(const std::string& code);
    void switchBackend(Backend b);
    void disconnect(); // leaves room, returns to solo
    void shutdown();   // tears down room AND destroys Wiistero client completely
    void update();     // call once per frame while online
    bool inRoom() const { return room_ != nullptr; }
    bool started() const { return started_; }

    // ---- roster ----
    LobbyPlayer* findPlayer(const std::string& peerId);
    LobbyPlayer* self() { return findPlayer(localPeerId); }
    bool isHost() const { return false; } // DS can NEVER be host
    bool hasDirectPeers() const;
    bool isDirectPeer(const std::string& id) const { return directPeers_.count(id) != 0; }
    int relayCount() const { return relaysUp_; }
    static bool validInviteCode(const std::string& code);

    // ---- sending (all no-ops outside a room) ----
    void broadcastLobbySelf(bool ready);
    void broadcastPlayerState(const Json& state);
    void broadcastRoomSync(const Json& sync);
    void broadcastAttack(const Json& ev);
    void broadcastInteract(const Json& ev);
    void broadcastChat(const std::string& text);

    // ---- low-bandwidth mode ----
    void requestFullSync();          // ask the host to send the whole floor again (entering the game scene)
    void setView(int gx, int gy) { viewGx_ = gx; viewGy_ = gy; } // room on screen: other rooms' updates are dropped

    // ---- events ----
    std::function<void()> onLobbyUpdate;
    std::function<void(uint32_t seed, int levelIndex, const Json* restorePlayer)> onGameStart;
    std::function<void(const Json& state, const std::string& fromPeer)> onRemotePlayerState;
    std::function<void(const Json& sync)> onWorldSync;
    std::function<void(const Json& sync, const std::string& fromPeer)> onRoomSync;
    std::function<void(const Json& ev, const std::string& fromPeer)> onRemoteAttack;
    std::function<void(const Json& ev, const std::string& fromPeer)> onRemoteInteract;
    std::function<void(const std::string& peerId, const LobbyPlayer& info)> onPeerJoined;
    std::function<void(const std::string& peerId, const LobbyPlayer* leaving)> onPeerLeft;
    // newHostPeerId is empty if the host left and NO non-DS peer remains to take over.
    std::function<void(const std::string& newHostPeerId)> onHostMigrated;
    std::function<void()> onPlayAgain;
    std::function<void(const std::string& sender, const std::string& text)> onChatMessage;
    std::function<void(const std::string& message)> onConnectionError;

    // ---- diagnostics ----
    void log(const char* fmt, ...) __attribute__((format(printf, 2, 3)));
    const std::vector<std::string>& logLines() const { return logLines_; }
    static uint32_t freeHeapKb();

private:
    enum Channel { CH_LOBBY, CH_START, CH_PSTATE, CH_WSYNC, CH_RSYNC, CH_ATTACK, CH_INTERACT, CH_PLAYAGAIN, CH_CHAT, CH_PEER_LEFT, CH_COUNT };
    static const char* channelName(int ch);

    Settings settings_;
    bool started_ = false;
    bool startFailed_ = false;
    std::string lastError_;
    std::unique_ptr<wiistero::Client> client_;
    std::shared_ptr<wiistero::Room> room_;
    wiistero::Action act_[CH_COUNT];
    wiistero::Action relayAct_;
    std::vector<wiistero::Unsubscribe> unsubs_;
    std::set<std::string> directPeers_;
    std::map<std::string, int64_t> lastSeen_;
    std::set<std::string> seenRelay_;
    std::vector<std::string> seenRelayOrder_;
    int relaySeq_ = 0;
    int relaysUp_ = 0;
    int64_t nextHeartbeatMs_ = 0;
    std::vector<std::string> logLines_;

    Lite::Sender lite_;   // paces what other lite peers (another DS) get from us
    // Peers (and final destinations, when relayed) with a state message still in Wiistero's send queue, one bit per channel
    std::shared_ptr<std::map<std::string, uint16_t>> queued_ = std::make_shared<std::map<std::string, uint16_t>>();
    size_t receivedBytes_ = 0; // accepted since the last update(), so roughly what is waiting to be handled
    static bool isState(int ch) { return ch == CH_PSTATE || ch == CH_RSYNC || ch == CH_ATTACK; }
    void sendState(int ch, wiistero::Action& action, const Json& data, const std::vector<std::string>& peers,
                   const std::string& dest = "");
    int64_t syncEpoch_ = 0;
    int viewGx_ = -1, viewGy_ = -1, viewLevel_ = -1;
    int64_t wsyncTakenAt_ = 0, rsyncTakenAt_ = 0;
    std::map<std::string, int64_t> pstateTakenAt_;
    std::map<std::string, int64_t> attackTakenAt_;
    std::map<std::string, int64_t> minLag_; // per peer: our clock minus theirs, for the freshest message so far
    bool stale(const std::string& peer, std::string_view head);
    bool wantPayload(int ch, const std::string& peer, const uint8_t* data, size_t len);
    Lite::Caps localCaps() const;
    std::map<std::string, Lite::Caps> peerCaps() const;
    void announceLinks();
    void sendFeed(int ch, const Json& data);

    wiistero::WiisteroConfig makeConfig(Backend b) const;
    void connectRoomAnyBackend(const std::string& code);
    void connectRoom(const std::string& code);
    void setupRoom();
    int64_t nowMs() const;
    int64_t epochMs() const;
    Json lobbyJson(const LobbyPlayer& p) const;
    static LobbyPlayer lobbyFrom(const Json& j, const std::string& peerId);
    void sendChannel(int ch, const Json& data, const std::string& target, bool alwaysRelayBroadcast);
    void sendRelay(int ch, const Json& data, const std::string& to, const std::string& from, const std::string& excludePeer,
                   bool directCopy = false);
    void sendRelayPeerLeft(const std::string& leftId, const std::string& excludePeer);
    bool markSeenRelay(const std::string& id);
    void dispatch(int ch, const Json& data, const std::string& fromPeer);
    void handleLobby(const Json& info, const std::string& fromPeer);
    void handleRelay(const Json& env, const std::string& ctxPeer);
    void handlePeerJoin(const std::string& peerId);
    void handlePeerLeaveRoom(const std::string& peerId);
    void handlePeerLeave(const std::string& peerId);
    void syncRosterFromHost(const Json& lobbyPlayers);
    void heartbeat();
    void clearCallbacks();
    void teardownRoom();
    std::vector<std::string> relayUrls(Backend b) const;
    void reportError(const std::string& msg);
};

extern Session g_net;

} // namespace Net
