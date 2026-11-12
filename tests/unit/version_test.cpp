#include <catch2/catch_test_macros.hpp>

#include <string>

#include "supercompare/version.hpp"

TEST_CASE("version string starts with the product name", "[version]") {
  const std::string s = sc::version_string();
  REQUIRE(s.rfind("SuperCompare ", 0) == 0);
  REQUIRE(s.find(sc::version()) != std::string::npos);
}

TEST_CASE("semantic version is major.minor.patch", "[version]") {
  const std::string v = sc::version();
  REQUIRE(v.find('.') != std::string::npos);
  REQUIRE(v.find_first_not_of("0123456789.") == std::string::npos);
}

TEST_CASE("build info reports compiler and platform", "[version]") {
  const std::string info = sc::build_info();
  REQUIRE_FALSE(info.empty());
  REQUIRE(info.find('/') != std::string::npos);
}
