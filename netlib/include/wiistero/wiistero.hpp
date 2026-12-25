#pragma once

// Wiistero: Trystero wire-compatible networking for games, with pluggable platform modules.
#include "wiistero/action.hpp"
#include "wiistero/client.hpp"
#include "wiistero/clock.hpp"
#include "wiistero/config.hpp"
#include "wiistero/entropy.hpp"
#include "wiistero/http.hpp"
#include "wiistero/identity.hpp"
#include "wiistero/json.hpp"
#include "wiistero/log.hpp"
#include "wiistero/room.hpp"
#include "wiistero/transports/custom.hpp"
#include "wiistero/transports/firebase.hpp"
#include "wiistero/transports/mqtt.hpp"
#include "wiistero/transports/nostr.hpp"
#include "wiistero/transports/supabase.hpp"
#include "wiistero/transports/torrent.hpp"
#include "wiistero/transports/wsrelay.hpp"
#include "wiistero/types.hpp"
#include "wiistero/version.hpp"

// Kept for existing code; prefer WIISTERO_VERSION_STRING / WIISTERO_PROTOCOL_VERSION (wiistero/version.hpp).
#define WIISTERO_VERSION WIISTERO_VERSION_STRING
#define WIISTERO_TRYSTERO_VERSION WIISTERO_PROTOCOL_VERSION
