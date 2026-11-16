#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "supercompare/text/diff.hpp"
#include "supercompare/text/document.hpp"

using namespace sc::text;

namespace {

TextDiff diff_text(std::string_view left, std::string_view right) {
  return diff(TextDocument::from_text(left), TextDocument::from_text(right));
}

std::size_t count_kind(const TextDiff& result, RowKind kind) {
  std::size_t n = 0;
  for (const auto& row : result.rows) {
    if (row.kind == kind) {
      ++n;
    }
  }
  return n;
}

}  // namespace

TEST_CASE("line splitting handles LF, CRLF and lone CR", "[text]") {
  CHECK(TextDocument::from_text("a\nb\nc").line_count() == 3);
  CHECK(TextDocument::from_text("a\r\nb\r\n").line_count() == 2);
  CHECK(TextDocument::from_text("a\rb").line_count() == 2);
  CHECK(TextDocument::from_text("a\n").line_count() == 1);
  CHECK(TextDocument::from_text("").line_count() == 0);
}

TEST_CASE("line text excludes the terminator", "[text]") {
  const TextDocument doc = TextDocument::from_text("alpha\r\nbeta\n");
  REQUIRE(doc.line_count() == 2);
  CHECK(doc.line(0) == "alpha");
  CHECK(doc.line(1) == "beta");
}

TEST_CASE("a BOM is stripped", "[text]") {
  const TextDocument doc = TextDocument::from_text("\xEF\xBB\xBFhello");
  REQUIRE(doc.line_count() == 1);
  CHECK(doc.line(0) == "hello");
}

TEST_CASE("NUL bytes mark the document as binary", "[text]") {
  CHECK(TextDocument::from_text(std::string("ab\0cd", 5)).binary());
  CHECK_FALSE(TextDocument::from_text("plain text").binary());
}

TEST_CASE("identical documents produce only Same rows", "[text]") {
  const TextDiff result = diff_text("a\nb\nc\n", "a\nb\nc\n");
  CHECK(result.rows.size() == 3);
  CHECK(result.changed == 0);
  CHECK(result.added == 0);
  CHECK(result.removed == 0);
  CHECK(count_kind(result, RowKind::Same) == 3);
}

TEST_CASE("a line ending difference is not a content difference", "[text]") {
  const TextDiff result = diff_text("a\r\nb\r\n", "a\nb\n");
  CHECK(result.changed == 0);
  CHECK(result.added == 0);
  CHECK(result.removed == 0);
}

TEST_CASE("added and removed lines are reported separately", "[text]") {
  const TextDiff added = diff_text("a\n", "a\nb\n");
  CHECK(added.added == 1);
  CHECK(added.removed == 0);
  CHECK(count_kind(added, RowKind::RightOnly) == 1);

  const TextDiff removed = diff_text("a\nb\n", "a\n");
  CHECK(removed.removed == 1);
  CHECK(removed.added == 0);
  CHECK(count_kind(removed, RowKind::LeftOnly) == 1);
}

TEST_CASE("a modified line is paired as Changed", "[text]") {
  const TextDiff result = diff_text("keep\nold value\nkeep2\n", "keep\nnew value\nkeep2\n");
  CHECK(result.changed == 1);
  CHECK(result.added == 0);
  CHECK(result.removed == 0);
  const auto& row = result.rows.at(1);
  CHECK(row.kind == RowKind::Changed);
  CHECK(row.left == 1);
  CHECK(row.right == 1);
}

TEST_CASE("insertion in the middle keeps the surrounding anchors aligned", "[text]") {
  const TextDiff result = diff_text("a\nb\nc\nd\n", "a\nb\nx\nc\nd\n");
  CHECK(result.added == 1);
  CHECK(result.changed == 0);
  CHECK(result.removed == 0);
  // a b x c d
  REQUIRE(result.rows.size() == 5);
  CHECK(result.rows[2].kind == RowKind::RightOnly);
  CHECK(result.rows[2].right == 2);
  CHECK(result.rows[3].left == 2);
  CHECK(result.rows[3].right == 3);
}

TEST_CASE("word diff marks only the changed middle", "[text]") {
  const LineWordDiff words = diff_words("prefixAAA suffix", "prefixBBB suffix");
  REQUIRE(words.left.size() == 3);
  CHECK(words.left[0].changed == false);
  CHECK(words.left[1].changed == true);
  CHECK(words.left[1].length == 3);
  CHECK(words.left[2].changed == false);

  CHECK(words.right[1].length == 3);
  CHECK(words.left[1].start == 6);
}

TEST_CASE("equal lines have no changed spans", "[text]") {
  const LineWordDiff words = diff_words("same", "same");
  CHECK(words.left.empty());
  CHECK(words.right.empty());
}

#ifdef _WIN32
TEST_CASE("GB18030 text is converted to UTF-8", "[text]") {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / ("sc-gbk-" + std::to_string(stamp) + ".txt");

  // "中文" encoded as GB18030.
  const char bytes[] = {static_cast<char>(0xD6), static_cast<char>(0xD0),
                        static_cast<char>(0xCE), static_cast<char>(0xC4)};
  {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes, sizeof(bytes));
  }

  const TextDocument doc = TextDocument::load(path);
  std::error_code ec;
  std::filesystem::remove(path, ec);

  CHECK(doc.converted_gb18030());
  REQUIRE(doc.line_count() == 1);
  CHECK(doc.line(0) == "中文");
}
#endif
