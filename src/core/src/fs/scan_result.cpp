#include "supercompare/fs/scan_result.hpp"

#include <utility>

namespace sc::fs {

ScanResult::ScanResult(std::vector<Entry> entries, std::vector<std::uint32_t> child_indices,
                       PathArena arena, Summary summary, std::vector<ScanError> errors)
    : entries_(std::move(entries)),
      childIndices_(std::move(child_indices)),
      arena_(std::move(arena)),
      summary_(summary),
      errors_(std::move(errors)) {}

}  // namespace sc::fs
