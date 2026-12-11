// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/updater/signature.hpp"

#include <cstddef>

#include "signing_public_key.inc"

#if defined(_WIN32)
#include <windows.h>

#include <bcrypt.h>
#endif

namespace sc::updater {

bool hasSigningKey() { return kSigningPublicKeySize > 0; }

#if defined(_WIN32)
namespace {

bool verifyRsa(const QByteArray& data, const QByteArray& signature,
                const unsigned char* keyBlob, std::size_t keyBlobSize) {
  if (data.isEmpty() || signature.isEmpty()) {
    return false;
  }

  BCRYPT_ALG_HANDLE rsa = nullptr;
  if (BCryptOpenAlgorithmProvider(&rsa, BCRYPT_RSA_ALGORITHM, nullptr, 0) < 0) {
    return false;
  }

  BCRYPT_KEY_HANDLE key = nullptr;
  const NTSTATUS imported =
      BCryptImportKeyPair(rsa, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key,
                          const_cast<PUCHAR>(keyBlob), static_cast<ULONG>(keyBlobSize), 0);
  if (imported < 0) {
    BCryptCloseAlgorithmProvider(rsa, 0);
    return false;
  }

  bool verified = false;
  BCRYPT_ALG_HANDLE sha = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  unsigned char digest[32] = {};
  if (BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
      BCryptCreateHash(sha, &hash, nullptr, 0, nullptr, 0, 0) >= 0 &&
      BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.constData())),
                     static_cast<ULONG>(data.size()), 0) >= 0 &&
      BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
    // PKCS#1 v1.5 with SHA-256: CNG needs the padding info, not just the flag.
    BCRYPT_PKCS1_PADDING_INFO padding = {BCRYPT_SHA256_ALGORITHM};
    verified =
        BCryptVerifySignature(key, &padding, digest, sizeof(digest),
                              reinterpret_cast<PUCHAR>(const_cast<char*>(signature.constData())),
                              static_cast<ULONG>(signature.size()), BCRYPT_PAD_PKCS1) == 0;
  }

  if (hash != nullptr) {
    BCryptDestroyHash(hash);
  }
  if (sha != nullptr) {
    BCryptCloseAlgorithmProvider(sha, 0);
  }
  BCryptDestroyKey(key);
  BCryptCloseAlgorithmProvider(rsa, 0);
  return verified;
}

}  // namespace

bool verifyDetached(const QByteArray& data, const QByteArray& signature) {
  if (!hasSigningKey()) {
    return false;
  }
  return verifyRsa(data, signature, kSigningPublicKey, kSigningPublicKeySize);
}

bool verifyDetachedWithKey(const QByteArray& data, const QByteArray& signature,
                           const QByteArray& publicKeyBlob) {
  if (publicKeyBlob.isEmpty()) {
    return false;
  }
  return verifyRsa(data, signature,
                   reinterpret_cast<const unsigned char*>(publicKeyBlob.constData()),
                   static_cast<std::size_t>(publicKeyBlob.size()));
}

#else

bool verifyDetached(const QByteArray&, const QByteArray&) { return false; }

bool verifyDetachedWithKey(const QByteArray&, const QByteArray&, const QByteArray&) { return false; }

#endif

}  // namespace sc::updater
