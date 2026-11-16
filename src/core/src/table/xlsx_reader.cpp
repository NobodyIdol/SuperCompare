#include "xlsx_reader.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "miniz.h"
#include "pugixml.hpp"

namespace sc::table {
namespace {

constexpr std::size_t kMaxRows = 200000;
constexpr std::size_t kMaxColumns = 1024;
// Excel serials stay far below this; anything larger is a mis-styled number
// rather than a date, and converting it would overflow the day counter.
constexpr double kMaxDateSerial = 100000000.0;

constexpr const char* kWorkbookPart = "xl/workbook.xml";
constexpr const char* kWorkbookRelsPart = "xl/_rels/workbook.xml.rels";
constexpr const char* kSharedStringsPart = "xl/sharedStrings.xml";
constexpr const char* kStylesPart = "xl/styles.xml";

[[noreturn]] void fail(const std::string& path, std::string_view detail) {
  throw std::runtime_error("xlsx: " + path + ": " + std::string(detail));
}

// ---------------------------------------------------------------------------
// Zip package access
// ---------------------------------------------------------------------------

std::filesystem::path native_path(const std::string& utf8_path) {
  // path(char8_t) keeps the UTF-8 bytes intact on Windows, where path(char*)
  // would reinterpret them as the ANSI code page.
  return std::filesystem::path(
      std::u8string(reinterpret_cast<const char8_t*>(utf8_path.data()), utf8_path.size()));
}

std::vector<unsigned char> read_file(const std::string& path) {
  std::error_code ec;
  const std::filesystem::path native = native_path(path);
  if (!std::filesystem::is_regular_file(native, ec) || ec) {
    fail(path, "not a readable file");
  }
  std::ifstream stream(native, std::ios::binary);
  if (!stream) {
    fail(path, "cannot open file");
  }
  std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(stream),
                                   std::istreambuf_iterator<char>()};
  if (stream.bad()) {
    fail(path, "read error");
  }
  if (bytes.empty()) {
    fail(path, "file is empty");
  }
  return bytes;
}

/// Owns the miniz archive over the whole file buffer; parts are parsed one at
/// a time and copied into a pugixml document.
class ZipPackage {
 public:
  ZipPackage(const std::string& path, std::vector<unsigned char> bytes)
      : path_(path), bytes_(std::move(bytes)) {
    if (mz_zip_reader_init_mem(&archive_, bytes_.data(), bytes_.size(), 0) == MZ_FALSE) {
      fail(path_, "not a valid .xlsx package (not a zip archive)");
    }
    ready_ = true;
  }
  ~ZipPackage() {
    if (ready_) {
      mz_zip_reader_end(&archive_);
    }
  }
  ZipPackage(const ZipPackage&) = delete;
  ZipPackage& operator=(const ZipPackage&) = delete;

  /// Returns false when the part does not exist; throws when it exists but is
  /// damaged. Missing parts are normal for sharedStrings/styles.
  bool parse_part(const char* part, pugi::xml_document& document) {
    const int index = mz_zip_reader_locate_file(&archive_, part, nullptr, 0);
    if (index < 0) {
      return false;
    }
    std::size_t size = 0;
    void* data = mz_zip_reader_extract_to_heap(&archive_, static_cast<mz_uint>(index), &size, 0);
    if (data == nullptr) {
      fail(path_, std::string("cannot decompress ") + part);
    }
    const pugi::xml_parse_result result =
        document.load_buffer(data, size, pugi::parse_default | pugi::parse_ws_pcdata);
    mz_free(data);
    if (!result) {
      fail(path_, std::string("malformed XML in ") + part + " (" + result.description() + ")");
    }
    return true;
  }

 private:
  std::string path_;
  std::vector<unsigned char> bytes_;
  mz_zip_archive archive_{};
  bool ready_{false};
};

// ---------------------------------------------------------------------------
// Small value helpers
// ---------------------------------------------------------------------------

std::string_view trim_ascii(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' ||
                           text.front() == '\n')) {
    text.remove_prefix(1);
  }
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' ||
                           text.back() == '\n')) {
    text.remove_suffix(1);
  }
  return text;
}

bool parse_number(std::string_view text, double& value) {
  const std::string_view trimmed = trim_ascii(text);
  if (trimmed.empty()) {
    return false;
  }
  const std::string owned(trimmed);
  char* end = nullptr;
  errno = 0;
  const double parsed = std::strtod(owned.c_str(), &end);
  if (end != owned.c_str() + owned.size() || errno == ERANGE) {
    return false;
  }
  value = parsed;
  return true;
}

bool parse_index(std::string_view text, std::size_t& value) {
  const std::string_view trimmed = trim_ascii(text);
  if (trimmed.empty()) {
    return false;
  }
  std::size_t parsed = 0;
  for (const char c : trimmed) {
    if (c < '0' || c > '9') {
      return false;
    }
    if (parsed > (std::numeric_limits<std::size_t>::max() - 9) / 10) {
      return false;
    }
    parsed = parsed * 10 + static_cast<std::size_t>(c - '0');
  }
  value = parsed;
  return true;
}

/// Parses "A1" / "XFD1048576" into zero-based row and column. Returns false for
/// refs that are absent or out of range, in which case the caller falls back to
/// running counters.
bool parse_cell_ref(std::string_view ref, std::size_t& row, std::size_t& column) {
  std::size_t i = 0;
  std::size_t col = 0;
  while (i < ref.size() && ref[i] >= 'A' && ref[i] <= 'Z') {
    col = col * 26 + static_cast<std::size_t>(ref[i] - 'A' + 1);
    if (col > kMaxColumns * 26) {
      return false;
    }
    ++i;
  }
  if (i == 0 || i == ref.size()) {
    return false;
  }
  std::size_t r = 0;
  while (i < ref.size() && ref[i] >= '0' && ref[i] <= '9') {
    r = r * 10 + static_cast<std::size_t>(ref[i] - '0');
    if (r > std::numeric_limits<std::uint32_t>::max()) {
      return false;
    }
    ++i;
  }
  if (i != ref.size() || r == 0) {
    return false;
  }
  row = r - 1;
  column = col - 1;
  return true;
}

// ---------------------------------------------------------------------------
// XML reshaping
// ---------------------------------------------------------------------------

/// Appends the text of every <t> below a shared-string or inline-string node,
/// flattening rich-text runs. Phonetic hints (rPh) are skipped so Japanese
/// strings do not gain a second reading in the cell value.
void append_string_text(const pugi::xml_node& parent, std::string& out) {
  for (const pugi::xml_node& child : parent.children()) {
    if (child.type() != pugi::node_element) {
      continue;
    }
    const std::string_view name = child.name();
    if (name == "t") {
      out.append(child.child_value());
    } else if (name == "r") {
      append_string_text(child, out);
    }
  }
}

using SharedStrings = std::vector<std::string>;

SharedStrings parse_shared_strings(const pugi::xml_document& document) {
  SharedStrings strings;
  for (const pugi::xml_node& item : document.child("sst").children("si")) {
    std::string text;
    append_string_text(item, text);
    strings.push_back(std::move(text));
  }
  return strings;
}

/// Returns, per cellXfs index, whether a cell using it is date/time formatted.
std::vector<bool> parse_date_styles(const pugi::xml_document& document) {
  std::unordered_map<int, bool> custom;

  const pugi::xml_node style_sheet = document.child("styleSheet");
  for (const pugi::xml_node& format : style_sheet.child("numFmts").children("numFmt")) {
    const int id = format.attribute("numFmtId").as_int(-1);
    const std::string_view code = format.attribute("formatCode").as_string();
    bool date = false;
    for (const char c : code) {
      if (c == 'y' || c == 'Y' || c == 'm' || c == 'M' || c == 'd' || c == 'D' || c == 'h' ||
          c == 'H' || c == 's' || c == 'S') {
        date = true;
        break;
      }
    }
    custom[id] = date;
  }

  std::vector<bool> is_date;
  for (const pugi::xml_node& xf : style_sheet.child("cellXfs").children("xf")) {
    const int id = xf.attribute("numFmtId").as_int(0);
    const bool builtin = (id >= 14 && id <= 22) || (id >= 27 && id <= 36) || (id >= 45 && id <= 47) ||
                         (id >= 50 && id <= 58);
    const auto found = custom.find(id);
    is_date.push_back(found != custom.end() ? found->second : builtin);
  }
  return is_date;
}

// ---------------------------------------------------------------------------
// Workbook structure
// ---------------------------------------------------------------------------

struct SheetRef {
  std::string name;
  std::string part;  // zip path, e.g. xl/worksheets/sheet1.xml
};

/// The sheet's relationship id, with or without a namespace prefix (", r:id").
std::string relationship_id(const pugi::xml_node& sheet) {
  const std::string direct = sheet.attribute("r:id").as_string();
  if (!direct.empty()) {
    return direct;
  }
  for (const pugi::xml_attribute& attribute : sheet.attributes()) {
    const std::string_view name = attribute.name();
    const std::size_t colon = name.rfind(':');
    const std::string_view local = colon == std::string_view::npos ? name : name.substr(colon + 1);
    if (local == "id" && attribute.value() != nullptr && attribute.value()[0] != '\0') {
      return attribute.value();
    }
  }
  return {};
}

/// Joins a relationship target against the package root, normalising "." and
/// ".." segments and absolute targets such as "/xl/worksheets/sheet1.xml".
std::string resolve_part(std::string_view base, std::string_view target) {
  std::string path;
  if (!target.empty() && (target.front() == '/' || target.front() == '\\')) {
    path.assign(target.substr(1));
  } else {
    path.assign(base);
    path.push_back('/');
    path.append(target);
  }
  for (char& c : path) {
    if (c == '\\') {
      c = '/';
    }
  }

  std::vector<std::string_view> segments;
  std::size_t start = 0;
  while (start <= path.size()) {
    const std::size_t slash = path.find('/', start);
    const std::size_t end = slash == std::string::npos ? path.size() : slash;
    const std::string_view segment(path.data() + start, end - start);
    if (segment.empty() || segment == ".") {
      // collapse
    } else if (segment == "..") {
      if (!segments.empty()) {
        segments.pop_back();
      }
    } else {
      segments.push_back(segment);
    }
    if (slash == std::string::npos) {
      break;
    }
    start = slash + 1;
  }

  std::string resolved;
  for (const std::string_view segment : segments) {
    if (!resolved.empty()) {
      resolved.push_back('/');
    }
    resolved.append(segment);
  }
  return resolved;
}

std::vector<SheetRef> parse_workbook(const pugi::xml_document& workbook,
                                     const pugi::xml_document& relationships) {
  std::unordered_map<std::string, std::string> targets;
  for (const pugi::xml_node& relationship : relationships.child("Relationships").children()) {
    if (std::string_view(relationship.name()) != "Relationship") {
      continue;
    }
    const std::string id = relationship.attribute("Id").as_string();
    if (!id.empty()) {
      targets[id] = relationship.attribute("Target").as_string();
    }
  }

  std::vector<SheetRef> sheets;
  std::size_t unnamed = 0;
  for (const pugi::xml_node& sheet : workbook.child("workbook").child("sheets").children("sheet")) {
    SheetRef ref;
    ref.name = sheet.attribute("name").as_string();
    if (ref.name.empty()) {
      ref.name = "Sheet " + std::to_string(++unnamed);
    }

    const auto found = targets.find(relationship_id(sheet));
    if (found != targets.end()) {
      ref.part = resolve_part("xl", found->second);
    }
    if (ref.part.empty()) {
      // No relationship entry: assume the conventional part name for this
      // position. A missing part is reported by the caller.
      ref.part = "xl/worksheets/sheet" + std::to_string(sheets.size() + 1) + ".xml";
    }
    sheets.push_back(std::move(ref));
  }
  return sheets;
}

// ---------------------------------------------------------------------------
// Worksheet cells
// ---------------------------------------------------------------------------

Cell parse_cell(const pugi::xml_node& node, const SharedStrings& shared,
                const std::vector<bool>& date_styles) {
  Cell cell;
  if (const pugi::xml_node formula = node.child("f")) {
    cell.hasFormula = true;
    cell.formula = formula.child_value();
  }

  const std::string_view type = node.attribute("t").as_string();
  const std::string value = node.child("v").child_value();

  if (type == "inlineStr") {
    if (const pugi::xml_node inline_string = node.child("is")) {
      append_string_text(inline_string, cell.text);
    }
    if (!cell.text.empty()) {
      cell.kind = CellKind::Text;
      return cell;
    }
    return cell;
  }
  if (type == "s") {
    std::size_t index = 0;
    if (parse_index(value, index) && index < shared.size()) {
      cell.text = shared[index];
    }
    if (!cell.text.empty()) {
      cell.kind = CellKind::Text;
    }
    return cell;
  }
  if (type == "str") {
    cell.text = value;
    if (!cell.text.empty()) {
      cell.kind = CellKind::Text;
    }
    return cell;
  }
  if (type == "b") {
    const std::string_view trimmed = trim_ascii(value);
    if (trimmed.empty()) {
      return cell;
    }
    // Match the CSV loader's spelling so equal data compares equal regardless
    // of which format it came from.
    cell.kind = CellKind::Bool;
    cell.text = trimmed == "0" ? "false" : "true";
    return cell;
  }
  if (type == "e") {
    cell.text = value;
    if (!cell.text.empty()) {
      cell.kind = CellKind::Error;
    }
    return cell;
  }
  if (!type.empty() && type != "n") {
    // ISO 8601 date cells (t="d") and unknown future types: keep the raw text
    // instead of silently dropping the value.
    cell.text = value;
    if (!cell.text.empty()) {
      cell.kind = CellKind::Text;
    }
    return cell;
  }

  double number = 0.0;
  if (!parse_number(value, number)) {
    return cell;  // formula-only or styled-empty cell
  }

  std::size_t style_index = 0;
  const bool has_style = parse_index(node.attribute("s").as_string(), style_index);
  if (has_style && style_index < date_styles.size() && date_styles[style_index] &&
      number >= -kMaxDateSerial && number <= kMaxDateSerial) {
    cell.kind = CellKind::Date;
    cell.dateSerial = static_cast<std::int64_t>(number);
    return cell;
  }

  cell.kind = CellKind::Number;
  cell.number = number;
  return cell;
}

Sheet parse_sheet(const pugi::xml_document& document, std::string name,
                  const SharedStrings& shared, const std::vector<bool>& date_styles,
                  bool& truncated) {
  Sheet sheet;
  sheet.name = std::move(name);

  const pugi::xml_node sheet_data = document.child("worksheet").child("sheetData");
  std::size_t next_row = 0;
  std::size_t next_column = 0;
  for (const pugi::xml_node& row_node : sheet_data.children("row")) {
    std::size_t row_index = next_row;
    if (const pugi::xml_attribute row_ref = row_node.attribute("r")) {
      std::size_t parsed_row = 0;
      std::size_t ignored_column = 0;
      if (parse_cell_ref(row_ref.value(), parsed_row, ignored_column)) {
        row_index = parsed_row;
      }
    }
    next_row = row_index + 1;
    if (row_index >= kMaxRows) {
      truncated = true;
      continue;
    }

    std::vector<Cell> cells;
    next_column = 0;
    for (const pugi::xml_node& cell_node : row_node.children("c")) {
      std::size_t column_index = next_column;
      if (const pugi::xml_attribute cell_ref = cell_node.attribute("r")) {
        std::size_t ignored_row = 0;
        std::size_t parsed_column = 0;
        if (parse_cell_ref(cell_ref.value(), ignored_row, parsed_column)) {
          column_index = parsed_column;
        }
      }
      next_column = column_index + 1;
      if (column_index >= kMaxColumns) {
        truncated = true;
        continue;
      }
      if (cells.size() <= column_index) {
        cells.resize(column_index + 1);
      }
      cells[column_index] = parse_cell(cell_node, shared, date_styles);
    }

    // Empty trailing cells would inflate columnCount() without adding data.
    while (!cells.empty() && cells.back().empty() && !cells.back().hasFormula) {
      cells.pop_back();
    }
    if (cells.empty()) {
      continue;  // the gap below is filled when a later row arrives
    }

    while (sheet.rows.size() < row_index) {
      sheet.rows.emplace_back();
    }
    sheet.rows.push_back(std::move(cells));
  }
  return sheet;
}

}  // namespace

Workbook load_xlsx(const std::string& path) {
  ZipPackage package(path, read_file(path));

  pugi::xml_document workbook_document;
  if (!package.parse_part(kWorkbookPart, workbook_document)) {
    // A zip without a workbook part is not an .xlsx (could be a .docx or any
    // other OOXML package).
    fail(path, "missing xl/workbook.xml (not a spreadsheet package)");
  }

  pugi::xml_document relationship_document;
  if (!package.parse_part(kWorkbookRelsPart, relationship_document)) {
    fail(path, "missing xl/_rels/workbook.xml.rels");
  }
  const std::vector<SheetRef> sheet_refs = parse_workbook(workbook_document, relationship_document);

  SharedStrings shared;
  pugi::xml_document shared_document;
  if (package.parse_part(kSharedStringsPart, shared_document)) {
    shared = parse_shared_strings(shared_document);
  }

  std::vector<bool> date_styles;
  pugi::xml_document styles_document;
  if (package.parse_part(kStylesPart, styles_document)) {
    date_styles = parse_date_styles(styles_document);
  }

  Workbook workbook;
  for (const SheetRef& ref : sheet_refs) {
    pugi::xml_document sheet_document;
    if (!package.parse_part(ref.part.c_str(), sheet_document)) {
      fail(path, "missing worksheet part " + ref.part);
    }
    bool sheet_truncated = false;
    workbook.sheets.push_back(
        parse_sheet(sheet_document, ref.name, shared, date_styles, sheet_truncated));
    workbook.truncated = workbook.truncated || sheet_truncated;
  }
  return workbook;
}

}  // namespace sc::table
