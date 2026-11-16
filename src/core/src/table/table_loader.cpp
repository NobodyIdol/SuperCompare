#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "supercompare/table/types.hpp"
#include "supercompare/text/document.hpp"

namespace sc::table {
namespace {

constexpr std::size_t kMaxRows = 200000;
constexpr std::size_t kSniffLines = 20;

bool parse_number(const std::string& text, double& value) {
  if (text.empty()) {
    return false;
  }
  char* end = nullptr;
  errno = 0;
  const double parsed = std::strtod(text.c_str(), &end);
  if (end != text.c_str() + text.size() || errno == ERANGE) {
    return false;
  }
  value = parsed;
  return true;
}

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  return text;
}

/// Counts delimiters outside quotes on one line.
int count_fields(std::string_view line, char delimiter) {
  int fields = 1;
  bool quoted = false;
  for (std::size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (c == '"') {
      quoted = !quoted;
    } else if (c == delimiter && !quoted) {
      ++fields;
    }
  }
  return fields;
}

/// Picks the delimiter whose per-line field count is the most consistent and
/// greater than one - the same heuristic a spreadsheet import wizard uses.
char sniff_delimiter(std::string_view text) {
  static constexpr char kCandidates[] = {',', ';', '\t', '|'};
  char best = ',';
  int best_score = -1;

  for (const char candidate : kCandidates) {
    std::vector<int> counts;
    std::size_t start = 0;
    while (start < text.size() && counts.size() < kSniffLines) {
      const std::size_t newline = text.find('\n', start);
      const std::size_t end = newline == std::string_view::npos ? text.size() : newline;
      counts.push_back(count_fields(text.substr(start, end - start), candidate));
      if (newline == std::string_view::npos) {
        break;
      }
      start = newline + 1;
    }
    if (counts.empty()) {
      continue;
    }
    const int first = counts.front();
    if (first <= 1) {
      continue;
    }
    const bool consistent = std::all_of(counts.begin(), counts.end(),
                                        [first](int value) { return value == first; });
    const int score = consistent ? first : 0;
    if (score > best_score) {
      best_score = score;
      best = candidate;
    }
  }
  return best;
}

Cell make_cell(std::string_view raw, bool quoted) {
  Cell cell;
  const std::string_view value = trim(raw);
  if (value.empty()) {
    return cell;
  }

  if (!quoted) {
    if (value == "true" || value == "TRUE") {
      cell.kind = CellKind::Bool;
      cell.text = "true";
      return cell;
    }
    if (value == "false" || value == "FALSE") {
      cell.kind = CellKind::Bool;
      cell.text = "false";
      return cell;
    }
    double number = 0.0;
    if (parse_number(std::string(value), number)) {
      cell.kind = CellKind::Number;
      cell.number = number;
      return cell;
    }
  }

  cell.kind = CellKind::Text;
  cell.text.assign(raw);
  return cell;
}

}  // namespace

std::size_t Sheet::columnCount() const {
  std::size_t widest = 0;
  for (const auto& row : rows) {
    widest = std::max(widest, row.size());
  }
  return widest;
}

const Cell& Sheet::at(std::size_t row, std::size_t column) const {
  static const Cell kEmpty;
  if (row >= rows.size() || column >= rows[row].size()) {
    return kEmpty;
  }
  return rows[row][column];
}

Workbook load_csv(const std::string& path) {
  const text::DecodedFile decoded = text::read_text_file(path);
  const std::string& content = decoded.text;

  Workbook workbook;
  workbook.converted_gb18030 = decoded.converted_gb18030;

  Sheet sheet;
  sheet.name = std::filesystem::path(path).filename().string();

  const char delimiter = sniff_delimiter(content);

  std::size_t i = 0;
  const std::size_t size = content.size();
  while (i < size && sheet.rows.size() < kMaxRows) {
    std::vector<Cell> row;
    for (;;) {
      std::string field;
      bool quoted = false;
      if (i < size && content[i] == '"') {
        quoted = true;
        ++i;
        while (i < size) {
          if (content[i] == '"') {
            if (i + 1 < size && content[i + 1] == '"') {
              field.push_back('"');
              i += 2;
              continue;
            }
            ++i;
            break;
          }
          field.push_back(content[i]);
          ++i;
        }
      } else {
        while (i < size && content[i] != delimiter && content[i] != '\n' && content[i] != '\r') {
          field.push_back(content[i]);
          ++i;
        }
      }

      row.push_back(make_cell(field, quoted));

      if (i < size && content[i] == delimiter) {
        ++i;
        continue;
      }
      // Consume the line break (CRLF or LF or lone CR).
      if (i < size && content[i] == '\r') {
        ++i;
        if (i < size && content[i] == '\n') {
          ++i;
        }
      } else if (i < size && content[i] == '\n') {
        ++i;
      }
      break;
    }
    sheet.rows.push_back(std::move(row));
  }

  if (i < size) {
    workbook.truncated = true;
  }

  // A single trailing empty row from a final newline carries no information.
  if (!sheet.rows.empty() && sheet.rows.back().size() == 1 && sheet.rows.back().front().empty()) {
    sheet.rows.pop_back();
  }

  workbook.sheets.push_back(std::move(sheet));
  return workbook;
}

}  // namespace sc::table
