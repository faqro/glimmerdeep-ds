#pragma once
#include <string>
#include <vector>
#include <wiistero/config.hpp>

namespace Net {

// Fetches short-lived UDP TURN credentials from the glimmerdeep turn-credentials Worker (same endpoint as
// VITE_TURN_CREDENTIALS_URL / GD_TURN_CREDENTIALS_URL) using Wiistero's HTTP API with useWorkerThread = false
// (saves a 96 KiB cothread stack on DS). Filters to UDP turn: URLs supported by libjuice.
bool turnIceServers(const wiistero::WiisteroConfig& cfg, const std::string& url, std::vector<wiistero::IceServer>& out,
                    std::string& error);

} // namespace Net
