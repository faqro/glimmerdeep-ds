#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/audio.hpp"
#include "../core/input.hpp"
#include "../core/save.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../net/net.hpp"
#include "../net/text_input.hpp"
#include "../net/wifi_setup.hpp"
#include <nds.h>
#include <cstdio>
#include <cstring>
#include <string>

using Net::g_net;

// ---- DS Join-Only CO-OP Menu ----
// DS users cannot create online games and can never become host. Wiistero is only initialized
// when the user picks JOIN CO-OP; returning to the main menu shuts Wiistero down completely
// and restores full-quality audio.
namespace {

constexpr int ROW_JOIN = 0, ROW_NAME = 1, ROW_SKIN = 2, ROW_NET = 3, ROW_WIFI = 4, ROW_BACK = 5, ROW_COUNT = 6;
constexpr int BTN_TX = 3, BTN_W = 26, BTN_TY0 = 2, BTN_STEP = 3;
int s_focus = 0;
char s_status[48] = "";
bool s_settingsLoaded = false;
uint32_t s_animFrame = 0;

const char* const CODE_CHARS = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

void label(int row, char* out, size_t n) {
    auto& st = g_net.settings();
    switch (row) {
        case ROW_JOIN: std::snprintf(out, n, "JOIN CO-OP"); break;
        case ROW_NAME: std::snprintf(out, n, "NAME: %s", st.name.c_str()); break;
        case ROW_SKIN: std::snprintf(out, n, "SKIN: %s", st.paletteId.c_str()); break;
        case ROW_NET:  std::snprintf(out, n, "NET: %s", st.backend == Net::Backend::mqtt ? "MQTT" : "NOSTR"); break;
        case ROW_WIFI: std::snprintf(out, n, "WI-FI: %s", WifiSetup::statusText()); break;
        default:       std::snprintf(out, n, "BACK"); break;
    }
}

void redraw() {
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(false, 3, "CO-OP (JOIN ONLY)", Gfx::COL_PINK);
    Gfx::drawTextCentered(false, 6, "Join a game hosted on PC,", Gfx::COL_WHITE);
    Gfx::drawTextCentered(false, 8, "3DS, Wii, Wii U, or Vita.", Gfx::COL_WHITE);
    Gfx::drawTextCentered(false, 11, "Enter the host's 4-letter", Gfx::COL_GRAY);
    Gfx::drawTextCentered(false, 13, "invite code under JOIN CO-OP.", Gfx::COL_GRAY);
    Gfx::drawTextCentered(false, 16, "Online uses low-quality audio", Gfx::COL_GRAY);
    Gfx::drawTextCentered(false, 17, "to free RAM for Wi-Fi/WebRTC.", Gfx::COL_GRAY);
    char heapLine[36];
    std::snprintf(heapLine, sizeof(heapLine), "Free RAM: %lu KB", (unsigned long)Net::Session::freeHeapKb());
    Gfx::drawTextCentered(false, 20, heapLine, Gfx::COL_SKY);
    if (s_status[0]) Gfx::drawTextCentered(false, 22, s_status, Gfx::COL_ROSE);
    for (int i = 0; i < ROW_COUNT; i++) {
        char buf[40];
        label(i, buf, sizeof(buf));
        SceneUi::drawButton(BTN_TX, BTN_TY0 + i * BTN_STEP, BTN_W, buf, i == s_focus);
    }
}

void goBack() {
    g_net.shutdown();
    g_audio.setOnlineMode(false);
    g_scenes.start(SceneId::menu);
}

void doJoin() {
    s_status[0] = '\0';
    if (!WifiSetup::ensureConnected(false)) {
        std::snprintf(s_status, sizeof(s_status), "Wi-Fi not connected");
        redraw();
        return;
    }
    char code[8] = {};
    if (!NetUi::textInput("Invite Code (4 chars)", "", 4, code, sizeof(code), CODE_CHARS) ||
        !Net::Session::validInviteCode(code)) {
        std::snprintf(s_status, sizeof(s_status), "Enter a valid 4-char code");
        redraw();
        return;
    }
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(true, 10, "Connecting to room...", Gfx::COL_YELLOW);
    Gfx::drawTextCentered(true, 12, "Please wait (DS TLS is slow)", Gfx::COL_GRAY);
    Gfx::presentFrame();

    g_audio.suspendMusic();
    g_net.joinGame(code);
    g_audio.resumeMusic();
    if (!g_net.connectionError.empty()) {
        std::snprintf(s_status, sizeof(s_status), "%.30s", g_net.connectionError.c_str());
        g_net.disconnect();
        redraw();
        return;
    }
    g_scenes.start(SceneId::lobby);
}

void activate(int row) {
    auto& st = g_net.settings();
    switch (row) {
        case ROW_JOIN:
            doJoin();
            break;
        case ROW_NAME: {
            char buf[16];
            if (NetUi::textInput("Your Name", st.name.c_str(), 12, buf, sizeof(buf))) {
                char clean[16];
                sanitizeUsername(buf, clean, sizeof(clean), "DS");
                clean[12] = '\0';
                st.name = clean;
                g_net.saveSettings();
            }
            redraw();
            break;
        }
        case ROW_SKIN:
            st.paletteId = Net::paletteId(Net::paletteIndex(st.paletteId) + 1);
            g_net.saveSettings();
            redraw();
            break;
        case ROW_NET:
            st.backend = st.backend == Net::Backend::mqtt ? Net::Backend::nostr : Net::Backend::mqtt;
            g_net.saveSettings();
            redraw();
            break;
        case ROW_WIFI:
            g_net.shutdown(); // a client created on the old network must not survive a network change
            WifiSetup::ensureConnected(true);
            redraw();
            break;
        default:
            goBack();
            break;
    }
}

} // namespace

void coopSceneEnter() {
    g_net.disconnect();
    // Swap to the low-quality ("_lo") audio banks to leave RAM and CPU for the connection.
    g_audio.setOnlineMode(true);
    if (!s_settingsLoaded) {
        g_net.loadSettings();
        s_settingsLoaded = true;
    }
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    s_focus = 0;
    s_status[0] = '\0';
    Gfx::g_renderer.clearRoomMap();
    redraw();
}

void coopSceneUpdate() {
    s_animFrame++;
    if (g_input.down & KEY_UP) {
        s_focus = (s_focus + ROW_COUNT - 1) % ROW_COUNT;
        redraw();
    } else if (g_input.down & KEY_DOWN) {
        s_focus = (s_focus + 1) % ROW_COUNT;
        redraw();
    } else if (g_input.down & (KEY_LEFT | KEY_RIGHT)) {
        auto& st = g_net.settings();
        if (s_focus == ROW_SKIN) {
            st.paletteId = Net::paletteId(Net::paletteIndex(st.paletteId) + ((g_input.down & KEY_LEFT) ? -1 : 1));
            g_net.saveSettings();
            redraw();
        } else if (s_focus == ROW_NET) {
            activate(ROW_NET);
        }
    } else if (g_input.interactDown()) {
        activate(s_focus);
        return;
    } else if (g_input.attackDown()) {
        goBack();
        return;
    }
    for (int i = 0; i < ROW_COUNT; i++) {
        if (SceneUi::touchInTiles(BTN_TX, BTN_TY0 + i * BTN_STEP, BTN_W, 3)) {
            s_focus = i;
            activate(i);
            return;
        }
    }
}

void coopSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.setPlayerTintRgb(Net::paletteTint(g_net.settings().paletteId));
    Gfx::g_renderer.drawTopPlayer(128, 16, ((int)(s_animFrame / 22)) & 1, false, false);
    Gfx::g_renderer.setPlayerTintRgb(0);
    Gfx::g_renderer.endFrame();
}

// ---- Lobby ----
namespace {

constexpr int LBTN_TX = 7, LBTN_W = 18, LACT_TY = 6, LBACK_TY = 10, LNET_TY = 14;
constexpr int LOBBY_BACKEND_WINDOW_MS = 15000;
bool s_ready = false;
bool s_dirty = true;
int s_ageMs = 0;
int s_phaseStartMs = 0;
bool s_triedAlt = false;
bool s_timedOut = false;
Net::Backend s_initialBackend = Net::Backend::nostr;
char s_notice[48] = "";
int s_noticeMs = 0;
bool s_leaveToCoop = false;

void notice(const char* text) {
    std::snprintf(s_notice, sizeof(s_notice), "%s", text);
    s_noticeMs = 2500;
    s_dirty = true;
}

void leaveLobby() {
    g_net.disconnect();
    g_scenes.start(SceneId::coop);
}

void toggleReady() {
    s_ready = !s_ready;
    g_net.broadcastLobbySelf(s_ready);
    s_dirty = true;
}

void tryOtherBackend() {
    s_timedOut = false;
    g_net.switchBackend(g_net.backend == Net::Backend::nostr ? Net::Backend::mqtt : Net::Backend::nostr);
    g_net.broadcastLobbySelf(s_ready);
    s_dirty = true;
}

void redrawLobbyBottom() {
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(true, 2, "CO-OP LOBBY", Gfx::COL_PINK);
    SceneUi::drawButton(LBTN_TX, LACT_TY, LBTN_W, s_ready ? "UNREADY" : "READY", true);
    SceneUi::drawButton(LBTN_TX, LBACK_TY, LBTN_W, "BACK", false);
    if (g_net.players.size() <= 1) {
        char buf[24];
        std::snprintf(buf, sizeof(buf), "TRY %s", g_net.backend == Net::Backend::nostr ? "MQTT" : "NOSTR");
        SceneUi::drawButton(LBTN_TX, LNET_TY, LBTN_W, buf, false);
    }
    char heapBuf[32];
    std::snprintf(heapBuf, sizeof(heapBuf), "Free RAM: %lu KB", (unsigned long)Net::Session::freeHeapKb());
    Gfx::drawTextCentered(true, 21, heapBuf, Gfx::COL_GRAY);
}

void redrawLobbyTop() {
    Gfx::clearText(false);
    Gfx::drawTextCentered(false, 1, "CO-OP LOBBY", Gfx::COL_PINK);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "CODE: %s", g_net.inviteCode.c_str());
    Gfx::drawTextCentered(false, 3, buf, Gfx::COL_YELLOW);
    int row = 6;
    for (const auto& p : g_net.players) {
        std::snprintf(buf, sizeof(buf), "%.12s%s", p.name.c_str(), p.isHost ? " [HOST]" : "");
        Gfx::drawText(false, 5, row, buf, Gfx::COL_WHITE);
        SceneUi::drawTextRight(false, 30, row, p.ready ? "READY" : "WAIT...", p.ready ? Gfx::COL_MINT : Gfx::COL_PINK);
        row += 3;
    }
    const int n = (int)g_net.players.size();
    if (!g_net.connectionError.empty() && n <= 1) {
        Gfx::drawTextCentered(false, 18, g_net.connectionError.substr(0, 31).c_str(), Gfx::COL_ROSE);
    } else if (n <= 1) {
        if (s_timedOut) std::snprintf(buf, sizeof(buf), "No host found - check code/NET");
        else std::snprintf(buf, sizeof(buf), "Connecting (%s)...", g_net.backend == Net::Backend::mqtt ? "MQTT" : "NOSTR");
        Gfx::drawTextCentered(false, 18, buf, s_timedOut ? Gfx::COL_YELLOW : Gfx::COL_PURPLE);
    } else {
        std::snprintf(buf, sizeof(buf), "Connected (%d/4) - Wait host", n);
        Gfx::drawTextCentered(false, 18, buf, Gfx::COL_PURPLE);
    }
    std::snprintf(buf, sizeof(buf), "%s  relays up: %d", g_net.backend == Net::Backend::mqtt ? "MQTT" : "NOSTR", g_net.relayCount());
    Gfx::drawTextCentered(false, 20, buf, Gfx::COL_GRAY);
    if (s_notice[0]) Gfx::drawTextCentered(false, 22, s_notice, Gfx::COL_YELLOW);
}

} // namespace

void lobbySceneEnter() {
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    Gfx::g_renderer.clearRoomMap();
    s_ready = false;
    s_dirty = true;
    s_ageMs = 0;
    s_phaseStartMs = 0;
    s_triedAlt = false;
    s_timedOut = false;
    s_leaveToCoop = false;
    s_notice[0] = '\0';
    s_initialBackend = g_net.backend;
    g_net.runActive = false;

    g_net.onLobbyUpdate = [] { s_dirty = true; };
    g_net.onConnectionError = [](const std::string&) { s_dirty = true; };
    g_net.onHostMigrated = [](const std::string& newHostId) {
        if (newHostId.empty()) {
            notice("HOST LEFT - SESSION ENDED");
            s_leaveToCoop = true;
        } else {
            notice("HOST MIGRATED");
        }
    };
    g_net.onGameStart = [](uint32_t seed, int levelIndex, const Net::Json*) {
        g_scenes.startMultiplayerRun(seed, levelIndex);
    };
    g_net.broadcastLobbySelf(s_ready);
}

void lobbySceneUpdate() {
    s_animFrame++;
    if (s_leaveToCoop) {
        leaveLobby();
        return;
    }
    s_ageMs += 17;
    if (s_noticeMs > 0 && (s_noticeMs -= 17) <= 0) {
        s_notice[0] = '\0';
        s_dirty = true;
    }
    if (g_net.players.size() <= 1) {
        const bool failedEarly = !g_net.connectionError.empty() && g_net.relayCount() == 0 && s_ageMs - s_phaseStartMs > 4000;
        const bool windowOver = s_ageMs - s_phaseStartMs > LOBBY_BACKEND_WINDOW_MS;
        if (!s_triedAlt && (failedEarly || windowOver) && !g_net.hasDirectPeers()) {
            s_triedAlt = true;
            s_phaseStartMs = s_ageMs;
            g_net.switchBackend(s_initialBackend == Net::Backend::nostr ? Net::Backend::mqtt : Net::Backend::nostr);
            g_net.broadcastLobbySelf(s_ready);
            notice(g_net.backend == Net::Backend::mqtt ? "TRYING MQTT..." : "TRYING NOSTR...");
        } else if (s_triedAlt && !s_timedOut && (failedEarly || windowOver)) {
            if (!g_net.hasDirectPeers() && g_net.backend != s_initialBackend) {
                g_net.switchBackend(s_initialBackend);
                g_net.broadcastLobbySelf(s_ready);
            }
            s_timedOut = true;
            s_dirty = true;
        }
    }

    if (g_input.interactDown()) toggleReady();
    else if (g_input.attackDown()) { leaveLobby(); return; }
    if (SceneUi::touchInTiles(LBTN_TX, LACT_TY, LBTN_W, 3)) toggleReady();
    else if (SceneUi::touchInTiles(LBTN_TX, LBACK_TY, LBTN_W, 3)) { leaveLobby(); return; }
    else if (g_net.players.size() <= 1 && SceneUi::touchInTiles(LBTN_TX, LNET_TY, LBTN_W, 3)) tryOtherBackend();

    if (s_dirty) {
        s_dirty = false;
        redrawLobbyTop();
        redrawLobbyBottom();
    }
}

void lobbySceneRender() {
    Gfx::g_renderer.beginFrame();
    int row = 6;
    for (const auto& p : g_net.players) {
        Gfx::g_renderer.setPlayerTintRgb(Net::paletteTint(p.paletteId));
        Gfx::g_renderer.drawTopPlayer(28, row * 8 + 8, ((int)(s_animFrame / 22)) & 1, false, false);
        row += 3;
    }
    Gfx::g_renderer.setPlayerTintRgb(0);
    Gfx::g_renderer.endFrame();
}
