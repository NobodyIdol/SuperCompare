#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

#include "supercompare/table/types.hpp"

namespace sc::table {

// Defined in xlsx_reader.cpp; kept in its own translation unit so the rest of
// the table engine can be linked and tested without the xlsx reader.
Workbook load_xlsx(const std::string& path);

Workbook load_table(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (extension == ".xlsx" || extension == ".xlsm") {
    return load_xlsx(path);
  }
  return load_csv(path);
}

}  // namespace sc::table
