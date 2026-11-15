#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sc::fs {

inline constexpr std::uint32_t kInvalidIndex = 0xFFFFFFFFu;

enum class EntryStatus : std::uint8_t {
  Same,       // both sides present and considered equal
  Different,  // content differs (size or type mismatch)
  Newer,      // same size, left is newer
  Older,      // same size, right is newer
  LeftOnly,   // only present on the left
  RightOnly,  // only present on the right
  Filtered,   // excluded by rules (not part of the tree by default)
  Error,      // could not be read
};

enum class EntryKind : std::uint8_t { File, Directory, Symlink, Other };

/// How aggressively two same-named files are compared.
enum class CompareMode : std::uint8_t {
  Fast,      // size + mtime only (default)
  TimeOnly,  // mtime only; size differences are shown as a warning, not a diff
  Content,   // read both files and compare bytes when size matches
};

/// Include/exclude rules, applied while enumerating so whole subtrees are pruned.
struct PathRules {
  std::vector<std::string> include;  // empty = everything
  std::vector<std::string> exclude;
};

struct ScanOptions {
  CompareMode mode{CompareMode::Fast};
  std::size_t threads{0};                 // 0 = automatic
  bool followSymlinks{false};
  bool ignoreCase{true};                  // Windows file systems are case-insensitive
  std::int64_t mtimeToleranceSeconds{2};  // FAT/exFAT store 2 s resolution
  PathRules rules;
};

/// One row of the result tree. `childBegin/childCount` index into
/// ScanResult::child_indices(), keeping the model free of pointer chasing.
struct Entry {
  std::uint64_t nameOffset{0};  // offset into the result's path arena
  std::uint32_t nameLength{0};
  std::uint32_t parent{kInvalidIndex};
  std::uint32_t childBegin{0};
  std::uint32_t childCount{0};
  std::uint64_t sizeL{0};
  std::uint64_t sizeR{0};
  std::int64_t mtimeL{0};  // Unix nanoseconds, 0 when unavailable
  std::int64_t mtimeR{0};
  EntryStatus status{EntryStatus::Same};
  EntryKind kind{EntryKind::File};
  bool hasL{false};
  bool hasR{false};
  bool sizeMismatchWarning{false};  // TimeOnly mode: sizes differ but times match
};

struct Summary {
  std::uint32_t total{0};
  std::uint32_t same{0};
  std::uint32_t different{0};
  std::uint32_t newer{0};
  std::uint32_t older{0};
  std::uint32_t leftOnly{0};
  std::uint32_t rightOnly{0};
  std::uint32_t error{0};
  double elapsedMs{0.0};
};

struct ScanError {
  std::string path;
  std::uint32_t code{0};
};

}  // namespace sc::fs
