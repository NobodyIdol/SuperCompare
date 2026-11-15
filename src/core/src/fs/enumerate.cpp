#include <algorithm>
#include <chrono>
#include <string_view>
#include <system_error>
#include <vector>

#include "internal.hpp"
#include "supercompare/fs/path_compare.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <filesystem>
#endif

namespace sc::fs::detail {
namespace {

constexpr std::int64_t kProgressBatch = 4096;
constexpr int kMaxDepth = 64;

std::string leaf_of(std::string_view path) {
  const std::size_t slash = path.rfind('/');
  return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

}  // namespace

#ifdef _WIN32

std::wstring to_long_path(const std::wstring& raw) {
  std::error_code ec;
  std::wstring absolute = std::filesystem::absolute(raw, ec).wstring();
  if (ec) {
    absolute = raw;
  }
  if (absolute.rfind(L"\\\\?\\", 0) == 0) {
    return absolute;
  }
  if (absolute.rfind(L"\\\\", 0) == 0) {
    return L"\\\\?\\UNC\\" + absolute.substr(2);
  }
  return L"\\\\?\\" + absolute;
}

std::string wide_to_utf8(const std::wstring& value) {
  if (value.empty()) {
    return {};
  }
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0, nullptr, nullptr);
  std::string out(static_cast<std::size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::int64_t filetime_to_unix_ns(const FILETIME& ft) {
  ULARGE_INTEGER value{};
  value.LowPart = ft.dwLowDateTime;
  value.HighPart = ft.dwHighDateTime;
  if (value.QuadPart == 0) {
    return 0;
  }
  constexpr std::int64_t kEpochDelta = 116444736000000000LL;  // 1601 -> 1970 in 100ns
  return (static_cast<std::int64_t>(value.QuadPart) - kEpochDelta) * 100LL;
}

Enumerated enumerate_root(const std::filesystem::path& root, const ScanOptions& options,
                          const PathFilter& filter, IProgressSink& progress) {
  Enumerated result;

  struct PendingDir {
    std::wstring abs;
    std::string rel;
    std::uint32_t record{kInvalidIndex};
    int depth{0};
  };

  std::vector<PendingDir> stack;
  stack.push_back({to_long_path(root.wstring()), std::string{}, kInvalidIndex, 0});

  std::uint64_t seen = 0;
  while (!stack.empty()) {
    if (progress.is_cancelled()) {
      break;
    }
    const PendingDir dir = std::move(stack.back());
    stack.pop_back();

    WIN32_FIND_DATAW data{};
    const std::wstring pattern = dir.abs + L"\\*";
    HANDLE handle = ::FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data,
                                       FindExSearchNameMatch, nullptr,
                                       FIND_FIRST_EX_LARGE_FETCH);
    if (handle == INVALID_HANDLE_VALUE) {
      if (dir.record != kInvalidIndex) {
        result.records[dir.record].error = true;
      }
      result.errors.push_back({dir.rel, static_cast<std::uint32_t>(::GetLastError())});
      continue;
    }

    do {
      const std::wstring_view name{data.cFileName};
      if (name == L"." || name == L"..") {
        continue;
      }

      const std::string child_rel =
          dir.rel.empty() ? wide_to_utf8(data.cFileName) : dir.rel + "/" + wide_to_utf8(data.cFileName);
      if (filter.excluded(child_rel) || !filter.included(child_rel)) {
        continue;
      }

      const bool is_dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
      const bool is_reparse = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

      FileRecord record;
      record.pathOffset = result.arena.append(child_rel);
      record.pathLength = static_cast<std::uint32_t>(child_rel.size());
      const std::string name_utf8 = leaf_of(child_rel);
      record.nameOffsetInPath = static_cast<std::uint32_t>(child_rel.size() - name_utf8.size());
      record.nameLength = static_cast<std::uint32_t>(name_utf8.size());
      record.mtime = filetime_to_unix_ns(data.ftLastWriteTime);
      record.kind = is_reparse ? EntryKind::Symlink : (is_dir ? EntryKind::Directory : EntryKind::File);
      record.size = is_dir ? 0
                           : (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) |
                                 static_cast<std::uint64_t>(data.nFileSizeLow);
      const std::uint32_t record_index = static_cast<std::uint32_t>(result.records.size());
      result.records.push_back(record);

      const bool recurse = is_dir && (!is_reparse || options.followSymlinks);
      if (recurse && dir.depth + 1 < kMaxDepth) {
        stack.push_back({dir.abs + L"\\" + data.cFileName, child_rel, record_index, dir.depth + 1});
      }

      if (++seen % kProgressBatch == 0) {
        progress.on_progress(seen);
      }
    } while (::FindNextFileW(handle, &data));

    ::FindClose(handle);
  }

  const bool ignore_case = options.ignoreCase;
  PathArena& arena = result.arena;
  std::sort(result.records.begin(), result.records.end(),
            [&arena, ignore_case](const FileRecord& a, const FileRecord& b) {
              return path_compare(arena.view(a.pathOffset, a.pathLength),
                                  arena.view(b.pathOffset, b.pathLength), ignore_case) < 0;
            });
  return result;
}

#else  // !_WIN32

Enumerated enumerate_root(const std::filesystem::path& root, const ScanOptions& options,
                          const PathFilter& filter, IProgressSink& progress) {
  Enumerated result;
  std::vector<std::pair<std::filesystem::path, std::string>> stack;
  stack.emplace_back(root, std::string{});

  std::uint64_t seen = 0;
  while (!stack.empty()) {
    if (progress.is_cancelled()) {
      break;
    }
    auto [abs, rel] = stack.back();
    stack.pop_back();

    std::error_code ec;
    std::filesystem::directory_iterator it(abs, std::filesystem::directory_options::skip_permission_denied, ec);
    if (ec) {
      result.errors.push_back({rel, static_cast<std::uint32_t>(ec.value())});
      continue;
    }

    for (const auto& entry : it) {
      const std::string name = entry.path().filename().string();
      const std::string child_rel = rel.empty() ? name : rel + "/" + name;
      if (filter.excluded(child_rel) || !filter.included(child_rel)) {
        continue;
      }

      std::error_code kind_ec;
      const auto status = entry.symlink_status(kind_ec);
      if (kind_ec) {
        continue;
      }

      FileRecord record;
      record.pathOffset = result.arena.append(child_rel);
      record.pathLength = static_cast<std::uint32_t>(child_rel.size());
      record.nameOffsetInPath = static_cast<std::uint32_t>(child_rel.size() - name.size());
      record.nameLength = static_cast<std::uint32_t>(name.size());

      std::error_code time_ec;
      const auto mtime = std::filesystem::last_write_time(entry.path(), time_ec);
      if (!time_ec) {
        record.mtime = std::chrono::duration_cast<std::chrono::nanoseconds>(mtime.time_since_epoch()).count();
      }

      if (std::filesystem::is_symlink(status)) {
        record.kind = EntryKind::Symlink;
      } else if (std::filesystem::is_directory(status)) {
        record.kind = EntryKind::Directory;
        if (!options.followSymlinks) {
          // still record the directory, but do not descend into symlinked dirs
        }
      } else {
        record.kind = EntryKind::File;
        std::error_code size_ec;
        record.size = std::filesystem::file_size(entry.path(), size_ec);
      }

      result.records.push_back(record);

      if (record.kind == EntryKind::Directory) {
        stack.emplace_back(entry.path(), child_rel);
      }

      if (++seen % kProgressBatch == 0) {
        progress.on_progress(seen);
      }
    }
  }

  const bool ignore_case = options.ignoreCase;
  PathArena& arena = result.arena;
  std::sort(result.records.begin(), result.records.end(),
            [&arena, ignore_case](const FileRecord& a, const FileRecord& b) {
              return path_compare(arena.view(a.pathOffset, a.pathLength),
                                  arena.view(b.pathOffset, b.pathLength), ignore_case) < 0;
            });
  return result;
}

#endif

}  // namespace sc::fs::detail
