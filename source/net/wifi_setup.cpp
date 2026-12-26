#include "wifi_setup.hpp"
#include "text_input.hpp"
#include "../core/input.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../scenes/scene_ui.hpp"
#include <dswifi9.h>
#include <fat.h>
#include <nds.h>
#include <nds/cothread.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstring>

extern "C" void wiistero_nds_wifi_adopt(void);

namespace WifiSetup {

namespace {

constexpr const char* kConfigDir = "fat:/wiistero";
constexpr const char* kConfigPath = "fat:/wiistero/wifi.cfg";
constexpr int kMaxSsidLen = 32;
constexpr int kMaxScanAps = 20;

struct Saved {
    char ssid[kMaxSsidLen + 1] = {};
    char key[64] = {};
};

bool s_hwInited = false;
bool s_connected = false;
char s_status[32] = "OFF";

const char* signalTag(s16 rssi) {
    if (rssi <= 0) {
        if (rssi >= -55) return "[###]";
        if (rssi >= -68) return "[## ]";
        if (rssi >= -80) return "[#  ]";
        return "[   ]";
    }
    if (rssi >= 180) return "[###]";
    if (rssi >= 120) return "[## ]";
    if (rssi >= 60) return "[#  ]";
    return "[   ]";
}

void drawStatusScreen(const char* line1, const char* line2 = nullptr, const char* line3 = nullptr) {
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(true, 4, "WI-FI SETUP", Gfx::COL_PINK);
    if (line1) Gfx::drawTextCentered(true, 9, line1, Gfx::COL_WHITE);
    if (line2) Gfx::drawTextCentered(true, 11, line2, Gfx::COL_YELLOW);
    if (line3) Gfx::drawTextCentered(true, 15, line3, Gfx::COL_GRAY);
}

bool loadSaved(Saved& saved) {
    FILE* f = std::fopen(kConfigPath, "rb");
    if (!f) return false;
    char line[160];
    bool ok = false;
    if (std::fgets(line, sizeof(line), f)) {
        line[std::strcspn(line, "\r\n")] = 0;
        std::snprintf(saved.ssid, sizeof(saved.ssid), "%.*s", kMaxSsidLen, line);
        saved.key[0] = 0;
        if (std::fgets(line, sizeof(line), f)) {
            line[std::strcspn(line, "\r\n")] = 0;
            std::snprintf(saved.key, sizeof(saved.key), "%.*s", (int)sizeof(saved.key) - 1, line);
        }
        ok = saved.ssid[0] != 0;
    }
    std::fclose(f);
    return ok;
}

void saveConfig(const Saved& saved) {
    mkdir(kConfigDir, 0777);
    if (FILE* f = std::fopen(kConfigPath, "wb")) {
        std::fprintf(f, "%s\n%s\n", saved.ssid, saved.key);
        std::fclose(f);
    }
}

void updateIpStatus() {
    const unsigned ip = Wifi_GetIP();
    std::snprintf(s_status, sizeof(s_status), "%u.%u.%u.%u",
                  ip & 0xffu, (ip >> 8) & 0xffu, (ip >> 16) & 0xffu, (ip >> 24) & 0xffu);
}

int collectAps(Wifi_AccessPoint* out, int cap) {
    const int n = Wifi_GetNumAP();
    int count = 0;
    for (int i = 0; i < n && count < cap; i++) {
        if (Wifi_GetAPData(i, &out[count]) == WIFI_RETURN_OK) count++;
    }
    return count;
}

// Restarting a scan while already scanning leaves dswifi's AP list empty, so go through normal mode first.
void startScan() {
    Wifi_DisconnectAP();
    for (int i = 0; i < 6; i++) NetUi::yieldVBlank();
    Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
}

bool scanForSaved(const char* ssid, Wifi_AccessPoint& match) {
    startScan();
    const size_t targetLen = std::strlen(ssid);
    for (int frame = 0; frame < 300; frame++) {
        NetUi::yieldVBlank();
        g_input.update();
        if (g_input.down & KEY_B) return false;
        const int n = Wifi_GetNumAP();
        for (int i = 0; i < n; i++) {
            Wifi_AccessPoint ap{};
            if (Wifi_GetAPData(i, &ap) == WIFI_RETURN_OK && ap.ssid_len == targetLen &&
                std::memcmp(ap.ssid, ssid, targetLen) == 0) {
                match = ap;
                return true;
            }
        }
    }
    return false;
}

bool connectAp(Wifi_AccessPoint* ap, const char* key) {
    int rc = 0;
    if (ap->security_type == AP_SECURITY_OPEN || !key || key[0] == '\0') {
        rc = Wifi_ConnectOpenAP(ap);
    } else {
        rc = Wifi_ConnectSecureAP(ap, key, std::strlen(key));
    }
    if (rc != 0) return false;
    int shown = -1;
    for (int frames = 0; frames < 1800; frames++) {
        NetUi::yieldVBlank();
        g_input.update();
        if (g_input.down & KEY_B) {
            Wifi_DisconnectAP();
            return false;
        }
        const int status = Wifi_AssocStatus();
        if (status != shown) {
            shown = status;
            drawStatusScreen("Connecting...", ASSOCSTATUS_STRINGS[status], "B: Cancel");
        }
        if (status == ASSOCSTATUS_ASSOCIATED) return true;
        if (status == ASSOCSTATUS_CANNOTCONNECT) return false;
    }
    Wifi_DisconnectAP();
    return false;
}

bool chooseAp(Wifi_AccessPoint& chosen, bool& rescan) {
    startScan();
    static Wifi_AccessPoint list[kMaxScanAps];
    Saved saved;
    bool hasSaved = loadSaved(saved);
    int count = 0;
    int selected = 0;
    int top = 0;
    int tick = 0;
    bool redraw = true;
    rescan = false;

    for (;;) {
        NetUi::yieldVBlank();
        g_input.update();
        if (g_input.down & KEY_B) return false;
        if (g_input.down & KEY_R) { rescan = true; return false; }
        if (hasSaved && ((g_input.down & KEY_X) || (g_input.touchDown && SceneUi::touchInTiles(11, 20, 10, 3)))) {
            forgetSaved();
            hasSaved = false;
            redraw = true;
            continue;
        }
        if ((g_input.down & KEY_A) && count > 0 && selected < count) {
            chosen = list[selected];
            return true;
        }
        if ((g_input.down & KEY_UP) && selected > 0) {
            selected--;
            if (selected < top) top = selected;
            redraw = true;
        }
        if ((g_input.down & KEY_DOWN) && selected + 1 < count) {
            selected++;
            if (selected > top + 6) top = selected - 6;
            redraw = true;
        }
        if (g_input.touchDown) {
            for (int i = 0; i < 7; i++) {
                int idx = top + i;
                if (idx >= count) break;
                if (SceneUi::touchInTiles(1, 5 + i * 2, 30, 2)) {
                    chosen = list[idx];
                    return true;
                }
            }
            if (SceneUi::touchInTiles(1, 20, 9, 3)) { rescan = true; return false; }
            if (SceneUi::touchInTiles(22, 20, 9, 3)) return false;
        }
        if (tick++ % 30 == 0) {
            count = collectAps(list, kMaxScanAps);
            if (selected >= count) selected = count > 0 ? count - 1 : 0;
            if (top > selected) top = selected;
            redraw = true;
        }
        if (redraw) {
            redraw = false;
            Gfx::clearText(true);
            Gfx::g_renderer.clearSubUi();
            char hdr[36];
            std::snprintf(hdr, sizeof(hdr), "WI-FI NETWORKS (%d)", count);
            Gfx::drawTextCentered(true, 0, hdr, Gfx::COL_PINK);
            Gfx::drawTextCentered(true, 3, hasSaved ? "A:Pick R:Rescan X:Forget B:Back" : "A: Pick | R: Rescan | B: Back", Gfx::COL_GRAY);
            char savedLine[32];
            if (hasSaved) std::snprintf(savedLine, sizeof(savedLine), "Saved: %.24s", saved.ssid);
            else std::snprintf(savedLine, sizeof(savedLine), "No saved network");
            Gfx::drawTextCentered(true, 2, savedLine, Gfx::COL_SKY);
            if (count == 0) {
                Gfx::drawTextCentered(true, 10, "Scanning...", Gfx::COL_YELLOW);
            } else {
                for (int i = 0; i < 7 && (top + i) < count; i++) {
                    const int idx = top + i;
                    const Wifi_AccessPoint& ap = list[idx];
                    char line[36];
                    const char* name = ap.ssid_len ? ap.ssid : "(hidden)";
                    std::snprintf(line, sizeof(line), "%c%.18s %s", idx == selected ? '>' : ' ', name, signalTag(ap.rssi));
                    Gfx::drawText(true, 1, 5 + i * 2, line, idx == selected ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
                    Gfx::drawText(true, 2, 6 + i * 2, Wifi_ApSecurityTypeString(ap.security_type), Gfx::COL_GRAY);
                }
            }
            SceneUi::drawButton(1, 20, 9, "RESCAN", false);
            if (hasSaved) SceneUi::drawButton(11, 20, 10, "FORGET", false);
            SceneUi::drawButton(22, 20, 9, "CANCEL", false);
        }
    }
}

bool waitRetry(const char* msg) {
    drawStatusScreen(msg, "A: Try again", "B: Cancel");
    for (;;) {
        NetUi::yieldVBlank();
        g_input.update();
        if (g_input.down & KEY_A) return true;
        if (g_input.down & (KEY_B | KEY_START)) return false;
    }
}

void markDisconnected() {
    s_connected = false;
    std::snprintf(s_status, sizeof(s_status), "OFF");
}

void markConnected() {
    updateIpStatus();
    wiistero_nds_wifi_adopt();
    s_connected = true;
}

bool joinSaved() {
    Saved saved;
    if (!loadSaved(saved)) return false;
    drawStatusScreen("Joining saved network:", saved.ssid, "B: Choose another");
    Wifi_AccessPoint ap{};
    if (!scanForSaved(saved.ssid, ap) || !connectAp(&ap, saved.key)) return false;
    markConnected();
    return true;
}

} // namespace

bool isConnected() { return s_connected; }
const char* statusText() { return s_status; }

void forgetSaved() { std::remove(kConfigPath); }

bool ensureConnected(bool forceChoose) {
    // The access point can drop us while we are away from the online menus.
    if (s_connected && Wifi_AssocStatus() != ASSOCSTATUS_ASSOCIATED) markDisconnected();
    if (s_connected && !forceChoose) return true;

    drawStatusScreen("Starting Wi-Fi...");
    Gfx::presentFrame();
    if (!s_hwInited) {
        if (!Wifi_InitDefault(INIT_ONLY)) {
            std::snprintf(s_status, sizeof(s_status), "HW ERR");
            drawStatusScreen("Wi-Fi hardware init failed.", "Press A or B");
            for (;;) {
                NetUi::yieldVBlank();
                g_input.update();
                if (g_input.down & (KEY_A | KEY_B | KEY_START)) break;
            }
            return false;
        }
        s_hwInited = true;
    }

    if (!forceChoose && joinSaved()) return true;

    // Scanning leaves the current access point; cancelling rejoins the saved one.
    const bool wasConnected = s_connected;
    markDisconnected();

    for (;;) {
        Wifi_AccessPoint ap{};
        bool rescan = false;
        if (!chooseAp(ap, rescan)) {
            if (rescan) continue;
            return wasConnected && joinSaved();
        }

        Saved entry;
        if (!ap.ssid_len) {
            if (!NetUi::textInput("Hidden SSID", "", kMaxSsidLen, entry.ssid, sizeof(entry.ssid))) continue;
            ap.ssid_len = (u8)std::strlen(entry.ssid);
            std::memcpy(ap.ssid, entry.ssid, ap.ssid_len);
            ap.ssid[ap.ssid_len] = '\0';
        } else {
            std::snprintf(entry.ssid, sizeof(entry.ssid), "%.*s", ap.ssid_len, ap.ssid);
        }

        if (ap.security_type != AP_SECURITY_OPEN) {
            char title[36];
            std::snprintf(title, sizeof(title), "%s Key", Wifi_ApSecurityTypeString(ap.security_type));
            if (!NetUi::textInput(title, "", 63, entry.key, sizeof(entry.key), nullptr, true)) continue;
        }

        drawStatusScreen("Connecting to:", entry.ssid, "B: Cancel");
        if (connectAp(&ap, entry.key)) {
            saveConfig(entry);
            markConnected();
            return true;
        }
        if (!waitRetry("Connection failed.")) return wasConnected && joinSaved();
    }
}

} // namespace WifiSetup
