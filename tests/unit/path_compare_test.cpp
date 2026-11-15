#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "supercompare/fs/path_compare.hpp"

using sc::fs::path_compare;
using sc::fs::path_equal;

TEST_CASE("byte order would put a.txt before a/b; segment order must not", "[path]") {
  // '.' is 0x2E and '/' is 0x2F, so strcmp gives the wrong answer here.
  CHECK(path_compare("a.txt", "a/b", true) > 0);
  CHECK(path_compare("a/b", "a.txt", true) < 0);
}

TEST_CASE("a directory sorts before entries with the same prefix", "[path]") {
  CHECK(path_compare("a", "a.txt", true) < 0);
  // "a" is a prefix of the single segment "a b", so it still sorts first.
  CHECK(path_compare("a/b", "a b", true) < 0);
}

TEST_CASE("shorter path is smaller when it is a prefix", "[path]") {
  CHECK(path_compare("a/b", "a/b/c", true) < 0);
  CHECK(path_compare("a/b/c", "a/b", true) > 0);
}

TEST_CASE("equal paths compare equal", "[path]") {
  CHECK(path_compare("a/b/c", "a/b/c", true) == 0);
}

TEST_CASE("case folding only applies when requested", "[path]") {
  CHECK(path_compare("A/b", "a/b", true) == 0);
  CHECK(path_compare("A/b", "a/b", false) < 0);
  CHECK(path_equal("Dir/File.TXT", "dir/file.txt", true));
  CHECK_FALSE(path_equal("Dir/File.TXT", "dir/file.txt", false));
}

TEST_CASE("comparison is a strict weak ordering", "[path]") {
  const std::string_view paths[] = {"a", "a/b", "a/b/c", "a.txt", "b", "b/a", "Z"};
  for (auto x : paths) {
    for (auto y : paths) {
      const int ab = path_compare(x, y, true);
      const int ba = path_compare(y, x, true);
      if (ab < 0) {
        CHECK(ba > 0);
      } else if (ab > 0) {
        CHECK(ba < 0);
      } else {
        CHECK(path_equal(x, y, true));
        CHECK(ba == 0);
      }
    }
  }
}
