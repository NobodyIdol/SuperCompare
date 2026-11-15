#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "supercompare/fs/scanner.hpp"

namespace fs = std::filesystem;
using namespace sc::fs;

namespace {

struct TempTree {
  fs::path root;

  TempTree() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    root = fs::temp_directory_path() / ("sc-test-" + std::to_string(stamp));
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

void set_mtime(const fs::path& path, fs::file_time_type time) { fs::last_write_time(path, time); }

struct SilentSink : IProgressSink {};

std::map<std::string, std::uint32_t> index_by_path(const ScanResult& result) {
  std::map<std::string, std::uint32_t> out;
  std::vector<std::pair<std::uint32_t, std::string>> stack;
  stack.emplace_back(result.root(), std::string{});
  while (!stack.empty()) {
    auto [index, prefix] = stack.back();
    stack.pop_back();
    const Entry& entry = result.at(index);
    const std::string full =
        prefix.empty() ? std::string(result.name_of(entry)) : prefix + "/" + std::string(result.name_of(entry));
    if (index != result.root()) {
      out[full] = index;
    }
    for (std::size_t i = 0; i < result.children_count(entry); ++i) {
      stack.emplace_back(result.children_begin(entry)[i], full);
    }
  }
  return out;
}

EntryStatus status_of(const ScanResult& result, const std::string& path) {
  const auto map = index_by_path(result);
  const auto it = map.find(path);
  REQUIRE(it != map.end());
  return result.at(it->second).status;
}

ScanResult run(const TempTree& left, const TempTree& right, CompareMode mode = CompareMode::Fast) {
  ScanOptions options;
  options.mode = mode;
  SilentSink sink;
  return compare(left.root, right.root, options, sink);
}

}  // namespace

TEST_CASE("identical trees are all Same", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "a.txt", "hello");
  write_file(right / "a.txt", "hello");
  fs::create_directories(left / "sub");
  fs::create_directories(right / "sub");

  const ScanResult result = run(left, right);
  CHECK(status_of(result, "a.txt") == EntryStatus::Same);
  CHECK(status_of(result, "sub") == EntryStatus::Same);
  CHECK(result.summary().different == 0);
  CHECK(result.summary().leftOnly == 0);
  CHECK(result.summary().rightOnly == 0);
}

TEST_CASE("orphans are reported per side", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "only-left.txt", "x");
  write_file(right / "only-right.txt", "y");

  const ScanResult result = run(left, right);
  CHECK(status_of(result, "only-left.txt") == EntryStatus::LeftOnly);
  CHECK(status_of(result, "only-right.txt") == EntryStatus::RightOnly);
  CHECK(result.summary().leftOnly == 1);
  CHECK(result.summary().rightOnly == 1);
}

TEST_CASE("size difference is Different without reading content", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "f.bin", "12345");
  write_file(right / "f.bin", "1234567");

  CHECK(status_of(run(left, right), "f.bin") == EntryStatus::Different);
}

TEST_CASE("same size and time is Same; a large time gap is Newer", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "same.txt", "abcd");
  write_file(right / "same.txt", "abcd");

  const auto now = fs::file_time_type::clock::now();
  set_mtime(left / "same.txt", now);
  set_mtime(right / "same.txt", now - std::chrono::seconds(10));

  CHECK(status_of(run(left, right), "same.txt") == EntryStatus::Newer);
}

TEST_CASE("a time gap within the tolerance stays Same", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "t.txt", "abcd");
  write_file(right / "t.txt", "abcd");

  const auto now = fs::file_time_type::clock::now();
  set_mtime(left / "t.txt", now);
  set_mtime(right / "t.txt", now - std::chrono::milliseconds(500));

  CHECK(status_of(run(left, right), "t.txt") == EntryStatus::Same);
}

TEST_CASE("file versus directory with the same name is Different", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "thing", "file");
  fs::create_directories(right / "thing");

  CHECK(status_of(run(left, right), "thing") == EntryStatus::Different);
}

TEST_CASE("nested directories keep their structure", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "a/b/c/deep.txt", "same");
  write_file(right / "a/b/c/deep.txt", "same");
  write_file(left / "a/b/left.txt", "x");

  const ScanResult result = run(left, right);
  CHECK(status_of(result, "a/b/c/deep.txt") == EntryStatus::Same);
  CHECK(status_of(result, "a/b/left.txt") == EntryStatus::LeftOnly);
  // The parent must surface the difference below it.
  CHECK(status_of(result, "a") == EntryStatus::Different);
  CHECK(status_of(result, "a/b") == EntryStatus::Different);
  CHECK(status_of(result, "a/b/c") == EntryStatus::Same);
}

TEST_CASE("exclude rules prune the subtree", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "keep.txt", "a");
  write_file(right / "keep.txt", "a");
  write_file(left / "node_modules/x.js", "x");
  write_file(right / "node_modules/x.js", "y");

  ScanOptions options;
  options.rules.exclude.push_back("node_modules/");
  SilentSink sink;
  const ScanResult result = compare(left.root, right.root, options, sink);

  CHECK(index_by_path(result).count("node_modules") == 0);
  CHECK(status_of(result, "keep.txt") == EntryStatus::Same);
}

TEST_CASE("TimeOnly mode ignores size but flags it", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "f.txt", "abc");
  write_file(right / "f.txt", "abcdef");

  const auto now = fs::file_time_type::clock::now();
  set_mtime(left / "f.txt", now);
  set_mtime(right / "f.txt", now);

  const ScanResult result = run(left, right, CompareMode::TimeOnly);
  const auto map = index_by_path(result);
  const auto& entry = result.at(map.at("f.txt"));
  CHECK(entry.status == EntryStatus::Same);
  CHECK(entry.sizeMismatchWarning);
}

TEST_CASE("Content mode catches same-size differences", "[scan]") {
  TempTree left;
  TempTree right;
  write_file(left / "f.txt", "abc");
  write_file(right / "f.txt", "abd");

  const auto now = fs::file_time_type::clock::now();
  set_mtime(left / "f.txt", now);
  set_mtime(right / "f.txt", now);

  CHECK(status_of(run(left, right, CompareMode::Content), "f.txt") == EntryStatus::Different);
  CHECK(status_of(run(left, right), "f.txt") == EntryStatus::Same);
}

TEST_CASE("a missing root throws instead of returning an empty result", "[scan]") {
  TempTree left;
  TempTree right;
  ScanOptions options;
  SilentSink sink;
  const fs::path missing = left.root / "does-not-exist";
  CHECK_THROWS_AS(compare(missing, right.root, options, sink), fs::filesystem_error);
}
