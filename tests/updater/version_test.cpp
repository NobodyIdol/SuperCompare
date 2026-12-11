// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include "supercompare/updater/version.hpp"

using sc::updater::parseVersion;
using sc::updater::Version;

TEST_CASE("a version is three numbers", "[updater][version]") {
  const auto version = parseVersion("0.19.0");
  REQUIRE(version.has_value());
  REQUIRE(version->major == 0);
  REQUIRE(version->minor == 19);
  REQUIRE(version->patch == 0);
  REQUIRE(version->str() == "0.19.0");
}

TEST_CASE("malformed versions are rejected, not guessed", "[updater][version]") {
  REQUIRE_FALSE(parseVersion("").has_value());
  REQUIRE_FALSE(parseVersion("1.2").has_value());
  REQUIRE_FALSE(parseVersion("1.2.3.4").has_value());
  REQUIRE_FALSE(parseVersion("v1.2.3").has_value());
  REQUIRE_FALSE(parseVersion("1.2.x").has_value());
  REQUIRE_FALSE(parseVersion("1.-2.3").has_value());
  REQUIRE_FALSE(parseVersion("1.2.3-beta").has_value());
}

TEST_CASE("versions compare numerically, not as text", "[updater][version]") {
  const Version nine = *parseVersion("0.9.9");
  const Version ten = *parseVersion("0.10.0");
  REQUIRE(nine < ten);
  REQUIRE_FALSE(ten < nine);
  REQUIRE(*parseVersion("1.0.0") == *parseVersion("1.0.0"));
}
