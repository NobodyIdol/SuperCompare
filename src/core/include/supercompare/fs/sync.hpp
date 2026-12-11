#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/types.hpp"

namespace sc::fs {

/// What the user asked to do with one entry.
///
/// `CopyToRight` means "left is the source": for a left-only file it creates the
/// file on the right, for a differing file it overwrites the right one.
enum class SyncAction : std::uint8_t {
  None,
  CopyToRight,
  CopyToLeft,
  DeleteLeft,
  DeleteRight,
};

/// One executable step, produced by plan_sync().
struct SyncOp {
  SyncAction action{SyncAction::None};
  std::string relPath;   // '/'-separated, relative to both roots
  bool overwrite{false}; // destination existed at plan time
  std::uint64_t size{0};
};

/// Why a mark never became an operation, or why one failed while running.
///
/// The engine reports a code, not a sentence: this library must not depend on Qt
/// and the language of the message is an interface concern. `detail` carries the
/// system's own words (`ec.message()`, a Win32 error number) untranslated, which
/// is what belongs in a log; the interface composes the two.
enum class SyncIssueCode : std::uint8_t {
  None,
  /// A directory was marked: the interface is expected to expand it first.
  DirectoryNotExpanded,
  LeftMissingForCopy,
  RightMissingForCopy,
  LeftMissingForDelete,
  RightMissingForDelete,
  SameRoots,
  CreateTargetDirectoryFailed,
  CopyFailed,
  ReplaceFailed,
  RecycleFailed,
  DeleteFailed,
  DeleteMissing,
};

/// Stable English name of an issue code, for logs and the command line. The
/// interface composes its own translated sentence; this never reaches a label.
[[nodiscard]] const char* sync_issue_name(SyncIssueCode code);

/// Why an entry could not be turned into an operation (directory mark, wrong
/// side, ...). These never reach execute_sync().
struct SyncPlanIssue {
  std::string relPath;
  SyncIssueCode code{SyncIssueCode::None};
  std::string detail;
};

struct SyncPlan {
  std::vector<SyncOp> ops;
  std::vector<SyncPlanIssue> issues;
  std::uint32_t created{0};
  std::uint32_t overwritten{0};
  std::uint32_t deleted{0};
};

struct SyncOptions {
  /// Windows: move deletions to the Recycle Bin instead of unlinking.
  bool useRecycleBin{true};
  /// Copy the source modification time onto the destination, so a follow-up
  /// comparison does not report the freshly synced files as newer.
  bool preserveTimestamps{true};
};

struct SyncItemResult {
  std::string relPath;
  SyncAction action{SyncAction::None};
  bool ok{false};
  /// Why it failed; `None` when `ok` is true.
  SyncIssueCode code{SyncIssueCode::None};
  std::string detail;
};

struct SyncReport {
  std::uint32_t created{0};
  std::uint32_t overwritten{0};
  std::uint32_t deleted{0};
  std::uint32_t failed{0};
  std::uint32_t cancelled{0};
  std::vector<SyncItemResult> failures;
  double elapsedMs{0.0};
};

struct ISyncProgress {
  virtual ~ISyncProgress() = default;
  virtual void on_progress([[maybe_unused]] std::uint32_t done,
                           [[maybe_unused]] std::uint32_t total) {}
  virtual bool is_cancelled() const { return false; }
};

/// Turns per-entry marks into a concrete plan. Pure: no file system access, so
/// the confirmation dialog shows exactly what execute_sync() will do.
///
/// Only regular files become operations. A directory mark is reported as an
/// issue - the UI is expected to expand a directory selection onto its
/// descendant files before marking.
SyncPlan plan_sync(const ScanResult& result, const std::vector<SyncAction>& marks);

/// Runs the plan. Never throws for per-item failures: they land in
/// SyncReport::failures and the remaining items still run.
SyncReport execute_sync(const std::filesystem::path& leftRoot,
                        const std::filesystem::path& rightRoot, const std::vector<SyncOp>& ops,
                        const SyncOptions& options, ISyncProgress& progress);

}  // namespace sc::fs
