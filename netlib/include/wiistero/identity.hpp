#pragma once

#include <memory>
#include <string>

#include "wiistero/types.hpp"

namespace wiistero {

/// A user identity: an ECDSA P-256 keypair whose public key hashes to the userId.
/// Export format is Trystero's: "trystero_uk_" + base64url(JSON {d, x, y}); keys exported by
/// Trystero's exportUserIdentity() import here and vice versa.
class UserIdentity {
public:
    static std::shared_ptr<UserIdentity> generate();
    /// Accepts a "trystero_uk_..." key, or a JSON string containing a P-256 private JWK.
    static std::shared_ptr<UserIdentity> import(const std::string& keyOrJwk);

    const std::string& userId() const { return userId_; }
    /// Private key export in Trystero's format.
    std::string exportKey() const;
    /// 64-byte IEEE P1363 (r||s) low-S ECDSA-SHA256 signature.
    Bytes sign(const Bytes& payload) const;
    /// Public key as "x.y" (base64url coordinates).
    const std::string& publicKey() const { return compactPub_; }

private:
    UserIdentity() = default;
    std::string userId_;
    std::string compactPub_;
    std::string d_;
    std::string x_;
    std::string y_;
    friend struct IdentityAccess;
};

} // namespace wiistero
