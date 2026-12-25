/* Wiistero Platform SPI (version 1).
 *
 * The whole contract between Wiistero's core and a platform: sockets, a sleep, an optional entropy source and an
 * optional trust store. The core knows nothing else about the platform, and a platform module knows nothing about rooms,
 * peers or Trystero. A module can be written in any language that exports C functions.
 *
 * A platform is supplied in one of two ways:
 *   - link time (the normal way): the module is compiled into the wiistero library and defines
 *     wsp_platform_default() (platform_cxx.hpp does this for C++ modules);
 *   - run time: the host calls wsp_platform_register() before the first Client::initialize(), which overrides the
 *     linked platform (an engine that owns the network stack, a test double).
 *
 * See docs/platform-development/spi.md.
 */
#ifndef WIISTERO_SPI_PLATFORM_H
#define WIISTERO_SPI_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Increases only for incompatible changes. Independent of the library's release version. */
#define WSP_SPI_VERSION 1

/* Return values of sock_send / sock_recv besides a byte count (recv returning 0 means the peer closed). */
#define WSP_WOULD_BLOCK (-1)
#define WSP_SOCK_ERROR (-2)

typedef struct wsp_platform {
    /* sizeof(wsp_platform) the module was compiled with; the core fills defaults for fields beyond it. */
    uint32_t struct_size;
    /* WSP_SPI_VERSION the module was compiled against. */
    uint32_t spi_version;
    /* Capability bits. None are defined in SPI version 1; set to 0. */
    uint32_t caps;
    /* Short lower-case platform name for diagnostics ("hosted", "null", ...). */
    const char* name;

    /* Initializes the OS network stack. Reference counted by the core (one call per client). Returns non-zero on
     * success. Must be idempotent. */
    int (*net_init)(void);
    void (*net_shutdown)(void);

    /* Resolves and connects (blocking; the core calls this from a helper thread). On success stores the socket in
     * *sock, leaves it in non-blocking mode and returns non-zero. On failure writes a message to error. */
    int (*tcp_connect)(const char* host, uint16_t port, uint32_t timeout_ms, intptr_t* sock, char* error,
                       size_t error_capacity);

    /* Non-blocking I/O: bytes transferred (>= 0), WSP_WOULD_BLOCK or WSP_SOCK_ERROR. */
    int (*sock_send)(intptr_t sock, const uint8_t* data, size_t len);
    int (*sock_recv)(intptr_t sock, uint8_t* buf, size_t capacity);
    void (*sock_close)(intptr_t sock);

    /* Optional (may be NULL): fills buf with platform entropy where mbedTLS has no OS source. Returns the number of
     * bytes written (possibly 0). */
    size_t (*entropy)(uint8_t* buf, size_t len);

    void (*sleep_ms)(uint32_t ms);

    /* Optional (may be NULL): the platform's root certificates as a NUL-terminated PEM string that stays valid for the
     * life of the process, or NULL/"" when there is none (the game then supplies TlsConfig::caBundlePem). */
    const char* (*ca_bundle_pem)(void);
} wsp_platform;

/* Implemented by exactly one platform module linked into the library. Returns a table with static lifetime. */
const wsp_platform* wsp_platform_default(void);

/* Replaces the linked platform at run time. The table (and what it points to) must outlive every Client. Passing NULL
 * restores the linked platform. Returns 0 on success, non-zero if struct_size or spi_version is not acceptable. */
int wsp_platform_register(const wsp_platform* platform);

/* Provided by the core to platform modules: Wiistero's CSPRNG (the same one TLS and DTLS use, seeded from the
 * platform's entropy source and wiistero::addEntropy()). Thread-safe. */
void wsp_core_random(void* buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif
