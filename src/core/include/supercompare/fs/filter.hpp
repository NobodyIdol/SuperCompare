#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "supercompare/fs/types.hpp"

namespace sc::fs {

/// Compiled include/exclude matcher.
///
/// Glob grammar (v1):
///   *    any run of characters except '/'
///   **   any run of characters including '/'
///   ?    exactly one character except '/'
/// A rule ending in '/' matches the directory and everything below it.
class PathFilter {
 public:
  PathFilter() = default;

  /// Compiles the rules once; matching does not re-parse globs.
  static PathFilter compile(const PathRules& rules);

  /// True when the path should be skipped (and pruned, if it is a directory).
  bool excluded(std::string_view path) const;

  /// True when the path passes the include set (always true when empty).
  bool included(std::string_view path) const;

  bool empty() const { return exclude_.empty() && include_.empty(); }

 private:
  struct Rule {
    std::string pattern;
    bool directoryOnly{false};
  };

  static bool matches(const Rule& rule, std::string_view path);

  std::vector<Rule> exclude_;
  std::vector<Rule> include_;
};

}  // namespace sc::fs
