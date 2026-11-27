#include "supercompare/table/diff.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sc::table {
namespace {

constexpr std::size_t kKeyScanRows = 50000;
constexpr double kKeyOverlapThreshold = 0.8;
/// Sentinel for "this row does not exist on that side", matching diff.hpp.
constexpr int kNoRow = -1;

std::string normalize(std::string_view text, const TableOptions& options) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  if (options.trimWhitespace) {
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' || text[begin] == '\r')) {
      ++begin;
    }
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r')) {
      --end;
    }
  }
  std::string out(text.substr(begin, end - begin));
  if (options.ignoreCase) {
    for (char& c : out) {
      if (c >= 'A' && c <= 'Z') {
        c = static_cast<char>(c - 'A' + 'a');
      }
    }
  }
  return out;
}

std::string format_number(double value) {
  char buffer[40];
  std::snprintf(buffer, sizeof(buffer), "%.15g", value);
  return buffer;
}

std::string format_date(std::int64_t serial) {
  // Excel counts days from 1899-12-30; 25569 days later is 1970-01-01.
  const std::int64_t days = serial - 25569;
  std::int64_t z = days + 719468;
  const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const std::uint64_t doe = static_cast<std::uint64_t>(z - era * 146097);
  const std::uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const std::int64_t year_base = static_cast<std::int64_t>(yoe) + era * 400;
  const std::uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const std::uint64_t mp = (5 * doy + 2) / 153;
  const std::uint64_t day = doy - (153 * mp + 2) / 5 + 1;
  const std::uint64_t month = mp + (mp < 10 ? 3 : -9);
  const std::int64_t year = year_base + (month <= 2 ? 1 : 0);

  char buffer[24];
  std::snprintf(buffer, sizeof(buffer), "%04lld-%02llu-%02llu", static_cast<long long>(year),
                static_cast<unsigned long long>(month), static_cast<unsigned long long>(day));
  return buffer;
}

/// Stable text for a cell, used both for display and for row matching.
std::string key_of(const Cell& cell, const TableOptions& options) {
  switch (cell.kind) {
    case CellKind::Empty:
      return {};
    case CellKind::Number:
      return format_number(cell.number);
    case CellKind::Date:
      return format_date(cell.dateSerial);
    case CellKind::Bool:
    case CellKind::Text:
    case CellKind::Error:
      return normalize(cell.text, options);
  }
  return {};
}

std::string row_signature(const Sheet& sheet, std::size_t row, std::size_t columns,
                          const TableOptions& options) {
  std::string signature;
  for (std::size_t c = 0; c < columns; ++c) {
    signature += key_of(sheet.at(row, c), options);
    signature.push_back('\x1f');
  }
  return signature;
}

std::uint64_t hash_text(std::string_view text) {
  std::uint64_t hash = 1469598103934665603ull;
  for (char c : text) {
    hash ^= static_cast<unsigned char>(c);
    hash *= 1099511628211ull;
  }
  return hash;
}

}  // namespace

bool cells_equal(const Cell& left, const Cell& right, const TableOptions& options) {
  if (left.kind == CellKind::Empty && right.kind == CellKind::Empty) {
    return true;
  }
  if (left.kind != right.kind) {
    return false;
  }
  switch (left.kind) {
    case CellKind::Empty:
      return true;
    case CellKind::Number: {
      const double scale = std::max({1.0, std::fabs(left.number), std::fabs(right.number)});
      return std::fabs(left.number - right.number) <= options.numberTolerance * scale;
    }
    case CellKind::Date:
      return left.dateSerial == right.dateSerial;
    case CellKind::Bool:
    case CellKind::Text:
    case CellKind::Error:
      return normalize(left.text, options) == normalize(right.text, options);
  }
  return false;
}

std::string cell_text(const Cell& cell) {
  switch (cell.kind) {
    case CellKind::Empty:
      return {};
    case CellKind::Number:
      return format_number(cell.number);
    case CellKind::Date:
      return format_date(cell.dateSerial);
    case CellKind::Bool:
      return cell.text.empty() ? std::string("false") : cell.text;
    case CellKind::Text:
    case CellKind::Error:
      return cell.text;
  }
  return {};
}

TableDiff diff_tables(const Sheet& left, const Sheet& right, const TableOptions& options) {
  TableDiff result;

  const std::size_t left_rows = left.rowCount();
  const std::size_t right_rows = right.rowCount();
  const std::size_t left_columns = left.columnCount();
  const std::size_t right_columns = right.columnCount();

  const bool header = options.firstRowIsHeader && left_rows > 0 && right_rows > 0;
  result.headerUsed = header;
  const std::size_t left_start = header ? 1 : 0;
  const std::size_t right_start = header ? 1 : 0;

  // ---- columns -----------------------------------------------------------
  std::vector<int> display_of_left(left_columns, -1);
  std::vector<int> display_of_right(right_columns, -1);

  auto push_column = [&](int left_column, int right_column) {
    const int index = static_cast<int>(result.columns.size());
    result.columns.push_back({left_column, right_column});
    if (left_column >= 0) {
      display_of_left[static_cast<std::size_t>(left_column)] = index;
    }
    if (right_column >= 0) {
      display_of_right[static_cast<std::size_t>(right_column)] = index;
    }
  };

  if (header) {
    std::unordered_map<std::string, std::vector<int>> by_name;
    for (std::size_t c = 0; c < right_columns; ++c) {
      by_name[normalize(cell_text(right.at(0, c)), options)].push_back(static_cast<int>(c));
    }
    std::vector<bool> used(right_columns, false);
    for (std::size_t c = 0; c < left_columns; ++c) {
      const std::string name = normalize(cell_text(left.at(0, c)), options);
      bool matched = false;
      const auto it = by_name.find(name);
      if (it != by_name.end()) {
        for (const int candidate : it->second) {
          if (!used[static_cast<std::size_t>(candidate)]) {
            used[static_cast<std::size_t>(candidate)] = true;
            push_column(static_cast<int>(c), candidate);
            matched = true;
            break;
          }
        }
      }
      if (!matched) {
        push_column(static_cast<int>(c), -1);
      }
    }
    for (std::size_t c = 0; c < right_columns; ++c) {
      if (!used[c]) {
        push_column(-1, static_cast<int>(c));
      }
    }
  } else {
    const std::size_t common = std::min(left_columns, right_columns);
    for (std::size_t c = 0; c < common; ++c) {
      push_column(static_cast<int>(c), static_cast<int>(c));
    }
    for (std::size_t c = common; c < left_columns; ++c) {
      push_column(static_cast<int>(c), -1);
    }
    for (std::size_t c = common; c < right_columns; ++c) {
      push_column(-1, static_cast<int>(c));
    }
  }

  // ---- column stats and movement -----------------------------------------
  std::vector<std::pair<int, int>> matched;
  for (const auto& column : result.columns) {
    if (column.left >= 0 && column.right >= 0) {
      matched.emplace_back(column.left, column.right);
      ++result.summary.columnsMatched;
    } else if (column.left >= 0) {
      ++result.summary.columnsLeftOnly;
    } else {
      ++result.summary.columnsRightOnly;
    }
  }

  // A column moved when its position among the matched columns differs between
  // the two sheets. Ranks are taken separately per side, otherwise they would
  // agree by construction and nothing would ever look moved.
  std::vector<int> left_rank(left_columns, -1);
  std::vector<int> right_rank(right_columns, -1);
  {
    std::vector<std::pair<int, int>> by_left = matched;
    std::sort(by_left.begin(), by_left.end());
    for (std::size_t i = 0; i < by_left.size(); ++i) {
      left_rank[static_cast<std::size_t>(by_left[i].first)] = static_cast<int>(i);
    }
    std::vector<std::pair<int, int>> by_right;
    by_right.reserve(matched.size());
    for (const auto& pair : matched) {
      by_right.emplace_back(pair.second, pair.first);
    }
    std::sort(by_right.begin(), by_right.end());
    for (std::size_t i = 0; i < by_right.size(); ++i) {
      right_rank[static_cast<std::size_t>(by_right[i].first)] = static_cast<int>(i);
    }
  }
  for (const auto& pair : matched) {
    if (left_rank[static_cast<std::size_t>(pair.first)] !=
        right_rank[static_cast<std::size_t>(pair.second)]) {
      ++result.summary.columnsMoved;
    }
  }

  // ---- key column detection ----------------------------------------------
  int key_column = options.keyColumn;
  if (key_column == kKeyAutoDetect && header) {
    double best_score = 0.0;
    int best_column = -1;
    for (std::size_t d = 0; d < result.columns.size(); ++d) {
      const auto& column = result.columns[d];
      if (column.left < 0 || column.right < 0) {
        continue;
      }
      std::unordered_map<std::string, int> left_keys;
      bool unique = true;
      const std::size_t limit = std::min<std::size_t>(left_rows, kKeyScanRows);
      for (std::size_t r = left_start; r < limit; ++r) {
        const std::string key = key_of(left.at(r, static_cast<std::size_t>(column.left)), options);
        if (key.empty() || ++left_keys[key] > 1) {
          unique = false;
          break;
        }
      }
      if (!unique) {
        continue;
      }
      int matches = 0;
      const std::size_t right_limit = std::min<std::size_t>(right_rows, kKeyScanRows);
      for (std::size_t r = right_start; r < right_limit; ++r) {
        const std::string key = key_of(right.at(r, static_cast<std::size_t>(column.right)), options);
        if (left_keys.count(key) != 0) {
          ++matches;
        }
      }
      const std::size_t smaller = std::min(left_rows - left_start, right_rows - right_start);
      const double score = smaller == 0 ? 0.0 : static_cast<double>(matches) / smaller;
      if (score > best_score) {
        best_score = score;
        best_column = static_cast<int>(d);
      }
    }
    if (best_score >= kKeyOverlapThreshold) {
      key_column = best_column;
    }
  }
  if (key_column < 0) {
    key_column = kNoRow;  // normalise kKeyPositional to "no key"
  }
  result.keyColumn = key_column;

  // ---- rows --------------------------------------------------------------
  auto compare_pair = [&](std::size_t left_row, std::size_t right_row) {
    bool changed = false;
    for (const auto& column : result.columns) {
      // One-sided columns are structural: they are reported in the column
      // stats and rendered as an extra column, but they must not turn every
      // row into a changed row - adding a column to a large sheet would
      // otherwise mark the whole table as modified.
      if (column.left < 0 || column.right < 0) {
        continue;
      }
      if (!cells_equal(left.at(left_row, static_cast<std::size_t>(column.left)),
                       right.at(right_row, static_cast<std::size_t>(column.right)), options)) {
        changed = true;
        ++result.summary.cellsChanged;
      }
    }
    return changed;
  };

  auto emit_row = [&](std::size_t left_row, std::size_t right_row, RowKind kind) {
    result.rows.push_back({static_cast<int>(left_row), static_cast<int>(right_row), kind});
  };

  if (key_column >= 0) {
    const auto& column = result.columns[static_cast<std::size_t>(key_column)];
    std::unordered_map<std::string, std::size_t> right_by_key;
    for (std::size_t r = right_start; r < right_rows; ++r) {
      right_by_key.emplace(key_of(right.at(r, static_cast<std::size_t>(column.right)), options), r);
    }
    std::vector<bool> right_used(right_rows, false);
    for (std::size_t r = left_start; r < left_rows; ++r) {
      const std::string key = key_of(left.at(r, static_cast<std::size_t>(column.left)), options);
      const auto it = right_by_key.find(key);
      if (it != right_by_key.end() && !right_used[it->second]) {
        right_used[it->second] = true;
        const bool changed = compare_pair(r, it->second);
        emit_row(r, it->second, changed ? RowKind::Changed : RowKind::Same);
        if (changed) {
          ++result.summary.rowsChanged;
        }
      } else {
        emit_row(r, kNoRow, RowKind::LeftOnly);
        ++result.summary.rowsRemoved;
      }
    }
    for (std::size_t r = right_start; r < right_rows; ++r) {
      if (!right_used[r]) {
        emit_row(kNoRow, r, RowKind::RightOnly);
        ++result.summary.rowsAdded;
      }
    }
  } else if (options.keyColumn == kKeyPositional) {
    // The user explicitly asked for row-by-row comparison: pair index i with
    // index i and never look at the content.
    const std::size_t common = std::min(left_rows - left_start, right_rows - right_start);
    for (std::size_t k = 0; k < common; ++k) {
      const bool changed = compare_pair(left_start + k, right_start + k);
      emit_row(left_start + k, right_start + k, changed ? RowKind::Changed : RowKind::Same);
      if (changed) {
        ++result.summary.rowsChanged;
      }
    }
    for (std::size_t k = common; k < left_rows - left_start; ++k) {
      emit_row(left_start + k, kNoRow, RowKind::LeftOnly);
      ++result.summary.rowsRemoved;
    }
    for (std::size_t k = common; k < right_rows - right_start; ++k) {
      emit_row(kNoRow, right_start + k, RowKind::RightOnly);
      ++result.summary.rowsAdded;
    }
  } else {
    // No usable key: anchor on row signatures that are unique on both sides,
    // then pair the gaps positionally.
    const std::size_t left_width = left_columns;
    const std::size_t right_width = right_columns;

    std::unordered_map<std::uint64_t, std::size_t> unique_left;
    std::unordered_map<std::uint64_t, std::size_t> duplicate_left;
    for (std::size_t r = left_start; r < left_rows; ++r) {
      const std::uint64_t hash = hash_text(row_signature(left, r, left_width, options));
      if (unique_left.count(hash) != 0) {
        duplicate_left[hash] = r;
      } else {
        unique_left.emplace(hash, r);
      }
    }

    std::unordered_map<std::uint64_t, std::size_t> unique_right;
    std::unordered_map<std::uint64_t, std::size_t> duplicate_right;
    for (std::size_t r = right_start; r < right_rows; ++r) {
      const std::uint64_t hash = hash_text(row_signature(right, r, right_width, options));
      if (unique_right.count(hash) != 0) {
        duplicate_right[hash] = r;
      } else {
        unique_right.emplace(hash, r);
      }
    }

    std::vector<std::pair<std::size_t, std::size_t>> anchors;
    for (const auto& [hash, left_row] : unique_left) {
      if (duplicate_right.count(hash) != 0) {
        continue;
      }
      const auto it = unique_right.find(hash);
      if (it != unique_right.end()) {
        anchors.emplace_back(left_row, it->second);
      }
    }
    std::sort(anchors.begin(), anchors.end());

    // Keep only a monotonically increasing chain; patience would use an LIS,
    // but a greedy pass is enough for tables and cannot misorder rows.
    std::vector<std::pair<std::size_t, std::size_t>> chain;
    for (const auto& anchor : anchors) {
      if (chain.empty() || anchor.second > chain.back().second) {
        chain.push_back(anchor);
      }
    }

    std::size_t left_cursor = left_start;
    std::size_t right_cursor = right_start;
    auto emit_gap = [&](std::size_t left_end, std::size_t right_end) {
      const std::size_t paired =
          std::min(left_end - left_cursor, right_end - right_cursor);
      for (std::size_t k = 0; k < paired; ++k) {
        const bool changed = compare_pair(left_cursor + k, right_cursor + k);
        emit_row(left_cursor + k, right_cursor + k, changed ? RowKind::Changed : RowKind::Same);
        if (changed) {
          ++result.summary.rowsChanged;
        }
      }
      for (std::size_t k = paired; k < left_end - left_cursor; ++k) {
        emit_row(left_cursor + k, kNoRow, RowKind::LeftOnly);
        ++result.summary.rowsRemoved;
      }
      for (std::size_t k = paired; k < right_end - right_cursor; ++k) {
        emit_row(kNoRow, right_cursor + k, RowKind::RightOnly);
        ++result.summary.rowsAdded;
      }
    };

    for (const auto& anchor : chain) {
      emit_gap(anchor.first, anchor.second);
      emit_row(anchor.first, anchor.second, RowKind::Same);
      left_cursor = anchor.first + 1;
      right_cursor = anchor.second + 1;
    }
    emit_gap(left_rows, right_rows);

    // Without a key the alignment is a heuristic; tell the UI when it had to
    // lean on positional pairing because few rows matched by content.
    const std::size_t data_rows = std::min(left_rows - left_start, right_rows - right_start);
    if (data_rows > 0 && chain.size() * 2 < data_rows) {
      result.approximate = true;
    }
  }

  return result;
}

}  // namespace sc::table
