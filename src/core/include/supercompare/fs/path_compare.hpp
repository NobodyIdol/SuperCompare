#pragma once

#include <string_view>

namespace sc::fs {

/// Compares two '/'-separated relative paths **segment by segment**.
///
/// A plain byte comparison is wrong here: '.' is 0x2E and '/' is 0x2F, so it
/// would sort "a.txt" before "a/b" and destroy the invariant that a directory's
/// children are contiguous after sorting - which the tree builder relies on.
///
/// Returns <0, 0, >0 like strcmp. Shorter segment wins when one is a prefix.
int path_compare(std::string_view a, std::string_view b, bool ignoreCase);

/// True when both paths denote the same entry under the given case rule.
bool path_equal(std::string_view a, std::string_view b, bool ignoreCase);

}  // namespace sc::fs
