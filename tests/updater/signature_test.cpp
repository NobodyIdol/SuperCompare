// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>

#include "supercompare/updater/signature.hpp"

#if defined(_WIN32)
#include <windows.h>

#include <bcrypt.h>
#endif

using sc::updater::verifyDetached;
using sc::updater::verifyDetachedWithKey;

namespace {

#if defined(_WIN32)

/// One RSA-3072 key for the whole test binary: generating a key per case would
/// dominate the run time.
struct TestKey {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  BCRYPT_KEY_HANDLE key = nullptr;
  QByteArray publicBlob;

  TestKey() {
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_RSA_ALGORITHM, nullptr, 0) < 0) {
      return;
    }
    if (BCryptGenerateKeyPair(algorithm, &key, 3072, 0) < 0) {
      return;
    }
    BCryptFinalizeKeyPair(key, 0);

    ULONG length = 0;
    BCryptExportKey(key, nullptr, BCRYPT_RSAPUBLIC_BLOB, nullptr, 0, &length, 0);
    QByteArray blob(static_cast<int>(length), Qt::Uninitialized);
    if (BCryptExportKey(key, nullptr, BCRYPT_RSAPUBLIC_BLOB,
                        reinterpret_cast<PUCHAR>(blob.data()), length, &length, 0) >= 0) {
      publicBlob = blob;
    }
  }

  ~TestKey() {
    if (key != nullptr) {
      BCryptDestroyKey(key);
    }
    if (algorithm != nullptr) {
      BCryptCloseAlgorithmProvider(algorithm, 0);
    }
  }

  [[nodiscard]] QByteArray sign(const QByteArray& data) const {
    BCRYPT_ALG_HANDLE sha = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    unsigned char digest[32] = {};
    QByteArray signature;
    if (BCryptOpenAlgorithmProvider(&sha, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) {
      return signature;
    }
    if (BCryptCreateHash(sha, &hash, nullptr, 0, nullptr, 0, 0) >= 0 &&
        BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<char*>(data.constData())),
                       static_cast<ULONG>(data.size()), 0) >= 0 &&
        BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
      BCRYPT_PKCS1_PADDING_INFO padding = {BCRYPT_SHA256_ALGORITHM};
      ULONG length = 0;
      BCryptSignHash(key, &padding, digest, sizeof(digest), nullptr, 0, &length, BCRYPT_PAD_PKCS1);
      QByteArray out(static_cast<int>(length), Qt::Uninitialized);
      if (BCryptSignHash(key, &padding, digest, sizeof(digest),
                         reinterpret_cast<PUCHAR>(out.data()), length, &length,
                         BCRYPT_PAD_PKCS1) >= 0) {
        signature = out;
      }
    }
    if (hash != nullptr) {
      BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(sha, 0);
    return signature;
  }
};

#endif

}  // namespace

TEST_CASE("a signed manifest verifies and any change is rejected", "[updater][signature]") {
#if defined(_WIN32)
  const TestKey key;
  REQUIRE_FALSE(key.publicBlob.isEmpty());

  const QByteArray manifest = R"({"schema":1,"kernel":{"version":"0.22.0","api":1}})";
  const QByteArray signature = key.sign(manifest);
  REQUIRE(signature.size() == 3072 / 8);

  CHECK(verifyDetachedWithKey(manifest, signature, key.publicBlob));

  // One flipped byte in the manifest, or in the signature, is refused.
  QByteArray tamperedManifest = manifest;
  tamperedManifest[10] = static_cast<char>(tamperedManifest[10] ^ 0x01);
  CHECK_FALSE(verifyDetachedWithKey(tamperedManifest, signature, key.publicBlob));

  QByteArray tamperedSignature = signature;
  tamperedSignature[0] = static_cast<char>(tamperedSignature[0] ^ 0x01);
  CHECK_FALSE(verifyDetachedWithKey(manifest, tamperedSignature, key.publicBlob));

  CHECK_FALSE(verifyDetachedWithKey(manifest, QByteArray(), key.publicBlob));
  CHECK_FALSE(verifyDetachedWithKey(manifest, signature, QByteArray()));
#else
  SUCCEED("signature verification is Windows-only for now");
#endif
}

TEST_CASE("the shipped build trusts exactly one key", "[updater][signature]") {
#if defined(_WIN32)
  const TestKey key;
  const QByteArray manifest = R"({"schema":1})";
  const QByteArray signature = key.sign(manifest);

  // The test key is not the release key, so the shipped verifier refuses it.
  CHECK_FALSE(verifyDetached(manifest, signature));
#else
  SUCCEED("signature verification is Windows-only for now");
#endif
}
