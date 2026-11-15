#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "internal.hpp"
#include "supercompare/fs/path_compare.hpp"

namespace sc::fs::detail {
namespace {

std::filesystem::path join_utf8(const std::filesystem::path& root, std::string_view rel) {
  const std::u8string u(reinterpret_cast<const char8_t*>(rel.data()), rel.size());
  return root / std::filesystem::path(u);
}

bool files_equal(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::ifstream fa(a, std::ios::binary);
  std::ifstream fb(b, std::ios::binary);
  if (!fa || !fb) {
    return false;  // unreadable counts as different rather than silently equal
  }
  constexpr std::size_t kBuffer = 64 * 1024;
  std::vector<char> ba(kBuffer);
  std::vector<char> bb(kBuffer);
  for (;;) {
    fa.read(ba.data(), static_cast<std::streamsize>(kBuffer));
    fb.read(bb.data(), static_cast<std::streamsize>(kBuffer));
    const auto na = fa.gcount();
    const auto nb = fb.gcount();
    if (na != nb) {
      return false;
    }
    if (na == 0) {
      return true;
    }
    if (std::memcmp(ba.data(), bb.data(), static_cast<std::size_t>(na)) != 0) {
      return false;
    }
  }
}

EntryStatus compare_files(const FileRecord& l, const FileRecord& r, const ScanOptions& options,
                          std::string_view rel, const std::filesystem::path& leftRoot,
                          const std::filesystem::path& rightRoot, bool& sizeWarning) {
  const std::int64_t tolerance = options.mtimeToleranceSeconds * 1'000'000'000LL;

  if (options.mode == CompareMode::Content) {
    if (l.size != r.size) {
      return EntryStatus::Different;
    }
    return files_equal(join_utf8(leftRoot, rel), join_utf8(rightRoot, rel)) ? EntryStatus::Same
                                                                           : EntryStatus::Different;
  }

  if (options.mode == CompareMode::TimeOnly) {
    if (l.mtime != 0 && r.mtime != 0 && std::llabs(l.mtime - r.mtime) > tolerance) {
      return l.mtime > r.mtime ? EntryStatus::Newer : EntryStatus::Older;
    }
    sizeWarning = l.size != r.size;
    return EntryStatus::Same;
  }

  // Fast (default): size first, because it settles most cases without reading.
  if (l.size != r.size) {
    return EntryStatus::Different;
  }
  if (l.mtime != 0 && r.mtime != 0 && std::llabs(l.mtime - r.mtime) > tolerance) {
    return l.mtime > r.mtime ? EntryStatus::Newer : EntryStatus::Older;
  }
  return EntryStatus::Same;
}

}  // namespace

std::vector<MergedRow> merge_records(const Enumerated& left, const Enumerated& right,
                                     const std::filesystem::path& leftRoot,
                                     const std::filesystem::path& rightRoot,
                                     const ScanOptions& options) {
  std::vector<MergedRow> rows;
  rows.reserve(left.records.size() + right.records.size());

  std::size_t i = 0;
  std::size_t j = 0;
  while (i < left.records.size() || j < right.records.size()) {
    const FileRecord* l = i < left.records.size() ? &left.records[i] : nullptr;
    const FileRecord* r = j < right.records.size() ? &right.records[j] : nullptr;

    int order = 0;
    if (l == nullptr) {
      order = 1;
    } else if (r == nullptr) {
      order = -1;
    } else {
      order = path_compare(left.path_of(*l), right.path_of(*r), options.ignoreCase);
    }

    if (order < 0) {
      MergedRow row;
      row.leftIdx = static_cast<std::uint32_t>(i);
      row.kind = l->kind;
      row.status = l->error ? EntryStatus::Error : EntryStatus::LeftOnly;
      rows.push_back(row);
      ++i;
      continue;
    }
    if (order > 0) {
      MergedRow row;
      row.rightIdx = static_cast<std::uint32_t>(j);
      row.kind = r->kind;
      row.status = r->error ? EntryStatus::Error : EntryStatus::RightOnly;
      rows.push_back(row);
      ++j;
      continue;
    }

    MergedRow row;
    row.leftIdx = static_cast<std::uint32_t>(i);
    row.rightIdx = static_cast<std::uint32_t>(j);
    row.kind = l->kind;

    if (l->error || r->error) {
      row.status = EntryStatus::Error;
    } else if (l->kind != r->kind || (l->kind == EntryKind::Directory) != (r->kind == EntryKind::Directory)) {
      row.status = EntryStatus::Different;
    } else if (l->kind == EntryKind::Directory) {
      row.status = EntryStatus::Same;  // aggregated from children in build_tree
    } else if (l->kind == EntryKind::Symlink) {
      row.status = EntryStatus::Same;
    } else {
      row.status = compare_files(*l, *r, options, left.path_of(*l), leftRoot, rightRoot,
                                 row.sizeMismatchWarning);
    }

    rows.push_back(row);
    ++i;
    ++j;
  }

  return rows;
}

}  // namespace sc::fs::detail
