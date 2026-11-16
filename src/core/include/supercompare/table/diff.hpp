#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "supercompare/table/types.hpp"

namespace sc::table {

enum class RowKind : std::uint8_t {
  Same,
  Changed,
  LeftOnly,
  RightOnly,
};

/// Index into Sheet columns; -1 when the column exists on one side only.
struct ColumnPair {
  int left{-1};
  int right{-1};
};

struct TableRow {
  int left{-1};
  int right{-1};
  RowKind kind{RowKind::Same};
};

struct TableSummary {
  std::uint32_t rowsAdded{0};
  std::uint32_t rowsRemoved{0};
  std::uint32_t rowsChanged{0};
  std::uint32_t cellsChanged{0};
  std::uint32_t columnsMatched{0};
  std::uint32_t columnsMoved{0};
  std::uint32_t columnsLeftOnly{0};
  std::uint32_t columnsRightOnly{0};
};

struct TableDiff {
  std::vector<ColumnPair> columns;  // display order
  std::vector<TableRow> rows;
  TableSummary summary;
  bool headerUsed{false};
  /// Index into columns of the column used to align rows, or -1 for positional.
  int keyColumn{-1};
  /// True when the row alignment had to fall back to a coarse heuristic.
  bool approximate{false};
};

/// Sentinel values for TableOptions::keyColumn.
inline constexpr int kKeyAutoDetect = -1;   // pick a unique, overlapping column
inline constexpr int kKeyPositional = -2;   // force positional alignment

struct TableOptions {
  bool firstRowIsHeader{true};
  bool ignoreCase{true};
  bool trimWhitespace{true};
  double numberTolerance{1e-9};
  /// >= 0: use that display column as the key.
  /// kKeyAutoDetect: detect one. kKeyPositional: never use a key.
  int keyColumn{kKeyAutoDetect};
};

/// Compares two sheets. Column order is matched by header text, so a reordered
/// column is not reported as a change; rows are aligned by a detected key
/// column when one exists, and by row content otherwise.
TableDiff diff_tables(const Sheet& left, const Sheet& right, const TableOptions& options);

/// Type-aware comparison of a single cell pair, exposed for the view and tests.
bool cells_equal(const Cell& left, const Cell& right, const TableOptions& options);

/// Human-readable rendering used by the UI and report export.
std::string cell_text(const Cell& cell);

}  // namespace sc::table
