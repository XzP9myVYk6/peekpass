#pragma once

// UpdateSignature: authenticity check for release checksum files.
//
// The release workflow signs SHA256SUMS.txt with an ECDSA P-256 key kept in the
// UPDATE_SIGNING_KEY repository secret:
//
//   openssl dgst -sha256 -sign key.pem SHA256SUMS.txt | base64 > SHA256SUMS.txt.sig
//
// The app only trusts installers whose SHA-256 appears in a checksum file signed by
// the public key below. HTTPS and the trusted-host list stop network attackers; this
// stops a compromised release upload or GitHub token from shipping a new installer.

#include <QByteArray>

namespace UpdateSignature
{
// Uncompressed public key coordinates X || Y (64 bytes), hex encoded.
// Rotating the key means shipping a build with the new key before signing with it.
inline constexpr char PublicKeyHex[] =
    "932576a95650324abe38ec77e54aed779197f32b7197f374bfd944a444375008"
    "e8dfe8a7e65cfdd7329e2ec88348930354a34352dec240bae0c23129da892b07";

// Converts a DER ECDSA-Sig-Value (SEQUENCE { INTEGER r, INTEGER s }) to the fixed
// r || s layout Windows CNG expects. Returns an empty array for malformed input.
QByteArray derToP1363(const QByteArray& der, int coordinateBytes = 32);

// Verifies a DER signature over SHA-256(message) with an X || Y P-256 public key.
// Always false where no verifier backend exists (non-Windows builds).
bool verifyP256(const QByteArray& publicKeyXY, const QByteArray& message, const QByteArray& derSignature);

// Verifies the contents of a .sig release asset (base64 DER) against PublicKeyHex.
bool verifyReleaseSignature(const QByteArray& message, const QByteArray& signatureFile);
}
