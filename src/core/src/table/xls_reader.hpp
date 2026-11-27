#pragma once

#include <string>

#include "supercompare/table/types.hpp"

namespace sc::table {

/// Reads a legacy Excel 97-2003 binary workbook (.xls).
///
/// Independently implemented on top of the Compound File Binary container and
/// the BIFF8 record stream, so the core stays free of Qt and of an iconv
/// dependency; text in older BIFF5 files is decoded through the same GB18030
/// path the rest of the project uses.
Workbook load_xls(const std::string& path);

}  // namespace sc::table
