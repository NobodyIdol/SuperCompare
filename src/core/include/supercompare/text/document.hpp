#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace sc::text {

/// Raw decoded text, for consumers that must not split on line breaks first
/// (CSV cells can contain quoted newlines).
struct DecodedFile {
  std::string text;
  bool converted_gb18030{false};
  bool truncated{false};
  bool binary{false};
};

/// Reads a file and normalises it to UTF-8: BOM stripped, GB18030 converted
/// when the bytes are not valid UTF-8, NUL sniffing for binary detection.
DecodedFile read_text_file(const std::filesystem::path& path,
                           std::uint64_t max_bytes = 256ull << 20);

/// A text file decoded to UTF-8 and split into lines.
///
/// The content is kept in one buffer and indexed by offset, so a 100 MB file
/// costs roughly its own size instead of one std::string per line.
class TextDocument {
 public:
  TextDocument() = default;

  /// Reads the file, strips a BOM, converts GB18030 when the bytes are not
  /// valid UTF-8, and records line boundaries. CRLF and lone CR both count as
  /// one line break, so files that differ only in line endings compare equal.
  ///
  /// Throws std::filesystem::filesystem_error when the file cannot be read.
  static TextDocument load(const std::filesystem::path& path,
                           std::uint64_t max_bytes = 256ull << 20);

  /// Builds a document from memory (clipboard, tests).
  static TextDocument from_text(std::string_view utf8);

  bool empty() const { return lines_.empty(); }
  std::size_t line_count() const { return lines_.size(); }

  /// Line text without its terminator.
  std::string_view line(std::uint32_t index) const;

  bool converted_gb18030() const { return converted_; }
  bool binary() const { return binary_; }
  bool truncated() const { return truncated_; }
  std::uint64_t byte_size() const { return original_size_; }

 private:
  std::string buffer_;
  struct Line {
    std::uint32_t offset{0};
    std::uint32_t length{0};
  };
  std::vector<Line> lines_;
  bool converted_{false};
  bool binary_{false};
  bool truncated_{false};
  std::uint64_t original_size_{0};
};

}  // namespace sc::text
