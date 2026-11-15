#include "supercompare/fs/path_arena.hpp"

#include <algorithm>
#include <cstring>

namespace sc::fs {

std::uint64_t PathArena::append(std::string_view s) {
  const std::size_t need = s.size();

  if (chunks_.empty() || chunks_.back().used + need > chunks_.back().capacity) {
    Chunk chunk;
    chunk.capacity = std::max<std::size_t>(kChunkSize, need);
    chunk.data = std::make_unique<char[]>(chunk.capacity);
    chunk.start = total_;
    chunks_.push_back(std::move(chunk));
  }

  Chunk& chunk = chunks_.back();
  const std::uint64_t offset = chunk.start + chunk.used;
  if (need > 0) {
    std::memcpy(chunk.data.get() + chunk.used, s.data(), need);
  }
  chunk.used += need;
  total_ = chunk.start + chunk.used;
  return offset;
}

std::string_view PathArena::view(std::uint64_t offset, std::uint32_t length) const {
  if (chunks_.empty()) {
    return {};
  }
  // Chunk count stays small (a 100 MB pool is 25 chunks), so a binary search is
  // plenty and keeps this const-correct without mutable state.
  const auto it = std::upper_bound(
      chunks_.begin(), chunks_.end(), offset,
      [](std::uint64_t value, const Chunk& c) { return value < c.start; });
  if (it == chunks_.begin()) {
    return {};
  }
  const Chunk& chunk = *(it - 1);
  const std::uint64_t local = offset - chunk.start;
  if (local + length > chunk.used) {
    return {};
  }
  return std::string_view(chunk.data.get() + local, length);
}

std::size_t PathArena::byte_size() const { return static_cast<std::size_t>(total_); }

}  // namespace sc::fs
