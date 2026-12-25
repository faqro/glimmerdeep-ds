#pragma once

// Zero-dependency gate used by main.cpp and non-online scenes so they never include Wiistero headers
// or touch Wiistero state outside online mode.
namespace Net {

extern bool g_onlineActive;

inline bool isOnlineActive() { return g_onlineActive; }

// No-ops unless online mode is active.
void updateIfOnline();
void shutdownIfActive();

} // namespace Net
