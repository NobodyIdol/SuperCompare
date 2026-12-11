// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>

namespace sc::updater {

/// True when this build carries a signing key.
///
/// A build without one refuses every feed, which is the safe default: an
/// unsigned manifest is exactly the attack the signature exists to stop.
[[nodiscard]] bool hasSigningKey();

/// Verifies a detached PKCS#1 v1.5 (SHA-256) signature over `data` with the key
/// compiled into this build.
///
/// Verification goes through Windows CNG — the same provider that validates
/// code signatures — so the repository carries no cryptography of its own. Other
/// platforms return false until they get a backend; the project ships Windows
/// first.
[[nodiscard]] bool verifyDetached(const QByteArray& data, const QByteArray& signature);

/// The same check against an explicit BCRYPT_RSAKEY_BLOB.
///
/// Exposed for tests and for tooling that verifies a feed with a different key;
/// the shipped path always uses the key compiled into the binary.
[[nodiscard]] bool verifyDetachedWithKey(const QByteArray& data, const QByteArray& signature,
                                         const QByteArray& publicKeyBlob);

}  // namespace sc::updater
