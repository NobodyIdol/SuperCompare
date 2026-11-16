#pragma once

// Internal .xlsx reader. It lives under src/ rather than include/ because the
// public surface is load_table(); only the table engine (and tests that drive
// the reader directly) use this entry point.

#include <string>

#include "supercompare/table/types.hpp"

namespace sc::table {

/// Loads every worksheet of an .xlsx package in workbook order.
///
/// Supports shared strings, inline strings, booleans, error values, formulas
/// and date-formatted numeric cells. Throws std::runtime_error when the file
/// cannot be opened, is not a zip package, or lacks a workbook part.
Workbook load_xlsx(const std::string& path);

}  // namespace sc::table
