#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "supercompare/fs/scanner.hpp"
#include "supercompare/fs/sync.hpp"

namespace fs = std::filesystem;
using namespace sc::fs;

namespace {

struct TempTree {
  fs::path root;

  TempTree() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    root = fs::temp_directory_path() / ("sc-sync-" + std::to_string(stamp));
    fs::create_directories(root);
  }
  ~TempTree() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  TempTree(const TempTree&) = delete;
  TempTree& operator=(const TempTree&) = delete;

  fs::path operator/(std::string_view rel) const { return root / fs::path(std::string(rel)); }
};

void write_file(const fs::path& path, std::string_view content) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string read_file(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

struct SilentSink : IProgressSink {};

struct SilentSyncProgress : ISyncProgress {};

std::map<std::string, std::uint32_t> index_by_path(const ScanResult& result) {
  std::map<std::string, std::uint32_t> out;
  std::vector<std::pair<std::uint32_t, std::string>> stack;
  stack.emplace_back(result.root(), std::string{});
  while (!stack.empty()) {
    auto [index, prefix] = stack.back();
    stack.pop_back();
    const Entry& entry = result.at(index);
    const std::string full = prefix.empty()
                                 ? std::string(result.name_of(entry))
                                 : prefix + "/" + std::string(result.name_of(entry));
    if (index != result.root()) {
      out[full] = index;
    }
    for (std::size_t i = 0; i < result.children_count(entry); ++i) {
      stack.emplace_back(result.children_begin(entry)[i], full);
    }
  }
  return out;
}

ScanResult scan(const TempTree& left, const TempTree& right) {
  ScanOptions options;
  SilentSink sink;
  return compare(left.root, right.root, options, sink);
}

struct Fixture {
  TempTree left;
  TempTree right;
  ScanResult result;
  std::vector<SyncAction> marks;

  Fixture() {
    write_file(left / "only-left.txt", "left payload");
    write_file(left / "both.txt", "left version");
    write_file(right / "both.txt", "right version, longer");
    write_file(left / "same.txt", "identical");
    write_file(right / "same.txt", "identical");
    write_file(right / "only-right.txt", "right payload");
  }

  void prepare() {
    result = scan(left, right);
    marks.assign(result.size(), SyncAction::None);
  }

  std::uint32_t index_of(const std::string& path) { return index_by_path(result).at(path); }

  void mark(const std::string& path, SyncAction action) { marks[index_of(path)] = action; }
};

SyncOptions plain_options() {
  SyncOptions options;
  options.useRecycleBin = false;  // never touch the real Recycle Bin in tests
  options.preserveTimestamps = true;
  return options;
}

}  // namespace

TEST_CASE("plan turns marks into copy and delete operations", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("only-left.txt", SyncAction::CopyToRight);
  fixture.mark("both.txt", SyncAction::CopyToRight);
  fixture.mark("only-right.txt", SyncAction::DeleteRight);

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);

  REQUIRE(plan.ops.size() == 3);
  CHECK(plan.issues.empty());
  CHECK(plan.created == 1);
  CHECK(plan.overwritten == 1);
  CHECK(plan.deleted == 1);

  const auto& first = plan.ops.at(0);
  CHECK(first.relPath == "both.txt");
  CHECK(first.action == SyncAction::CopyToRight);
  CHECK(first.overwrite);
}

TEST_CASE("plan refuses a directory mark and wrong-side marks", "[sync]") {
  Fixture fixture;
  write_file(fixture.left / "dir/inner.txt", "x");
  fixture.prepare();

  fixture.mark("dir", SyncAction::CopyToRight);
  fixture.mark("only-right.txt", SyncAction::CopyToRight);  // no left source

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);
  CHECK(plan.ops.empty());
  CHECK(plan.issues.size() == 2);
}

TEST_CASE("execute copies a left-only file and preserves its timestamp", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("only-left.txt", SyncAction::CopyToRight);

  const auto stamp = fs::file_time_type::clock::now() - std::chrono::hours(5);
  fs::last_write_time(fixture.left / "only-left.txt", stamp);
  // NTFS stores 100 ns ticks, so the value that survives the write is what the
  // copy must reproduce - not the finer-grained value we asked for.
  const auto stored_stamp = fs::last_write_time(fixture.left / "only-left.txt");

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);
  SilentSyncProgress progress;
  const SyncReport report = execute_sync(fixture.left.root, fixture.right.root, plan.ops,
                                         plain_options(), progress);

  CHECK(report.created == 1);
  CHECK(report.failed == 0);
  CHECK(read_file(fixture.right / "only-left.txt") == "left payload");
  CHECK(fs::last_write_time(fixture.right / "only-left.txt") == stored_stamp);
}

TEST_CASE("execute overwrites a differing file", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("both.txt", SyncAction::CopyToRight);

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);
  SilentSyncProgress progress;
  const SyncReport report = execute_sync(fixture.left.root, fixture.right.root, plan.ops,
                                         plain_options(), progress);

  CHECK(report.overwritten == 1);
  CHECK(read_file(fixture.right / "both.txt") == "left version");
}

TEST_CASE("execute deletes and reports the count", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("only-right.txt", SyncAction::DeleteRight);

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);
  SilentSyncProgress progress;
  const SyncReport report = execute_sync(fixture.left.root, fixture.right.root, plan.ops,
                                         plain_options(), progress);

  CHECK(report.deleted == 1);
  CHECK_FALSE(fs::exists(fixture.right / "only-right.txt"));
}

TEST_CASE("a failing item does not abort the rest", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("only-left.txt", SyncAction::CopyToRight);
  fixture.mark("both.txt", SyncAction::CopyToRight);

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);

  // Remove the source of the first operation after planning.
  fs::remove(fixture.left / "only-left.txt");

  SilentSyncProgress progress;
  const SyncReport report = execute_sync(fixture.left.root, fixture.right.root, plan.ops,
                                         plain_options(), progress);

  CHECK(report.failed == 1);
  CHECK(report.failures.size() == 1);
  CHECK(report.overwritten == 1);  // both.txt still processed
  CHECK(read_file(fixture.right / "both.txt") == "left version");
}

TEST_CASE("syncing a folder onto itself is refused", "[sync]") {
  TempTree tree;
  write_file(tree / "a.txt", "x");
  ScanOptions options;
  SilentSink sink;
  ScanResult result = compare(tree.root, tree.root, options, sink);

  std::vector<SyncAction> marks(result.size(), SyncAction::None);
  marks[index_by_path(result).at("a.txt")] = SyncAction::DeleteRight;

  const SyncPlan plan = plan_sync(result, marks);
  SilentSyncProgress progress;
  const SyncReport report = execute_sync(tree.root, tree.root, plan.ops, plain_options(), progress);

  CHECK(report.failed == 1);
  CHECK(fs::exists(tree / "a.txt"));
}

TEST_CASE("cancelling stops execution", "[sync]") {
  Fixture fixture;
  fixture.prepare();
  fixture.mark("only-left.txt", SyncAction::CopyToRight);
  fixture.mark("both.txt", SyncAction::CopyToRight);

  const SyncPlan plan = plan_sync(fixture.result, fixture.marks);

  struct CancellingProgress : ISyncProgress {
    bool is_cancelled() const override { return true; }
  } cancelling;

  const SyncReport report = execute_sync(fixture.left.root, fixture.right.root, plan.ops,
                                         plain_options(), cancelling);
  CHECK(report.cancelled == 2);
  CHECK_FALSE(fs::exists(fixture.right / "only-left.txt"));
}
