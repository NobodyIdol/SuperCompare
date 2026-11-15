#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace sc::fs {

/// Chunked string pool for entry names.
///
/// Offsets stay valid while paths are appended, which pointers would not: the
/// chunk table itself moves when it grows. Chunks are 4 MB so a pool holding
/// a million paths never reallocates and copies the whole buffer.
class PathArena {
 public:
  static constexpr std::size_t kChunkSize = 4u << 20;

  PathArena() = default;
  PathArena(const PathArena&) = delete;
  PathArena& operator=(const PathArena&) = delete;
  PathArena(PathArena&&) noexcept = default;
  PathArena& operator=(PathArena&&) noexcept = default;

  /// Appends a string and returns its global offset. Not thread-safe.
  std::uint64_t append(std::string_view s);

  /// Returns the stored string. The view is valid as long as the arena lives
  /// and nothing is appended (append may move the chunk table).
  std::string_view view(std::uint64_t offset, std::uint32_t length) const;

  std::size_t byte_size() const;

 private:
  struct Chunk {
    std::unique_ptr<char[]> data;
    std::size_t used{0};
    std::size_t capacity{0};
    std::uint64_t start{0};  // global offset of data[0]
  };

  std::vector<Chunk> chunks_;
  std::uint64_t total_{0};
};

}  // namespace sc::fs
