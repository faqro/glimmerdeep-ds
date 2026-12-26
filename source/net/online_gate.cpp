#include "online_gate.hpp"
#include "net.hpp"
#include "../core/overlay.hpp"

// Resident half of the online gate: net.cpp lives in the overlay, so these only touch it once it is loaded.
namespace Net {

bool g_onlineActive = false;

void updateIfOnline() {
    if (g_onlineActive) g_net.update();
}

void shutdownIfActive() {
    if (Overlay::loaded() && (g_onlineActive || g_net.started())) g_net.shutdown();
    g_onlineActive = false;
}

} // namespace Net
