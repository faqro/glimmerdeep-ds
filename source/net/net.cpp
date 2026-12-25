#include "net.hpp"
#include "turn_credentials.hpp"
#if __has_include("turn_config.hpp")
#include "turn_config.hpp"
#endif
#include "../core/save.hpp"
#include <nds.h>
#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <malloc.h>
#include <sys/stat.h>

extern "C" uint64_t wiistero_nds_now_ms(void);

namespace Net {

bool g_onlineActive = false;
Session g_net;

void updateIfOnline() {
    if (g_onlineActive) g_net.update();
}

void shutdownIfActive() {
    if (g_onlineActive || g_net.started()) {
        g_net.shutdown();
    }
    g_onlineActive = false;
}

namespace {

constexpr const char* APP_ID = "glimmerdeep-roguelike-v3"; // MultiplayerSystem.ts APP_ID
constexpr int64_t HEARTBEAT_INTERVAL_MS = 4000;
constexpr int64_t PEER_STALE_TIMEOUT_MS = 16000;
constexpr size_t MAX_SEEN_RELAY = 128;
constexpr size_t MAX_LOG_LINES = 16;

constexpr const char* DIR_PATH = "fat:/wiistero";
constexpr const char* CFG_PATH = "fat:/wiistero/net.cfg";
constexpr const char* CA_PATH = "fat:/wiistero/cacert.pem";

// Two relays per backend, chosen from MultiplayerSystem.ts NOSTR_RELAY_URLS / MQTT_RELAY_URLS for cross-compat
// while keeping TLS handshake & RAM overhead minimal on the DS (matches wiistero-homebrew/examples/arena).
const char* const DEFAULT_NOSTR[] = {
    "wss://nos.lol",
    "wss://relay.primal.net",
};
const char* const DEFAULT_MQTT[] = {
    "wss://broker.emqx.io:8084/mqtt",
    "wss://test.mosquitto.org:8081/mqtt",
};

const char* const PALETTES[] = { "lavender", "cyan", "rose", "mint", "amber", "indigo", "coral", "ghost" };
const uint32_t CLOAKS[] = { 0x9d7ce8, 0x4cc9f0, 0xf472b6, 0x34d399, 0xfbbf24, 0x6366f1, 0xfb7185, 0xcbd5e1 };

std::string cleanName(const std::string& raw) {
    char out[16];
    sanitizeUsername(raw.c_str(), out, sizeof(out), "DS");
    out[12] = '\0';
    return std::string(out);
}

std::string readFile(const char* path) {
    std::string out;
    if (FILE* f = std::fopen(path, "rb")) {
        char buf[2048];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
        std::fclose(f);
    }
    return out;
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == ',')) i++;
        size_t j = i;
        while (j < s.size() && s[j] != ' ' && s[j] != ',') j++;
        if (j > i) out.push_back(s.substr(i, j - i));
        i = j;
    }
    return out;
}

std::string pickRandomPalette(const std::vector<std::string>& used) {
    std::vector<const char*> freeP;
    for (const char* p : PALETTES) {
        if (std::find(used.begin(), used.end(), p) == used.end()) freeP.push_back(p);
    }
    if (freeP.empty()) return PALETTES[std::rand() % 8];
    return freeP[std::rand() % freeP.size()];
}

} // namespace

int paletteCount() { return 8; }
const char* paletteId(int i) { return PALETTES[((i % 8) + 8) % 8]; }
int paletteIndex(const std::string& id) {
    for (int i = 0; i < 8; i++) {
        if (id == PALETTES[i]) return i;
    }
    return 0;
}
uint32_t paletteTint(const std::string& id) {
    for (int i = 0; i < 8; i++) {
        if (id != PALETTES[i]) continue;
        const uint32_t c = CLOAKS[i];
        const uint32_t r = (((c >> 16) & 255) + 255) / 2;
        const uint32_t g = (((c >> 8) & 255) + 255) / 2;
        const uint32_t b = ((c & 255) + 255) / 2;
        return (r << 16) | (g << 8) | b;
    }
    return 0xFFFFFF;
}

uint32_t Session::freeHeapKb() {
    const struct mallinfo mi = mallinfo();
    const uint32_t total = (uint32_t)(getHeapLimit() - getHeapStart());
    const uint32_t used = (uint32_t)mi.uordblks;
    return used < total ? (total - used) / 1024u : 0u;
}

const char* Session::channelName(int ch) {
    static const char* const names[CH_COUNT] = { "lobby", "start", "pstate", "wsync", "rsync", "attack", "interact", "playagain", "chat", "peer_left" };
    return names[ch];
}

int64_t Session::nowMs() const { return (int64_t)wiistero_nds_now_ms(); }
int64_t Session::epochMs() const { return wiistero::unixTime() * 1000; }

void Session::log(const char* fmt, ...) {
    char buf[128];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    nocashMessage(buf);
    logLines_.emplace_back(buf);
    if (logLines_.size() > MAX_LOG_LINES) logLines_.erase(logLines_.begin());
}

void Session::loadSettings() {
    mkdir(DIR_PATH, 0777);
    std::string text = readFile(CFG_PATH);
    size_t pos = 0;
    while (pos < text.size()) {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "name") settings_.name = cleanName(v);
        else if (k == "palette") settings_.paletteId = v;
        else if (k == "backend") settings_.backend = v == "mqtt" ? Backend::mqtt : Backend::nostr;
        else if (k == "nostr_relays") settings_.nostrRelays = v;
        else if (k == "mqtt_brokers") settings_.mqttBrokers = v;
        else if (k == "verbose_log") settings_.verboseLog = v == "1";
    }
    bool okPal = false;
    for (const char* p : PALETTES) okPal = okPal || settings_.paletteId == p;
    if (!okPal) settings_.paletteId = "lavender";
    backend = settings_.backend;
}

void Session::saveSettings() {
    mkdir(DIR_PATH, 0777);
    if (FILE* f = std::fopen(CFG_PATH, "wb")) {
        std::fprintf(f, "name=%s\npalette=%s\nbackend=%s\nnostr_relays=%s\nmqtt_brokers=%s\nverbose_log=%d\n",
                     settings_.name.c_str(),
                     settings_.paletteId.c_str(),
                     settings_.backend == Backend::mqtt ? "mqtt" : "nostr",
                     settings_.nostrRelays.c_str(),
                     settings_.mqttBrokers.c_str(),
                     settings_.verboseLog ? 1 : 0);
        std::fclose(f);
    }
}

std::vector<std::string> Session::relayUrls(Backend b) const {
    std::vector<std::string> urls = splitWords(b == Backend::mqtt ? settings_.mqttBrokers : settings_.nostrRelays);
    if (!urls.empty()) return urls;
    if (b == Backend::mqtt) return std::vector<std::string>(std::begin(DEFAULT_MQTT), std::end(DEFAULT_MQTT));
    return std::vector<std::string>(std::begin(DEFAULT_NOSTR), std::end(DEFAULT_NOSTR));
}

bool Session::validInviteCode(const std::string& code) {
    if (code.size() != 4) return false;
    for (char c : code) {
        if (!std::strchr("ABCDEFGHJKLMNPQRSTUVWXYZ23456789", c)) return false;
    }
    return true;
}

wiistero::WiisteroConfig Session::makeConfig(Backend b) const {
    wiistero::WiisteroConfig cfg;
    cfg.appId = APP_ID;
    cfg.strategy = b == Backend::mqtt ? wiistero::SignalingStrategy::MQTT : wiistero::SignalingStrategy::Nostr;
    cfg.trickleIce = false; // MultiplayerSystem.ts baseConfig
    cfg.relay.urls = relayUrls(b);
    cfg.relay.redundancy = std::min<size_t>(2, cfg.relay.urls.size());
    cfg.persistentIdentity = false;
    cfg.tls.caBundlePem = readFile(CA_PATH);
    cfg.tls.verifyPeer = !cfg.tls.caBundlePem.empty(); // matches wiistero-homebrew/examples/arena
    cfg.ice.verboseLogging = settings_.verboseLog;
    // DS 4 MiB RAM budget (see wiistero-homebrew/examples/arena/arena_net.hpp)
    cfg.limits.maxPeers = MAX_PLAYERS - 1;
    cfg.limits.maxPendingConnections = 1;
    cfg.limits.maxQueuedMessages = 96;
    cfg.limits.maxMessageBytes = 128 * 1024;
    cfg.limits.maxReceiveBytes = 256 * 1024;
    cfg.limits.maxBufferedBytesPerPeer = 32 * 1024;
    return cfg;
}

bool Session::ensureStarted() {
    if (started_) return true;
    if (startFailed_) return false;

    const uint32_t seed = (uint32_t)std::time(nullptr) ^ (uint32_t)(wiistero_nds_now_ms() * 2654435761u);
    wiistero::addEntropy(reinterpret_cast<const uint8_t*>(&seed), sizeof(seed));

    wiistero::setLogLevel(settings_.verboseLog ? wiistero::LogLevel::Debug : wiistero::LogLevel::Warn);
    wiistero::setLogHandler([this](wiistero::LogLevel lv, const std::string& msg) {
        static const char* const tags[] = { "D", "I", "W", "E", "-" };
        log("[w%s] %s", tags[(int)lv], msg.c_str());
    });

    wiistero::WiisteroConfig cfg = makeConfig(backend);
#ifdef GD_TURN_CREDENTIALS_URL
    {
        std::string turnError;
        if (!turnIceServers(cfg, GD_TURN_CREDENTIALS_URL, cfg.ice.additionalServers, turnError)) {
            log("TURN unavailable (%s), STUN only", turnError.c_str());
        }
    }
#endif
    client_ = std::make_unique<wiistero::Client>(cfg);
    if (!client_->initialize()) {
        lastError_ = client_->lastError();
        if (lastError_.empty()) lastError_ = "network init failed";
        log("init failed: %s", lastError_.c_str());
        client_.reset();
        wiistero::setLogHandler(nullptr);
        startFailed_ = true;
        return false;
    }
    localUid = client_->userId();
    started_ = true;
    g_onlineActive = true;
    log("wiistero ready, free heap %lu KB", (unsigned long)freeHeapKb());
    return true;
}

void Session::clearCallbacks() {
    onLobbyUpdate = nullptr;
    onGameStart = nullptr;
    onRemotePlayerState = nullptr;
    onWorldSync = nullptr;
    onRoomSync = nullptr;
    onRemoteAttack = nullptr;
    onRemoteInteract = nullptr;
    onPeerJoined = nullptr;
    onPeerLeft = nullptr;
    onHostMigrated = nullptr;
    onPlayAgain = nullptr;
    onChatMessage = nullptr;
    onConnectionError = nullptr;
}

void Session::teardownRoom() {
    for (auto& u : unsubs_) {
        if (u) u();
    }
    unsubs_.clear();
    if (room_) {
        room_->leave();
        room_.reset();
    }
    for (auto& a : act_) a = wiistero::Action();
    relayAct_ = wiistero::Action();
    directPeers_.clear();
    lastSeen_.clear();
    seenRelay_.clear();
    seenRelayOrder_.clear();
    relaysUp_ = 0;
}

void Session::disconnect() {
    teardownRoom();
    players.clear();
    mode = Mode::solo;
    localPeerId = "local";
    inviteCode.clear();
    connectionError.clear();
    clearCallbacks();
}

void Session::shutdown() {
    disconnect();
    if (client_) {
        client_->shutdown();
        client_.reset();
        wiistero::setLogHandler(nullptr);
    }
    started_ = false;
    startFailed_ = false;
    runActive = false;
    logLines_.clear();
    g_onlineActive = false;
}

void Session::joinGame(const std::string& code) {
    disconnect();
    g_onlineActive = true;
    localName = cleanName(settings_.name);
    localPaletteId = settings_.paletteId;
    backend = settings_.backend;
    mode = Mode::client;
    inviteCode = code;
    for (auto& c : inviteCode) c = (char)std::toupper((unsigned char)c);
    connectRoomAnyBackend(inviteCode);
}

void Session::connectRoomAnyBackend(const std::string& code) {
    startFailed_ = false;
    connectRoom(code);
    if (room_ || connectionError.empty()) return;
    const std::string firstError = connectionError;
    const Backend first = backend;
    log("%s unavailable (%s), trying other", first == Backend::mqtt ? "mqtt" : "nostr", firstError.c_str());
    backend = first == Backend::mqtt ? Backend::nostr : Backend::mqtt;
    connectRoom(code);
    if (room_ || connectionError.empty()) return;
    backend = first;
    connectionError = firstError;
}

void Session::switchBackend(Backend b) {
    if (mode == Mode::solo || inviteCode.empty()) return;
    auto lobby = onLobbyUpdate;
    auto start = onGameStart;
    auto hostMig = onHostMigrated;
    auto err = onConnectionError;
    const std::string code = inviteCode;
    teardownRoom();
    players.clear();
    backend = b;
    mode = Mode::client;
    inviteCode = code;
    onLobbyUpdate = lobby;
    onGameStart = start;
    onHostMigrated = hostMig;
    onConnectionError = err;
    connectRoom(code);
    if (onLobbyUpdate) onLobbyUpdate();
}

void Session::reportError(const std::string& msg) {
    connectionError = msg;
    log("error: %s", msg.c_str());
    if (onConnectionError) onConnectionError(msg);
    if (onLobbyUpdate) onLobbyUpdate();
}

Json Session::lobbyJson(const LobbyPlayer& p) const {
    Json j = Json::object();
    j.set("peerId", p.peerId);
    j.set("uid", p.uid);
    j.set("name", p.name);
    j.set("paletteId", p.paletteId);
    j.set("ready", p.ready);
    j.set("isHost", false); // DS can never be host
    j.set("noHost", true);  // DS-aware peers skip this peer in host migration
    j.set("joinedAt", NO_HOST_JOINED_AT);
    return j;
}

LobbyPlayer Session::lobbyFrom(const Json& j, const std::string& peerId) {
    LobbyPlayer p;
    p.peerId = peerId;
    p.uid = j.get("uid").asString("");
    p.name = j.get("name").asString("Player").substr(0, 24);
    p.paletteId = j.get("paletteId").asString("lavender");
    p.ready = j.get("ready").asBool(false);
    p.noHost = j.get("noHost").asBool(false);
    p.joinedAt = j.has("joinedAt") ? j.get("joinedAt").asInt(0) : 0;
    p.isHost = !p.noHost && j.get("isHost").asBool(false);
    return p;
}

LobbyPlayer* Session::findPlayer(const std::string& peerId) {
    for (auto& p : players) {
        if (p.peerId == peerId) return &p;
    }
    return nullptr;
}

bool Session::hasDirectPeers() const {
    if (!directPeers_.empty()) return true;
    return room_ && !room_->getPeers().empty();
}

void Session::connectRoom(const std::string& code) {
    connectionError.clear();
    localJoinedAt = NO_HOST_JOINED_AT;
    if (!ensureStarted()) {
        reportError("Net init failed: " + lastError_);
        return;
    }
    client_->setStrategy(backend == Backend::mqtt ? wiistero::SignalingStrategy::MQTT : wiistero::SignalingStrategy::Nostr, relayUrls(backend));
    room_ = client_->joinRoom("gd-" + code);
    if (!room_) {
        reportError("Could not join room " + code);
        return;
    }
    localPeerId = room_->getPeerId();
    LobbyPlayer me;
    me.peerId = localPeerId;
    me.uid = localUid;
    me.name = localName;
    me.paletteId = localPaletteId;
    me.ready = false;
    me.isHost = false;
    me.noHost = true;
    me.joinedAt = NO_HOST_JOINED_AT;
    players.push_back(me);
    log("joined gd-%s (%s), free %lu KB", code.c_str(), backend == Backend::mqtt ? "mqtt" : "nostr", (unsigned long)freeHeapKb());
    setupRoom();
    sendChannel(CH_LOBBY, lobbyJson(me), "", true);
    nextHeartbeatMs_ = nowMs() + HEARTBEAT_INTERVAL_MS;
}

void Session::setupRoom() {
    for (int ch = 0; ch < CH_COUNT; ch++) {
        if (ch == CH_PEER_LEFT) continue;
        act_[ch] = room_->makeAction(channelName(ch));
        act_[ch].onMessage([this, ch](const wiistero::Payload& p, const wiistero::PeerContext& ctx) {
            Json j;
            if (p.isJson()) j = p.json;
            else if (p.isText()) wiistero::Json::parse(p.text, j);
            dispatch(ch, j, ctx.peerId);
        });
    }
    relayAct_ = room_->makeAction("relay");
    relayAct_.onMessage([this](const wiistero::Payload& p, const wiistero::PeerContext& ctx) {
        if (p.isJson()) handleRelay(p.json, ctx.peerId);
    });
    unsubs_.push_back(room_->onPeerJoin([this](const wiistero::PeerEvent& e) { handlePeerJoin(e.peerId); }));
    unsubs_.push_back(room_->onPeerLeave([this](const wiistero::PeerEvent& e) { handlePeerLeaveRoom(e.peerId); }));
    unsubs_.push_back(room_->onError([this](const wiistero::ErrorInfo& e) {
        log("room err %s: %s", e.code.c_str(), e.message.c_str());
        if (e.code == "relay-failed") reportError("Relay error - check Wi-Fi");
        else if (e.code == "peer-connect-failed") reportError("Peer connect failed");
    }));
    unsubs_.push_back(room_->onRelayState([this](const wiistero::RelayStateEvent& e) {
        if (e.state == wiistero::RelayState::Connected) relaysUp_++;
        else if (e.state == wiistero::RelayState::Disconnected || e.state == wiistero::RelayState::Failed) relaysUp_ = std::max(0, relaysUp_ - 1);
        if (onLobbyUpdate) onLobbyUpdate();
    }));
}

void Session::update() {
    if (!client_) return;
    client_->update();

    if (room_ && mode != Mode::solo && nowMs() >= nextHeartbeatMs_) {
        nextHeartbeatMs_ = nowMs() + HEARTBEAT_INTERVAL_MS;
        heartbeat();
    }
}

// ---------------------------------------------------------------- sending

bool Session::markSeenRelay(const std::string& id) {
    if (seenRelay_.count(id)) return false;
    seenRelay_.insert(id);
    seenRelayOrder_.push_back(id);
    if (seenRelayOrder_.size() > MAX_SEEN_RELAY) {
        seenRelay_.erase(seenRelayOrder_.front());
        seenRelayOrder_.erase(seenRelayOrder_.begin());
    }
    return true;
}

void Session::sendRelay(int ch, const Json& data, const std::string& to, const std::string& from, const std::string& excludePeer) {
    if (!relayAct_.valid() || directPeers_.empty()) return;
    char idbuf[80];
    std::snprintf(idbuf, sizeof(idbuf), "%s_%d_%lld", from.c_str(), ++relaySeq_, (long long)epochMs());
    const std::string id = idbuf;
    markSeenRelay(id);
    Json env = Json::object();
    env.set("id", id);
    env.set("from", from);
    env.set("to", to);
    env.set("ttl", 3);
    env.set("ch", channelName(ch));
    env.set("data", data);
    if (to != "*" && directPeers_.count(to)) {
        relayAct_.sendTo(to, env);
        return;
    }
    for (const auto& dp : directPeers_) {
        if (dp != excludePeer) relayAct_.sendTo(dp, env);
    }
}

void Session::sendRelayPeerLeft(const std::string& leftId, const std::string& excludePeer) {
    sendRelay(CH_PEER_LEFT, Json(leftId), "*", localPeerId, excludePeer);
}

void Session::sendChannel(int ch, const Json& data, const std::string& target, bool alwaysRelayBroadcast) {
    if (!room_ || !act_[ch].valid()) return;
    if (!target.empty()) {
        if (directPeers_.count(target)) act_[ch].sendTo(target, data);
        else sendRelay(ch, data, target, localPeerId, "");
        return;
    }
    act_[ch].send(data);
    if (alwaysRelayBroadcast || players.size() > directPeers_.size() + 1) sendRelay(ch, data, "*", localPeerId, "");
}

void Session::broadcastLobbySelf(bool ready) {
    LobbyPlayer* me = self();
    if (!me) return;
    me->name = localName;
    me->paletteId = localPaletteId;
    me->ready = ready;
    me->isHost = false;
    me->noHost = true;
    me->joinedAt = NO_HOST_JOINED_AT;
    sendChannel(CH_LOBBY, lobbyJson(*me), "", true);
    if (onLobbyUpdate) onLobbyUpdate();
}

void Session::broadcastPlayerState(const Json& state) {
    if (mode != Mode::solo) sendChannel(CH_PSTATE, state, "", false);
}
void Session::broadcastRoomSync(const Json& sync) {
    if (mode != Mode::solo) sendChannel(CH_RSYNC, sync, "", false);
}
void Session::broadcastAttack(const Json& ev) {
    if (mode != Mode::solo) sendChannel(CH_ATTACK, ev, "", false);
}
void Session::broadcastInteract(const Json& ev) {
    if (mode != Mode::solo) sendChannel(CH_INTERACT, ev, "", false);
}
void Session::broadcastChat(const std::string& text) {
    if (mode == Mode::solo || text.empty()) return;
    Json j = Json::object();
    j.set("sender", localName);
    j.set("text", text.substr(0, 48));
    j.set("ts", epochMs());
    sendChannel(CH_CHAT, j, "", true);
}

// ---------------------------------------------------------------- receiving

void Session::dispatch(int ch, const Json& data, const std::string& from) {
    lastSeen_[from] = nowMs();
    switch (ch) {
        case CH_LOBBY: handleLobby(data, from); break;
        case CH_START:
            if (onGameStart) {
                const Json* restore = data.has("restorePlayer") ? &data.get("restorePlayer") : nullptr;
                onGameStart((uint32_t)data.get("seed").asInt(0), (int)data.get("levelIndex").asInt(0), restore);
            }
            break;
        case CH_PSTATE:
            if (onRemotePlayerState) onRemotePlayerState(data, from);
            break;
        case CH_WSYNC:
            if (data.has("lobbyPlayers")) syncRosterFromHost(data.get("lobbyPlayers"));
            if (onWorldSync) onWorldSync(data);
            break;
        case CH_RSYNC:
            if (onRoomSync) onRoomSync(data, from);
            break;
        case CH_ATTACK:
            if (onRemoteAttack) onRemoteAttack(data, from);
            break;
        case CH_INTERACT:
            if (onRemoteInteract) onRemoteInteract(data, from);
            break;
        case CH_PLAYAGAIN:
            for (auto& p : players) p.ready = p.isHost;
            if (onPlayAgain) onPlayAgain();
            break;
        case CH_CHAT:
            if (onChatMessage) onChatMessage(data.get("sender").asString("Player"), data.get("text").asString(""));
            break;
        case CH_PEER_LEFT: {
            const std::string leftId = data.asString("");
            if (!leftId.empty() && leftId != localPeerId && !directPeers_.count(leftId) && findPlayer(leftId)) handlePeerLeave(leftId);
            break;
        }
        default: break;
    }
}

void Session::handleLobby(const Json& info, const std::string& from) {
    lastSeen_[from] = nowMs();
    if (from == localPeerId) return;
    if ((int)players.size() >= MAX_PLAYERS && !findPlayer(from)) return;
    LobbyPlayer full = lobbyFrom(info, from);
    LobbyPlayer* existing = findPlayer(from);
    const bool isNew = existing == nullptr;
    if (existing) *existing = full;
    else players.push_back(full);

    // Non-host re-rolls skin on collision.
    LobbyPlayer* me = self();
    if (me && info.get("paletteId").asString("") == me->paletteId && (full.isHost || localPeerId > from)) {
        std::vector<std::string> used;
        for (auto& p : players) used.push_back(p.paletteId);
        localPaletteId = pickRandomPalette(used);
        me->paletteId = localPaletteId;
        sendChannel(CH_LOBBY, lobbyJson(*me), "", true);
    }

    if (isNew) {
        if (onPeerJoined) onPeerJoined(from, full);
        if (directPeers_.count(from) && directPeers_.size() > 1) sendRelay(CH_LOBBY, lobbyJson(full), "*", from, from);
    }
    if (onLobbyUpdate) onLobbyUpdate();
}

void Session::handleRelay(const Json& env, const std::string& ctxPeer) {
    lastSeen_[ctxPeer] = nowMs();
    const std::string id = env.get("id").asString("");
    if (id.empty() || !markSeenRelay(id)) return;
    const std::string from = env.get("from").asString(""), to = env.get("to").asString("");
    if (from == localPeerId) return;
    const std::string chName = env.get("ch").asString("");
    const int ttl = (int)env.get("ttl").asInt(0);

    if (to == localPeerId || to == "*") {
        for (int ch = 0; ch < CH_COUNT; ch++) {
            if (chName == channelName(ch)) {
                dispatch(ch, env.get("data"), from);
                break;
            }
        }
    }

    if (to != localPeerId && ttl > 1 && relayAct_.valid()) {
        Json next = env;
        next.set("ttl", ttl - 1);
        if (to != "*" && directPeers_.count(to)) {
            relayAct_.sendTo(to, next);
        } else {
            for (const auto& dp : directPeers_) {
                if (dp != ctxPeer && dp != from) relayAct_.sendTo(dp, next);
            }
        }
    }
}

void Session::handlePeerJoin(const std::string& peerId) {
    directPeers_.insert(peerId);
    lastSeen_[peerId] = nowMs();
    connectionError.clear();
    log("peer joined %.8s", peerId.c_str());
    if (LobbyPlayer* me = self()) sendChannel(CH_LOBBY, lobbyJson(*me), peerId, false);
    for (const auto& p : players) {
        if (p.peerId != localPeerId && p.peerId != peerId) sendRelay(CH_LOBBY, lobbyJson(p), peerId, p.peerId, "");
    }
    if (onLobbyUpdate) onLobbyUpdate();
}

void Session::handlePeerLeaveRoom(const std::string& peerId) {
    log("peer left %.8s", peerId.c_str());
    directPeers_.erase(peerId);
    if (!directPeers_.empty()) sendRelayPeerLeft(peerId, peerId);
    handlePeerLeave(peerId);
}

void Session::syncRosterFromHost(const Json& lobbyPlayers) {
    const int64_t now = nowMs();
    std::set<std::string> hostRoster;
    for (const Json& lp : lobbyPlayers.items()) {
        const std::string pid = lp.get("peerId").asString("");
        if (pid.empty()) continue;
        hostRoster.insert(pid);
        if (pid == localPeerId) continue;
        lastSeen_[pid] = now;
        if (LobbyPlayer* ex = findPlayer(pid)) {
            LobbyPlayer f = lobbyFrom(lp, pid);
            ex->isHost = f.isHost;
            ex->noHost = f.noHost;
            ex->name = f.name;
            ex->paletteId = f.paletteId;
            ex->ready = f.ready;
        } else if ((int)players.size() < MAX_PLAYERS) {
            players.push_back(lobbyFrom(lp, pid));
        }
    }
    std::vector<std::string> gone;
    for (const auto& p : players) {
        if (p.peerId != localPeerId && !hostRoster.count(p.peerId) && !directPeers_.count(p.peerId)) gone.push_back(p.peerId);
    }
    for (const auto& g : gone) handlePeerLeave(g);
}

void Session::handlePeerLeave(const std::string& peerId) {
    LobbyPlayer leavingCopy;
    bool had = false;
    if (LobbyPlayer* p = findPlayer(peerId)) {
        leavingCopy = *p;
        had = true;
    }
    players.erase(std::remove_if(players.begin(), players.end(), [&](const LobbyPlayer& p) { return p.peerId == peerId; }), players.end());
    lastSeen_.erase(peerId);
    directPeers_.erase(peerId);
    if (onPeerLeft) onPeerLeft(peerId, had ? &leavingCopy : nullptr);

    if (had && leavingCopy.isHost) {
        // DS can NEVER become host. Only consider other non-DS peers.
        std::vector<LobbyPlayer*> cand;
        for (auto& p : players) {
            if (p.peerId == localPeerId || p.noHost) continue;
            cand.push_back(&p);
        }
        if (cand.empty()) {
            connectionError = "Host left - session ended";
            log("host left, no eligible host remains");
            if (onHostMigrated) onHostMigrated("");
        } else {
            std::sort(cand.begin(), cand.end(), [](const LobbyPlayer* a, const LobbyPlayer* b) {
                if (a->joinedAt != b->joinedAt) return a->joinedAt < b->joinedAt;
                return a->peerId < b->peerId;
            });
            LobbyPlayer* newHost = cand.front();
            for (auto& p : players) p.isHost = (&p == newHost);
            newHost->ready = true;
            log("host migrated to %.8s", newHost->peerId.c_str());
            if (onHostMigrated) onHostMigrated(newHost->peerId);
        }
    }
    if (onLobbyUpdate) onLobbyUpdate();
}

void Session::heartbeat() {
    if (!room_) return;
    const int64_t now = nowMs();
    for (const auto& peerId : room_->getPeers()) {
        directPeers_.insert(peerId);
        if (!findPlayer(peerId)) {
            if (LobbyPlayer* me = self()) sendChannel(CH_LOBBY, lobbyJson(*me), peerId, false);
        }
        room_->ping(peerId, [this, peerId](const wiistero::Status& st, uint32_t) {
            if (st.ok) lastSeen_[peerId] = nowMs();
        }, 2500);
    }
    std::vector<std::string> stale;
    for (const auto& peerId : directPeers_) {
        if (peerId == localPeerId) continue;
        auto it = lastSeen_.find(peerId);
        const int64_t last = it == lastSeen_.end() ? now : it->second;
        if (now - last > PEER_STALE_TIMEOUT_MS && findPlayer(peerId)) stale.push_back(peerId);
    }
    for (const auto& s : stale) {
        log("peer %.8s stale", s.c_str());
        directPeers_.erase(s);
        handlePeerLeave(s);
    }
}

} // namespace Net
