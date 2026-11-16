#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sc::table {

enum class CellKind : std::uint8_t {
  Empty,
  Number,
  Text,
  Bool,
  Date,   // serial days since 1899-12-30 (Excel's epoch)
  Error,  // #DIV/0!, #N/A, ...
};

struct Cell {
  CellKind kind{CellKind::Empty};
  double number{0.0};
  std::string text;             // UTF-8, used by Text / Bool / Error
  std::int64_t dateSerial{0};   // whole days; fractional part would be time of day
  bool hasFormula{false};
  std::string formula;          // without the leading '='

  bool empty() const { return kind == CellKind::Empty; }
};

struct Sheet {
  std::string name;
  std::vector<std::vector<Cell>> rows;
  bool firstRowIsHeader{true};

  std::size_t columnCount() const;
  std::size_t rowCount() const { return rows.size(); }

  /// Cell access that tolerates ragged rows.
  const Cell& at(std::size_t row, std::size_t column) const;
};

struct Workbook {
  std::vector<Sheet> sheets;
  bool converted_gb18030{false};  // CSV only
  bool truncated{false};          // row/byte cap hit
};

/// Loads .csv/.tsv/.txt with delimiter sniffing and RFC 4180 quoting, or .xlsx.
/// The format is chosen by extension, falling back to sniffing when unknown.
Workbook load_table(const std::string& path);

/// Format-specific loaders, exposed for tests and for the dispatcher.
Workbook load_csv(const std::string& path);
Workbook load_xlsx(const std::string& path);

}  // namespace sc::table
