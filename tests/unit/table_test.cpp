#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "supercompare/table/diff.hpp"
#include "supercompare/table/types.hpp"

namespace fs = std::filesystem;
using namespace sc::table;

namespace {

struct TempCsv {
  fs::path path;

  TempCsv(std::string_view name, std::string_view content) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = fs::temp_directory_path() / ("sc-tbl-" + std::to_string(stamp) + std::string(name));
    std::ofstream out(path, std::ios::binary);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
  }
  ~TempCsv() {
    std::error_code ec;
    fs::remove(path, ec);
  }
  TempCsv(const TempCsv&) = delete;
  TempCsv& operator=(const TempCsv&) = delete;
};

Sheet sheet_of(const TempCsv& csv) {
  Workbook workbook = load_csv(csv.path.string());
  REQUIRE(workbook.sheets.size() == 1);
  return std::move(workbook.sheets.front());
}

TableOptions default_options() {
  TableOptions options;
  options.firstRowIsHeader = true;
  return options;
}

std::uint32_t count_rows(const TableDiff& diff, RowKind kind) {
  std::uint32_t n = 0;
  for (const auto& row : diff.rows) {
    if (row.kind == kind) {
      ++n;
    }
  }
  return n;
}

}  // namespace

TEST_CASE("csv parses cells and infers types", "[table]") {
  TempCsv csv(".csv", "id,name,amount,active\n1,alpha,10.5,true\n2,beta,20,false\n");
  const Sheet sheet = sheet_of(csv);

  REQUIRE(sheet.rowCount() == 3);
  CHECK(sheet.at(0, 1).text == "name");
  CHECK(sheet.at(1, 0).kind == CellKind::Number);
  CHECK(sheet.at(1, 0).number == 1.0);
  CHECK(sheet.at(1, 1).kind == CellKind::Text);
  CHECK(sheet.at(1, 1).text == "alpha");
  CHECK(sheet.at(1, 2).number == 10.5);
  CHECK(sheet.at(1, 3).kind == CellKind::Bool);
}

TEST_CASE("csv honours quoted fields with separators and newlines", "[table]") {
  TempCsv csv(".csv", "a,b\n\"x,y\",\"line1\nline2\"\n");
  const Sheet sheet = sheet_of(csv);

  REQUIRE(sheet.rowCount() == 2);
  CHECK(sheet.at(1, 0).text == "x,y");
  CHECK(sheet.at(1, 1).text == "line1\nline2");
}

TEST_CASE("csv sniffs semicolon and tab delimiters", "[table]") {
  TempCsv semicolon(".csv", "a;b;c\n1;2;3\n4;5;6\n");
  CHECK(sheet_of(semicolon).columnCount() == 3);

  TempCsv tab(".tsv", "a\tb\n1\t2\n");
  CHECK(sheet_of(tab).columnCount() == 2);
}

TEST_CASE("quoted numbers stay text", "[table]") {
  TempCsv csv(".csv", "value\n\"123\"\n");
  const Sheet sheet = sheet_of(csv);
  CHECK(sheet.at(1, 0).kind == CellKind::Text);
}

TEST_CASE("identical sheets have no differences", "[table]") {
  TempCsv left(".csv", "id,name\n1,a\n2,b\n");
  TempCsv right(".csv", "id,name\n1,a\n2,b\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.rowsChanged == 0);
  CHECK(diff.summary.rowsAdded == 0);
  CHECK(diff.summary.rowsRemoved == 0);
  CHECK(diff.summary.cellsChanged == 0);
  CHECK(count_rows(diff, RowKind::Same) == 2);
}

TEST_CASE("reordered columns are matched, not reported as changes", "[table]") {
  TempCsv left(".csv", "id,name,amount\n1,alpha,10\n2,beta,20\n");
  TempCsv right(".csv", "id,amount,name\n1,10,alpha\n2,20,beta\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.columnsMatched == 3);
  CHECK(diff.summary.columnsMoved == 2);
  CHECK(diff.summary.cellsChanged == 0);
  CHECK(diff.summary.rowsChanged == 0);
  CHECK(diff.summary.rowsAdded == 0);
}

TEST_CASE("a changed cell marks exactly one cell", "[table]") {
  TempCsv left(".csv", "id,name,amount\n1,alpha,10\n2,beta,20\n");
  TempCsv right(".csv", "id,name,amount\n1,alpha,15\n2,beta,20\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.cellsChanged == 1);
  CHECK(diff.summary.rowsChanged == 1);
  CHECK(diff.keyColumn == 0);  // id is unique and overlaps
}

TEST_CASE("rows are aligned by key when a row is inserted", "[table]") {
  TempCsv left(".csv", "id,name\n1,a\n2,b\n3,c\n");
  TempCsv right(".csv", "id,name\n1,a\n9,new\n2,b\n3,c\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.rowsAdded == 1);
  CHECK(diff.summary.rowsRemoved == 0);
  CHECK(diff.summary.rowsChanged == 0);
  CHECK(count_rows(diff, RowKind::RightOnly) == 1);
  CHECK(count_rows(diff, RowKind::Same) == 3);
  for (const auto& row : diff.rows) {
    if (row.kind == RowKind::RightOnly) {
      CHECK(row.left == -1);
    }
  }
}

TEST_CASE("a removed row is reported as left only", "[table]") {
  TempCsv left(".csv", "id,name\n1,a\n2,b\n");
  TempCsv right(".csv", "id,name\n1,a\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.rowsRemoved == 1);
  CHECK(count_rows(diff, RowKind::LeftOnly) == 1);
  // The missing side must be -1, not 0: index 0 is a real row.
  for (const auto& row : diff.rows) {
    if (row.kind == RowKind::LeftOnly) {
      CHECK(row.right == -1);
    }
  }
}

TEST_CASE("an added column shows up on the right only", "[table]") {
  TempCsv left(".csv", "id,name\n1,a\n");
  TempCsv right(".csv", "id,name,note\n1,a,hello\n");
  const TableDiff diff = diff_tables(sheet_of(left), sheet_of(right), default_options());

  CHECK(diff.summary.columnsRightOnly == 1);
  CHECK(diff.summary.rowsChanged == 0);
}

TEST_CASE("numbers compare with a tolerance", "[table]") {
  TableOptions options;
  Cell a;
  a.kind = CellKind::Number;
  a.number = 1.0;
  Cell b;
  b.kind = CellKind::Number;
  b.number = 1.0 + 1e-12;

  CHECK(cells_equal(a, b, options));
  b.number = 1.5;
  CHECK_FALSE(cells_equal(a, b, options));
}

TEST_CASE("dates render from their serial", "[table]") {
  Cell cell;
  cell.kind = CellKind::Date;
  cell.dateSerial = 45000;  // 2023-03-15
  CHECK(cell_text(cell) == "2023-03-15");
}

TEST_CASE("date rendering is correct in the last quarter of the year", "[table]") {
  // Regression: the civil-date conversion used +9 instead of -9 for the months
  // after October, which turned January into "19" and November into "11" only
  // by luck. March was the only month the original test covered.
  auto render = [](std::int64_t serial) {
    Cell cell;
    cell.kind = CellKind::Date;
    cell.dateSerial = serial;
    return cell_text(cell);
  };
  CHECK(render(45231) == "2023-11-01");
  CHECK(render(45261) == "2023-12-01");
  CHECK(render(45292) == "2024-01-01");
}

TEST_CASE("xls workbooks load with typed cells", "[table]") {
  const Workbook workbook = load_table(std::string(SUPERCOMPARE_FIXTURES) + "/xls-left.xls");
  REQUIRE(workbook.sheets.size() == 2);
  const Sheet& sheet = workbook.sheets.front();
  CHECK(sheet.name == "Data");
  REQUIRE(sheet.rowCount() == 4);
  CHECK(sheet.columnCount() == 5);

  CHECK(sheet.at(0, 0).text == "id");
  CHECK(sheet.at(1, 0).kind == CellKind::Number);
  CHECK(sheet.at(1, 0).number == 1.0);
  CHECK(sheet.at(1, 1).text == "alpha");
  CHECK(sheet.at(1, 2).number == 100.0);
  CHECK(sheet.at(1, 3).kind == CellKind::Date);
  CHECK(cell_text(sheet.at(1, 3)) == "2023-01-01");
  CHECK(sheet.at(1, 4).kind == CellKind::Bool);
  CHECK(sheet.at(1, 4).text == "true");
}

TEST_CASE("two xls workbooks compare like any other table", "[table]") {
  const Workbook left = load_table(std::string(SUPERCOMPARE_FIXTURES) + "/xls-left.xls");
  const Workbook right = load_table(std::string(SUPERCOMPARE_FIXTURES) + "/xls-right.xls");
  const TableDiff diff = diff_tables(left.sheets.front(), right.sheets.front(), default_options());

  CHECK(diff.keyColumn == 0);  // id
  CHECK(diff.summary.rowsAdded == 1);
  CHECK(diff.summary.rowsChanged == 1);
  CHECK(diff.summary.cellsChanged == 1);
  CHECK(diff.summary.columnsMatched == 5);
}

TEST_CASE("an xls that is not a workbook is rejected clearly", "[table]") {
  TempCsv bogus(".xls", "this is not a compound file");
  CHECK_THROWS_WITH(load_table(bogus.path.string()),
                    Catch::Matchers::ContainsSubstring("Compound File"));
}

TEST_CASE("a UTF-8 BOM does not break the first column", "[table]") {
  // Excel exports start with a BOM; leaving it in makes "id" and "\xEF\xBB\xBFid"
  // different header names and the column stops matching.
  TempCsv with_bom(".csv", "\xEF\xBB\xBFid,name\n1,a\n");
  TempCsv without(".csv", "id,name\n1,a\n");

  const Sheet left = sheet_of(with_bom);
  CHECK(left.at(0, 0).text == "id");

  const TableDiff diff = diff_tables(left, sheet_of(without), default_options());
  CHECK(diff.summary.columnsMatched == 2);
  CHECK(diff.summary.cellsChanged == 0);
}

TEST_CASE("kKeyPositional forces positional alignment", "[table]") {
  TempCsv left(".csv", "id,amount\n1,10\n2,20\n");
  TempCsv right(".csv", "id,amount\n2,20\n1,10\n");

  TableOptions auto_options;
  const TableDiff by_key = diff_tables(sheet_of(left), sheet_of(right), auto_options);
  CHECK(by_key.keyColumn >= 0);              // id detected
  CHECK(by_key.summary.rowsChanged == 0);    // rows matched by key, no change

  TableOptions positional;
  positional.keyColumn = kKeyPositional;
  const TableDiff by_position = diff_tables(sheet_of(left), sheet_of(right), positional);
  CHECK(by_position.keyColumn == -1);
  CHECK(by_position.summary.rowsChanged == 2);  // same rows, different positions
}

TEST_CASE("text comparison follows the options", "[table]") {
  TableOptions options;
  Cell a;
  a.kind = CellKind::Text;
  a.text = "Alpha ";
  Cell b;
  b.kind = CellKind::Text;
  b.text = "alpha";

  CHECK(cells_equal(a, b, options));
  options.ignoreCase = false;
  CHECK_FALSE(cells_equal(a, b, options));
}
