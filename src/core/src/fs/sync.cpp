#include "supercompare/fs/sync.hpp"

#include <chrono>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shellapi.h>
#endif

namespace sc::fs {
namespace {

std::filesystem::path join_utf8(const std::filesystem::path& root, std::string_view rel) {
  const std::u8string u(reinterpret_cast<const char8_t*>(rel.data()), rel.size());
  return root / std::filesystem::path(u);
}

std::string path_of(const ScanResult& result, std::uint32_t index) {
  std::string out;
  while (index != result.root() && index != kInvalidIndex) {
    const Entry& entry = result.at(index);
    const std::string name(result.name_of(entry));
    out = out.empty() ? name : name + "/" + out;
    index = entry.parent;
  }
  return out;
}

/// Copies through a temporary file in the destination directory, then swaps it
/// into place. A half-written file never appears under the real name, and an
/// existing destination is replaced atomically.
bool copy_file_durable(const std::filesystem::path& source, const std::filesystem::path& destination,
                       bool preserve_timestamps, std::string& error) {
  std::error_code ec;
  std::filesystem::create_directories(destination.parent_path(), ec);
  if (ec) {
    error = "无法创建目标目录: " + ec.message();
    return false;
  }

  std::filesystem::path temporary = destination;
  temporary += ".sc-tmp";

  std::filesystem::copy_file(source, temporary, std::filesystem::copy_options::overwrite_existing, ec);
  if (ec) {
    error = "复制失败: " + ec.message();
    std::filesystem::remove(temporary, ec);
    return false;
  }

  if (preserve_timestamps) {
    std::error_code time_ec;
    const auto stamp = std::filesystem::last_write_time(source, time_ec);
    if (!time_ec) {
      std::filesystem::last_write_time(temporary, stamp, time_ec);
    }
  }

  std::error_code rename_ec;
  std::filesystem::rename(temporary, destination, rename_ec);
  if (!rename_ec) {
    return true;
  }

#ifdef _WIN32
  if (::MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING) != 0) {
    return true;
  }
  error = "替换目标文件失败: " + std::to_string(::GetLastError());
#else
  error = "替换目标文件失败: " + rename_ec.message();
#endif
  std::filesystem::remove(temporary, ec);
  return false;
}

#ifdef _WIN32
bool recycle(const std::filesystem::path& target, std::string& error) {
  // SHFileOperation wants a double-null terminated list of absolute paths.
  std::wstring path = std::filesystem::absolute(target).wstring();
  path.push_back(L'\0');
  path.push_back(L'\0');

  SHFILEOPSTRUCTW operation{};
  operation.wFunc = FO_DELETE;
  operation.pFrom = path.c_str();
  operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;

  const int code = ::SHFileOperationW(&operation);
  if (code == 0 && operation.fAnyOperationsAborted == FALSE) {
    return true;
  }
  error = "移入回收站失败 (code " + std::to_string(code) + ")";
  return false;
}
#endif

bool remove_file(const std::filesystem::path& target, bool use_recycle_bin, std::string& error) {
#ifdef _WIN32
  if (use_recycle_bin) {
    return recycle(target, error);
  }
#else
  (void)use_recycle_bin;
#endif
  std::error_code ec;
  if (!std::filesystem::remove(target, ec)) {
    error = ec ? "删除失败: " + ec.message() : "删除失败: 文件不存在";
    return false;
  }
  return true;
}

bool same_root(const std::filesystem::path& left, const std::filesystem::path& right) {
  std::error_code ec;
  return std::filesystem::equivalent(left, right, ec) && !ec;
}

}  // namespace

SyncPlan plan_sync(const ScanResult& result, const std::vector<SyncAction>& marks) {
  SyncPlan plan;
  if (result.empty()) {
    return plan;
  }

  for (std::size_t i = 1; i < result.size(); ++i) {
    if (i >= marks.size() || marks[i] == SyncAction::None) {
      continue;
    }
    const Entry& entry = result.at(i);
    const std::string path = path_of(result, static_cast<std::uint32_t>(i));

    if (entry.kind == EntryKind::Directory) {
      plan.issues.push_back({path, "目录需要先展开为其中的文件"});
      continue;
    }

    SyncOp op;
    op.action = marks[i];
    op.relPath = path;
    op.size = entry.hasL ? entry.sizeL : entry.sizeR;

    switch (op.action) {
      case SyncAction::CopyToRight:
        if (!entry.hasL) {
          plan.issues.push_back({path, "左侧不存在，无法复制到右侧"});
          continue;
        }
        op.overwrite = entry.hasR;
        if (entry.hasR) {
          ++plan.overwritten;
        } else {
          ++plan.created;
        }
        break;
      case SyncAction::CopyToLeft:
        if (!entry.hasR) {
          plan.issues.push_back({path, "右侧不存在，无法复制到左侧"});
          continue;
        }
        op.overwrite = entry.hasL;
        if (entry.hasL) {
          ++plan.overwritten;
        } else {
          ++plan.created;
        }
        break;
      case SyncAction::DeleteLeft:
        if (!entry.hasL) {
          plan.issues.push_back({path, "左侧不存在，无法删除"});
          continue;
        }
        ++plan.deleted;
        break;
      case SyncAction::DeleteRight:
        if (!entry.hasR) {
          plan.issues.push_back({path, "右侧不存在，无法删除"});
          continue;
        }
        ++plan.deleted;
        break;
      case SyncAction::None:
        continue;
    }

    plan.ops.push_back(std::move(op));
  }

  return plan;
}

SyncReport execute_sync(const std::filesystem::path& leftRoot,
                        const std::filesystem::path& rightRoot, const std::vector<SyncOp>& ops,
                        const SyncOptions& options, ISyncProgress& progress) {
  const auto start = std::chrono::steady_clock::now();
  SyncReport report;

  const std::uint32_t total = static_cast<std::uint32_t>(ops.size());
  std::uint32_t done = 0;

  const bool refuse = same_root(leftRoot, rightRoot);

  for (const SyncOp& op : ops) {
    if (progress.is_cancelled()) {
      report.cancelled = total - done;
      break;
    }

    SyncItemResult item;
    item.relPath = op.relPath;
    item.action = op.action;

    if (refuse) {
      item.ok = false;
      item.message = "左右目录相同，已拒绝执行";
      ++report.failed;
      report.failures.push_back(std::move(item));
      ++done;
      continue;
    }

    std::string error;
    bool ok = false;

    switch (op.action) {
      case SyncAction::CopyToRight:
        ok = copy_file_durable(join_utf8(leftRoot, op.relPath), join_utf8(rightRoot, op.relPath),
                               options.preserveTimestamps, error);
        if (ok) {
          if (op.overwrite) {
            ++report.overwritten;
          } else {
            ++report.created;
          }
        }
        break;
      case SyncAction::CopyToLeft:
        ok = copy_file_durable(join_utf8(rightRoot, op.relPath), join_utf8(leftRoot, op.relPath),
                               options.preserveTimestamps, error);
        if (ok) {
          if (op.overwrite) {
            ++report.overwritten;
          } else {
            ++report.created;
          }
        }
        break;
      case SyncAction::DeleteLeft:
        ok = remove_file(join_utf8(leftRoot, op.relPath), options.useRecycleBin, error);
        if (ok) {
          ++report.deleted;
        }
        break;
      case SyncAction::DeleteRight:
        ok = remove_file(join_utf8(rightRoot, op.relPath), options.useRecycleBin, error);
        if (ok) {
          ++report.deleted;
        }
        break;
      case SyncAction::None:
        ++done;
        continue;
    }

    if (!ok) {
      item.ok = false;
      item.message = error;
      ++report.failed;
      report.failures.push_back(std::move(item));
    }

    ++done;
    progress.on_progress(done, total);
  }

  report.elapsedMs =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  return report;
}

}  // namespace sc::fs
