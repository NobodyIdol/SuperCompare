#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "supercompare/text/document.hpp"

namespace sc::text {

inline constexpr std::uint32_t kNoLine = 0xFFFFFFFFu;

enum class RowKind : std::uint8_t {
  Same,      // both sides, identical
  Changed,   // both sides, different content
  LeftOnly,  // deleted
  RightOnly, // added
};

/// One aligned row of the side-by-side view.
struct Row {
  std::uint32_t left{kNoLine};
  std::uint32_t right{kNoLine};
  RowKind kind{RowKind::Same};
};

struct TextDiff {
  std::vector<Row> rows;
  std::uint32_t added{0};
  std::uint32_t removed{0};
  std::uint32_t changed{0};
  /// True when a large region had no unique anchor lines and was reported as a
  /// wholesale replacement instead of being aligned line by line.
  bool approximate{false};

  std::size_t difference_count() const { return added + removed + changed; }
};

/// Line-oriented diff using patience anchors, with common prefix/suffix
/// trimming first. Independent of encoding: both documents are already UTF-8.
TextDiff diff(const TextDocument& left, const TextDocument& right);

/// Character-level difference inside one pair of lines, expressed as spans of
/// each string that are equal or changed. Computed lazily by the view for the
/// rows it is about to paint; a line-level diff alone is not enough to show
/// what changed inside a row.
struct Span {
  std::uint32_t start{0};
  std::uint32_t length{0};
  bool changed{false};
};

struct LineWordDiff {
  std::vector<Span> left;
  std::vector<Span> right;
};

/// Trims the common prefix and suffix of the two lines and reports the middle
/// as changed. That is enough to show what moved inside a row and stays O(n)
/// on pathological input.
LineWordDiff diff_words(std::string_view left, std::string_view right);

}  // namespace sc::text
