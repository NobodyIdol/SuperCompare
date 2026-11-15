#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "supercompare/fs/path_arena.hpp"
#include "supercompare/fs/types.hpp"

namespace sc::fs {

/// Immutable result of comparing two directory trees.
///
/// Entries are stored flat; the tree is expressed with index ranges into
/// child_indices(), so the model never stores pointers and vector growth cannot
/// invalidate anything.
class ScanResult {
 public:
  ScanResult() = default;
  ScanResult(std::vector<Entry> entries, std::vector<std::uint32_t> childIndices,
             PathArena arena, Summary summary, std::vector<ScanError> errors);

  bool empty() const { return entries_.empty(); }
  std::size_t size() const { return entries_.size(); }

  const Entry& at(std::size_t i) const { return entries_[i]; }

  /// Root entry index, or kInvalidIndex for an empty result.
  std::uint32_t root() const {
    return entries_.empty() ? kInvalidIndex : static_cast<std::uint32_t>(0);
  }

  std::string_view name_of(const Entry& e) const { return arena_.view(e.nameOffset, e.nameLength); }

  /// Children of an entry, as a contiguous slice of the child index array.
  const std::uint32_t* children_begin(const Entry& e) const {
    return childIndices_.data() + e.childBegin;
  }
  std::size_t children_count(const Entry& e) const { return e.childCount; }

  const Summary& summary() const { return summary_; }
  const std::vector<ScanError>& errors() const { return errors_; }

 private:
  std::vector<Entry> entries_;
  std::vector<std::uint32_t> childIndices_;
  PathArena arena_;
  Summary summary_;
  std::vector<ScanError> errors_;
};

}  // namespace sc::fs
