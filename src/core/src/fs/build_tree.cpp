#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "internal.hpp"

namespace sc::fs::detail {
namespace {

char fold_char(char c, bool ignore_case) {
  if (!ignore_case) {
    return c;
  }
  if (c >= 'A' && c <= 'Z') {
    return static_cast<char>(c - 'A' + 'a');
  }
  return c;
}

bool is_prefix(std::string_view candidate, std::string_view path, bool ignore_case) {
  if (candidate.empty()) {
    return true;
  }
  if (path.size() < candidate.size()) {
    return false;
  }
  for (std::size_t i = 0; i < candidate.size(); ++i) {
    if (fold_char(candidate[i], ignore_case) != fold_char(path[i], ignore_case)) {
      return false;
    }
  }
  return path.size() == candidate.size() || path[candidate.size()] == '/';
}

std::string_view leaf_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return slash == std::string_view::npos ? path : path.substr(slash + 1);
}

int rank_of(EntryStatus status) {
  switch (status) {
    case EntryStatus::Error:
      return 3;
    case EntryStatus::Different:
    case EntryStatus::LeftOnly:
    case EntryStatus::RightOnly:
      return 2;
    case EntryStatus::Newer:
    case EntryStatus::Older:
      return 1;
    default:
      return 0;
  }
}

bool terminal(EntryStatus status) {
  return status == EntryStatus::LeftOnly || status == EntryStatus::RightOnly ||
         status == EntryStatus::Error;
}

}  // namespace

ScanResult build_tree(std::vector<MergedRow> rows, const Enumerated& left, const Enumerated& right,
                      std::vector<ScanError> errors, double elapsed_ms) {
  std::vector<Entry> entries;
  entries.reserve(rows.size() + 1);
  PathArena arena;

  Entry root;
  root.kind = EntryKind::Directory;
  root.hasL = true;
  root.hasR = true;
  root.parent = kInvalidIndex;
  root.status = EntryStatus::Same;
  entries.push_back(root);

  struct Frame {
    std::uint32_t index;
    std::string_view path;
  };
  std::vector<Frame> stack;
  stack.push_back({0, std::string_view{}});

  for (const MergedRow& row : rows) {
    const bool has_left = row.leftIdx != kInvalidIndex;
    const bool has_right = row.rightIdx != kInvalidIndex;
    const std::string_view path = has_left ? left.path_of(left.records[row.leftIdx])
                                           : right.path_of(right.records[row.rightIdx]);

    while (stack.size() > 1 && !is_prefix(stack.back().path, path, true)) {
      stack.pop_back();
    }

    const std::string_view name = leaf_of(path);
    Entry entry;
    entry.nameOffset = arena.append(name);
    entry.nameLength = static_cast<std::uint32_t>(name.size());
    entry.parent = stack.back().index;
    entry.kind = row.kind;
    entry.status = row.status;
    entry.sizeMismatchWarning = row.sizeMismatchWarning;
    entry.hasL = has_left;
    entry.hasR = has_right;
    if (has_left) {
      entry.sizeL = left.records[row.leftIdx].size;
      entry.mtimeL = left.records[row.leftIdx].mtime;
    }
    if (has_right) {
      entry.sizeR = right.records[row.rightIdx].size;
      entry.mtimeR = right.records[row.rightIdx].mtime;
    }

    const std::uint32_t index = static_cast<std::uint32_t>(entries.size());
    entries.push_back(entry);

    if (row.kind == EntryKind::Directory) {
      stack.push_back({index, path});
    }
  }

  // Children are stored in one flat array; each entry keeps a [begin, count) range.
  std::vector<std::uint32_t> counts(entries.size(), 0);
  for (std::size_t i = 1; i < entries.size(); ++i) {
    counts[entries[i].parent]++;
  }
  std::vector<std::uint32_t> cursor(entries.size(), 0);
  std::uint32_t running = 0;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    entries[i].childBegin = running;
    entries[i].childCount = counts[i];
    cursor[i] = running;
    running += counts[i];
  }
  std::vector<std::uint32_t> child_indices(running);
  for (std::size_t i = 1; i < entries.size(); ++i) {
    child_indices[cursor[entries[i].parent]++] = static_cast<std::uint32_t>(i);
  }

  // Bottom-up aggregation: children always follow their parent in DFS order.
  for (std::size_t i = entries.size(); i-- > 1;) {
    Entry& child = entries[i];
    Entry& parent = entries[child.parent];
    if (parent.sizeMismatchWarning) {
      // already set
    } else if (child.sizeMismatchWarning) {
      parent.sizeMismatchWarning = true;
    }
    if (terminal(parent.status)) {
      continue;
    }
    const int child_rank = rank_of(child.status);
    if (child_rank > rank_of(parent.status)) {
      if (child_rank >= 2) {
        parent.status = child.status == EntryStatus::Error ? EntryStatus::Error : EntryStatus::Different;
      } else {
        parent.status = child.status;
      }
    }
  }

  Summary summary;
  for (std::size_t i = 1; i < entries.size(); ++i) {
    ++summary.total;
    switch (entries[i].status) {
      case EntryStatus::Same:
        ++summary.same;
        break;
      case EntryStatus::Different:
        ++summary.different;
        break;
      case EntryStatus::Newer:
        ++summary.newer;
        break;
      case EntryStatus::Older:
        ++summary.older;
        break;
      case EntryStatus::LeftOnly:
        ++summary.leftOnly;
        break;
      case EntryStatus::RightOnly:
        ++summary.rightOnly;
        break;
      case EntryStatus::Error:
        ++summary.error;
        break;
      case EntryStatus::Filtered:
        break;
    }
  }
  summary.elapsedMs = elapsed_ms;

  return ScanResult(std::move(entries), std::move(child_indices), std::move(arena), summary,
                    std::move(errors));
}

}  // namespace sc::fs::detail
