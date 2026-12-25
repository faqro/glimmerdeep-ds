#pragma once

namespace WifiSetup {

// True if Wi-Fi has already been brought up and adopted by Wiistero in this session.
bool isConnected();

// Brings Wi-Fi up lazily (ONLY called from the online CO-OP menu, never at boot or in singleplayer).
// Remembers the network in fat:/wiistero/wifi.cfg (shared with the Wiistero DS Arena demo).
// Uses the game's existing sub screen (no consoleDemoInit / keyboardDemoInit).
bool ensureConnected(bool forceChoose = false);

// Deletes fat:/wiistero/wifi.cfg so the next connect prompts for a network.
void forgetSaved();

// Short status text ("OK 192.168.x.x", "OFF", etc.) safe to call without initializing Wi-Fi.
const char* statusText();

} // namespace WifiSetup
