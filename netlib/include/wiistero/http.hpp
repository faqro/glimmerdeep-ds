#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>

#include "wiistero/config.hpp"

namespace wiistero {

class Client;

/// An explicitly minimal HTTP/1.1 (+ TLS) request intended for small control calls from games (fetching TURN
/// credentials, querying a signaling or lobby server, connectivity checks) — not a general-purpose HTTP client.
/// No cookies, compression, HTTP/2, multipart uploads, or streaming bodies.
struct HttpRequest {
    std::string url;                            ///< http:// or https:// URL
    std::string method = "GET";                 ///< HTTP method (GET, HEAD, POST, PUT, PATCH, DELETE, ...)
    std::map<std::string, std::string> headers; ///< optional extra request headers (Content-Type defaults to application/json when a body is sent)
    std::string body;                           ///< optional request body
    uint32_t timeoutMs = 20000;                 ///< total deadline across redirects (0 = default 20000 ms)
    size_t maxBodyBytes = 1024 * 1024;          ///< response body cap in bytes (0 = default 1 MiB)
    int maxRedirects = 3;                       ///< 3xx redirects to follow (0 = do not follow)
    bool hasTlsOverride = false;                ///< when true, uses `tls` instead of Client::config().tls
    TlsConfig tls;                              ///< optional per-request TLS settings (used only when hasTlsOverride is true)
};

/// Result of a minimal HTTP/1.1 request.
struct HttpResponse {
    bool ok = false;                            ///< true when a complete HTTP response was received (including 4xx/5xx)
    int status = 0;                             ///< HTTP status code (e.g. 200, 301, 404); 0 on transport/validation failure
    std::map<std::string, std::string> headers; ///< response headers (lower-case names)
    std::string body;                           ///< decoded response body (empty for HEAD, 204, 304)
    std::string error;                          ///< non-empty when ok == false

    /// Case-insensitive header lookup (returns empty string if absent).
    std::string header(const std::string& name) const;
};

using HttpCallback = std::function<void(const HttpResponse&)>;
using HttpCancel = std::function<void()>;

/// Sends an asynchronous HTTP/HTTPS request on `client`'s networking thread.
/// The callback runs on the calling thread inside Client::update().
/// Uses `client.config().tls` unless `req.hasTlsOverride` is true.
/// If `client` is not initialized, `onDone` is invoked synchronously with `ok == false`.
/// Returns a cancel handle that aborts the request and suppresses `onDone`.
HttpCancel httpRequest(Client& client, HttpRequest req, HttpCallback onDone);

/// Convenience wrapper for a simple GET request.
inline HttpCancel httpGet(Client& client, std::string url, HttpCallback onDone) {
    HttpRequest req;
    req.url = std::move(url);
    return httpRequest(client, std::move(req), std::move(onDone));
}

} // namespace wiistero
