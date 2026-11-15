#pragma once

#include <filesystem>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/types.hpp"
#include "supercompare/util/progress.hpp"

namespace sc::fs {

/// Compares two directory trees. Blocking call - run it off the GUI thread.
///
/// Throws std::filesystem::filesystem_error when a root path is unusable;
/// per-entry failures (permissions, long paths) are recorded as Error entries
/// and do not abort the scan.
ScanResult compare(const std::filesystem::path& left, const std::filesystem::path& right,
                   const ScanOptions& options, IProgressSink& progress);

}  // namespace sc::fs
