#pragma once

#include <cstdint>

namespace sc::fs {

/// Receives coarse progress from long-running scans.
///
/// Implementations are called from the scanning thread. UI code must marshal to
/// the GUI thread itself.
struct IProgressSink {
  virtual ~IProgressSink() = default;

  /// Called at most every few thousand entries, never once per entry: a per-file
  /// callback floods the event loop and is the usual cause of UI stalls.
  virtual void on_progress([[maybe_unused]] std::uint64_t done) {}

  virtual bool is_cancelled() const { return false; }
};

}  // namespace sc::fs
