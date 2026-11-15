#include <catch2/catch_test_macros.hpp>

#include "supercompare/fs/filter.hpp"

using sc::fs::PathFilter;
using sc::fs::PathRules;

namespace {

PathFilter make(std::vector<std::string> exclude, std::vector<std::string> include = {}) {
  PathRules rules;
  rules.exclude = std::move(exclude);
  rules.include = std::move(include);
  return PathFilter::compile(rules);
}

}  // namespace

TEST_CASE("bare name rules apply at any depth", "[filter]") {
  const PathFilter f = make({"*.tmp"});
  CHECK(f.excluded("a.tmp"));
  CHECK(f.excluded("deep/nested/b.tmp"));
  CHECK_FALSE(f.excluded("a.txt"));
}

TEST_CASE("directory rules match the directory and everything below", "[filter]") {
  const PathFilter f = make({"build/"});
  CHECK(f.excluded("build"));
  CHECK(f.excluded("build/out.exe"));
  CHECK(f.excluded("src/build/obj.o"));
  CHECK_FALSE(f.excluded("builder"));
  CHECK_FALSE(f.excluded("src/builddir/a"));
}

TEST_CASE("anchored patterns match the whole path", "[filter]") {
  const PathFilter f = make({"src/*.obj"});
  CHECK(f.excluded("src/main.obj"));
  CHECK_FALSE(f.excluded("src/sub/main.obj"));  // '*' does not cross '/'
  CHECK(f.excluded("src/sub/../main.obj") == false);
}

TEST_CASE("double star crosses separators", "[filter]") {
  const PathFilter f = make({"src/**/gen.c"});
  CHECK(f.excluded("src/gen.c"));
  CHECK(f.excluded("src/a/gen.c"));
  CHECK(f.excluded("src/a/b/gen.c"));
}

TEST_CASE("question mark matches one character", "[filter]") {
  const PathFilter f = make({"?.log"});
  CHECK(f.excluded("a.log"));
  CHECK_FALSE(f.excluded("ab.log"));
}

TEST_CASE("include set restricts everything when present", "[filter]") {
  const PathFilter f = make({}, {"*.csv"});
  CHECK(f.included("data.csv"));
  CHECK_FALSE(f.included("data.xlsx"));
  CHECK_FALSE(f.included("sub/x.bin"));
}

TEST_CASE("empty rules accept everything", "[filter]") {
  const PathFilter f = make({});
  CHECK(f.empty());
  CHECK(f.included("anything/at/all"));
  CHECK_FALSE(f.excluded("anything/at/all"));
}

TEST_CASE("backslashes in rules are normalized", "[filter]") {
  const PathFilter f = make({"node_modules\\"});
  CHECK(f.excluded("node_modules"));
  CHECK(f.excluded("app/node_modules/x.js"));
}
