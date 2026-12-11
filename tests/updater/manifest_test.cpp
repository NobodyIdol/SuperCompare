// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QString>

#include "supercompare/updater/manifest.hpp"

using sc::updater::Manifest;
using sc::updater::parseVersion;

namespace {

const char* kFeed = R"JSON({
  "schema": 1,
  "generated": "2026-12-11T02:28:32Z",
  "channel": "stable",
  "kernel": { "version": "0.19.0", "api": 1 },
  "artifacts": [
    { "kind": "full", "version": "0.19.0",
      "minKernel": "0.19.0", "maxKernel": "0.19.0",
      "qt": "6.8.3", "toolchain": "mingw",
      "file": "full-0.19.0.zip", "size": 17723191,
      "sha256": "13b22ecb16a4e8ce13b22ecb16a4e8ce13b22ecb16a4e8ce13b22ecb16a4e8ce" },
    { "kind": "ui", "version": "0.19.0",
      "minKernel": "0.19.0", "maxKernel": "0.19.99",
      "qt": "6.8.3", "toolchain": "mingw",
      "file": "ui-0.19.0.zip", "size": 1261228,
      "sha256": "64289c88fac7e3ef64289c88fac7e3ef64289c88fac7e3ef64289c88fac7e3ef" },
    { "kind": "ui", "version": "0.20.0",
      "minKernel": "0.20.0", "maxKernel": "0.20.99",
      "qt": "6.8.3", "toolchain": "mingw",
      "file": "ui-0.20.0.zip", "size": 1300000,
      "sha256": "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa" }
  ],
  "notes": "The window is a plugin now.",
  "signature": null
})JSON";

QString parseErrorOf(const QByteArray& json) {
  QString error;
  REQUIRE_FALSE(Manifest::parse(json, &error).has_value());
  return error;
}

}  // namespace

TEST_CASE("a feed parses into artifacts", "[updater][manifest]") {
  QString error;
  const auto manifest = Manifest::parse(QByteArray(kFeed), &error);
  REQUIRE(manifest.has_value());
  REQUIRE(manifest->schema == 1);
  REQUIRE(manifest->channel == "stable");
  REQUIRE(manifest->kernelApi == 1);
  REQUIRE(manifest->kernelVersion == *parseVersion("0.19.0"));
  REQUIRE(manifest->artifacts.size() == 3);
  REQUIRE(manifest->artifacts[0].kind == "full");
  REQUIRE(manifest->artifacts[1].isInterface());
  REQUIRE(manifest->artifacts[1].size == 1261228);
}

TEST_CASE("the newest interface the installation accepts wins", "[updater][manifest]") {
  const auto manifest = Manifest::parse(QByteArray(kFeed));
  REQUIRE(manifest.has_value());

  // 0.19.0 kernel: 0.20.0 needs at least 0.20.0, so 0.19.0 is the only choice.
  const auto* pick = manifest->interfaceFor(*parseVersion("0.19.0"), 1, QStringLiteral("6.8.3"),
                                            QStringLiteral("mingw"));
  REQUIRE(pick != nullptr);
  REQUIRE(pick->version == *parseVersion("0.19.0"));

  // A newer kernel gets the newer module.
  const auto* newer = manifest->interfaceFor(*parseVersion("0.20.5"), 1, QStringLiteral("6.8.3"),
                                             QStringLiteral("mingw"));
  REQUIRE(newer != nullptr);
  REQUIRE(newer->version == *parseVersion("0.20.0"));
}

TEST_CASE("a module for another Qt or toolchain is not offered", "[updater][manifest]") {
  const auto manifest = Manifest::parse(QByteArray(kFeed));
  REQUIRE(manifest.has_value());

  REQUIRE(manifest->interfaceFor(*parseVersion("0.19.0"), 1, QStringLiteral("6.9.0"),
                                 QStringLiteral("mingw")) == nullptr);
  REQUIRE(manifest->interfaceFor(*parseVersion("0.19.0"), 1, QStringLiteral("6.8.3"),
                                 QStringLiteral("msvc")) == nullptr);
}

TEST_CASE("an unusable feed is refused whole", "[updater][manifest]") {
  REQUIRE(parseErrorOf(QByteArray("not json")).contains("valid JSON"));
  REQUIRE(parseErrorOf(QByteArray("{}")).contains("schema"));
  REQUIRE(parseErrorOf(QByteArray(R"({"schema":1,"kernel":{"version":"1.0.0","api":1},"artifacts":[]})"))
              .contains("no artifacts"));

  QByteArray badHash(kFeed);
  badHash.replace("64289c88fac7e3ef64289c88fac7e3ef64289c88fac7e3ef64289c88fac7e3ef",
                  "not-a-hash");
  REQUIRE(parseErrorOf(badHash).contains("SHA-256"));

  QByteArray badPath(kFeed);
  badPath.replace("\"file\": \"ui-0.19.0.zip\"", "\"file\": \"../ui-0.19.0.zip\"");
  REQUIRE(parseErrorOf(badPath).contains("plain .zip name"));
}
