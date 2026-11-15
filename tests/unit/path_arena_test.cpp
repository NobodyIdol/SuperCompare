#include <catch2/catch_test_macros.hpp>

#include <string>

#include "supercompare/fs/path_arena.hpp"

using sc::fs::PathArena;

TEST_CASE("append and view round-trip", "[arena]") {
  PathArena arena;
  const auto a = arena.append("hello");
  const auto b = arena.append("world");
  CHECK(arena.view(a, 5) == "hello");
  CHECK(arena.view(b, 5) == "world");
  CHECK(a != b);
}

TEST_CASE("offsets survive growth across chunks", "[arena]") {
  PathArena arena;
  const std::string filler(64 * 1024, 'x');
  std::vector<std::uint64_t> offsets;
  // Enough data to force several 4 MB chunks.
  for (int i = 0; i < 80; ++i) {
    offsets.push_back(arena.append(filler));
  }
  const auto last = arena.append("tail");
  for (const auto offset : offsets) {
    CHECK(arena.view(offset, filler.size()) == filler);
  }
  CHECK(arena.view(last, 4) == "tail");
}

TEST_CASE("empty string is addressable", "[arena]") {
  PathArena arena;
  const auto offset = arena.append("");
  CHECK(arena.view(offset, 0).empty());
}

TEST_CASE("moved arena keeps its contents valid", "[arena]") {
  PathArena arena;
  const auto offset = arena.append("before-move");
  PathArena moved = std::move(arena);
  CHECK(moved.view(offset, 11) == "before-move");
}
