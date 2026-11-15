#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "supercompare/fs/filter.hpp"
#include "supercompare/fs/path_arena.hpp"
#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/types.hpp"
#include "supercompare/util/progress.hpp"

namespace sc::fs::detail {

/// One enumerated file-system entry, before merging.
struct FileRecord {
  std::uint64_t pathOffset{0};       // into Enumerated::arena
  std::uint32_t pathLength{0};
  std::uint32_t nameOffsetInPath{0};
  std::uint32_t nameLength{0};
  std::uint64_t size{0};
  std::int64_t mtime{0};             // Unix nanoseconds, 0 = unavailable
  EntryKind kind{EntryKind::File};
  bool error{false};                 // directory could not be listed
};

/// All records of one side, sorted by path (segment order).
struct Enumerated {
  std::vector<FileRecord> records;
  PathArena arena;
  std::vector<ScanError> errors;

  std::string_view path_of(const FileRecord& r) const { return arena.view(r.pathOffset, r.pathLength); }
  std::string_view name_of(const FileRecord& r) const {
    return arena.view(r.pathOffset + r.nameOffsetInPath, r.nameLength);
  }
};

/// One aligned row produced by merging the two sides.
struct MergedRow {
  std::uint32_t leftIdx{kInvalidIndex};
  std::uint32_t rightIdx{kInvalidIndex};
  EntryStatus status{EntryStatus::Same};
  bool sizeMismatchWarning{false};
  EntryKind kind{EntryKind::File};
};

Enumerated enumerate_root(const std::filesystem::path& root, const ScanOptions& options,
                          const PathFilter& filter, IProgressSink& progress);

std::vector<MergedRow> merge_records(const Enumerated& left, const Enumerated& right,
                                     const std::filesystem::path& leftRoot,
                                     const std::filesystem::path& rightRoot,
                                     const ScanOptions& options);

ScanResult build_tree(std::vector<MergedRow> rows, const Enumerated& left, const Enumerated& right,
                      std::vector<ScanError> errors, double elapsed_ms);

}  // namespace sc::fs::detail
