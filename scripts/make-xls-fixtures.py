"""Generates the .xls fixtures used by tests/unit/table_test.cpp.

The committed .xls files are checked in so the test suite stays hermetic; rerun
this script only when the fixture content needs to change.
"""
import os
import sys
import datetime
import xlwt

out_dir = sys.argv[1] if len(sys.argv) > 1 else "tests/fixtures"
os.makedirs(out_dir, exist_ok=True)


def build(path, amount_for_alpha, extra_row):
    book = xlwt.Workbook(encoding="utf-8")
    sheet = book.add_sheet("Data")
    header = ["id", "name", "amount", "date", "active"]
    date_style = xlwt.easyxf(num_format_str="YYYY-MM-DD")

    for column, title in enumerate(header):
        sheet.write(0, column, title)

    rows = [
        [1, "alpha", amount_for_alpha, datetime.date(2023, 1, 1), True],
        [2, "beta", 200, datetime.date(2023, 1, 2), False],
        [3, "gamma", 300, datetime.date(2023, 1, 3), True],
    ]
    if extra_row:
        rows.append([4, "delta", 400, datetime.date(2023, 1, 4), False])

    for r, row in enumerate(rows, start=1):
        for c, value in enumerate(row):
            if c == 3:
                sheet.write(r, c, value, date_style)
            else:
                sheet.write(r, c, value)

    book.add_sheet("Second").write(0, 0, "note")
    book.save(path)
    print("wrote", path)


build(os.path.join(out_dir, "xls-left.xls"), 100, False)
build(os.path.join(out_dir, "xls-right.xls"), 150, True)
