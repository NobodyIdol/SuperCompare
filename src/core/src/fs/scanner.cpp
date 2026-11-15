#include "supercompare/fs/scanner.hpp"

#include <chrono>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#include "internal.hpp"

namespace sc::fs {
namespace {

void require_directory(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) || ec) {
    throw std::filesystem::filesystem_error("path does not exist", path,
                                            std::make_error_code(std::errc::no_such_file_or_directory));
  }
  if (!std::filesystem::is_directory(path, ec) || ec) {
    throw std::filesystem::filesystem_error("path is not a directory", path,
                                            std::make_error_code(std::errc::not_a_directory));
  }
}

}  // namespace

ScanResult compare(const std::filesystem::path& left, const std::filesystem::path& right,
                   const ScanOptions& options, IProgressSink& progress) {
  const auto start = std::chrono::steady_clock::now();

  require_directory(left);
  require_directory(right);

  const PathFilter filter = PathFilter::compile(options.rules);

  detail::Enumerated left_side = detail::enumerate_root(left, options, filter, progress);
  detail::Enumerated right_side = detail::enumerate_root(right, options, filter, progress);

  std::vector<detail::MergedRow> rows =
      detail::merge_records(left_side, right_side, left, right, options);

  std::vector<ScanError> errors = std::move(left_side.errors);
  errors.insert(errors.end(), std::make_move_iterator(right_side.errors.begin()),
                std::make_move_iterator(right_side.errors.end()));

  const double elapsed_ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

  return detail::build_tree(std::move(rows), left_side, right_side, std::move(errors), elapsed_ms);
}

}  // namespace sc::fs
