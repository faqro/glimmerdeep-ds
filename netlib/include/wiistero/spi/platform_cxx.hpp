#pragma once

// Convenience for platform modules written in C++: implement the functions below in namespace wiistero_spi and put
// WIISTERO_SPI_DEFINE_PLATFORM("name") in the same translation unit; it defines wsp_platform_default() (platform.h).
//
//   namespace wiistero_spi {
//   bool networkInit() { ... }
//   ...
//   }
//   WIISTERO_SPI_DEFINE_PLATFORM("myplatform")

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "wiistero/spi/platform.h"

namespace wiistero_spi {

constexpr int kWouldBlock = WSP_WOULD_BLOCK;
constexpr int kSockError = WSP_SOCK_ERROR;

/// Initializes the OS network stack. Idempotent; the core calls it once per client and balances with networkShutdown().
bool networkInit();
void networkShutdown();

/// Resolves and connects (blocking; called from a helper thread). On success the socket is left in non-blocking mode.
bool connectTcp(const std::string& host, uint16_t port, uint32_t timeoutMs, intptr_t& sock, std::string& error);

/// Non-blocking I/O. send/recv return >= 0 on success (recv 0 = peer closed), kWouldBlock or kSockError.
int sockSend(intptr_t sock, const uint8_t* data, size_t len);
int sockRecv(intptr_t sock, uint8_t* buf, size_t cap);
void sockClose(intptr_t sock);

/// Fills `out` with platform entropy; returns the number of bytes written (0 = none, mbedTLS uses its OS source).
size_t gatherEntropy(uint8_t* out, size_t len);

void sleepMs(uint32_t ms);

/// The platform's root certificates as one PEM string (empty if unavailable).
std::string systemCaBundlePem();

namespace detail {
inline int connectBridge(const char* host, uint16_t port, uint32_t timeoutMs, intptr_t* sock, char* error,
                         size_t errorCapacity) {
    std::string err;
    intptr_t s = -1;
    if (connectTcp(host, port, timeoutMs, s, err)) {
        *sock = s;
        return 1;
    }
    if (error && errorCapacity > 0) std::snprintf(error, errorCapacity, "%s", err.c_str());
    return 0;
}
inline const char* caBundleBridge() {
    static const std::string pem = systemCaBundlePem();
    return pem.c_str();
}
} // namespace detail
} // namespace wiistero_spi

#define WIISTERO_SPI_DEFINE_PLATFORM(platformName)                                                            \
    extern "C" const wsp_platform* wsp_platform_default(void) {                                               \
        static const wsp_platform table = {                                                                   \
            sizeof(wsp_platform),                                                                             \
            WSP_SPI_VERSION,                                                                                  \
            0,                                                                                                \
            platformName,                                                                                     \
            [] { return wiistero_spi::networkInit() ? 1 : 0; },                                               \
            [] { wiistero_spi::networkShutdown(); },                                                          \
            &wiistero_spi::detail::connectBridge,                                                             \
            [](intptr_t s, const uint8_t* d, size_t n) { return wiistero_spi::sockSend(s, d, n); },           \
            [](intptr_t s, uint8_t* b, size_t n) { return wiistero_spi::sockRecv(s, b, n); },                 \
            [](intptr_t s) { wiistero_spi::sockClose(s); },                                                   \
            [](uint8_t* b, size_t n) { return wiistero_spi::gatherEntropy(b, n); },                           \
            [](uint32_t ms) { wiistero_spi::sleepMs(ms); },                                                   \
            &wiistero_spi::detail::caBundleBridge};                                                           \
        return &table;                                                                                        \
    }
