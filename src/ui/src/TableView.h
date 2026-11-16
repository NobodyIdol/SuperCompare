#pragma once

#include <QAbstractScrollArea>
#include <QColor>
#include <QFont>
#include <QString>

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "supercompare/table/diff.hpp"

class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QWheelEvent;

/// Virtualised, custom painted view of one side of a `TableDiff`.
///
/// Like `DiffTextView` the widget never creates one item per row: only the rows
/// that are currently visible are painted, and the vertical scroll bar is
/// expressed in rows. The row-number gutter and the header strip are fixed, so
/// they stay in place while only the data area scrolls vertically; the header
/// scrolls horizontally together with the columns, the gutter never does.
///
/// The view shows the columns of the diff in display order. A column that is
/// missing on this side (`ColumnPair::left` / `right` == -1) still occupies its
/// column width and title so that both panes stay aligned, but has no cells.
class TableView final : public QAbstractScrollArea {
  Q_OBJECT

 public:
  explicit TableView(QWidget* parent = nullptr);
  ~TableView() override;

  /// Points the view at `sheet` / `diff`, which must outlive the view.
  /// `leftSide` selects whether the left or the right cell of each row is
  /// shown. `otherSheet` is the opposite sheet; it is optional and only needed
  /// for the per-cell "this cell differs from its counterpart" tint, because
  /// `cells_equal()` needs both cells.
  void setContent(const sc::table::Sheet* sheet, const sc::table::TableDiff* diff, bool leftSide,
                  const sc::table::Sheet* otherSheet = nullptr);
  void clearContent();

  /// Row index in `TableDiff::rows`; -1 when no row is current.
  void setCurrentRow(int row);
  int currentRow() const;
  /// Scrolls so that `row` is the first visible data row (clamped).
  void scrollToRow(int row);

 signals:
  /// Emitted whenever the first visible row changes, with its row index.
  void scrolledTo(int row);
  /// Emitted by clicking a row and by setCurrentRow().
  void currentRowChanged(int row);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void scrollContentsBy(int dx, int dy) override;

 private:
  int rowCount() const;
  int firstVisibleRow() const;
  int visibleRowCount() const;

  /// Source column index on this side for one column of the diff, or -1 when
  /// the column only exists on the opposite side.
  int sourceColumn(int displayColumn) const;
  /// Source column index on the opposite side for one column of the diff, or -1.
  int otherColumn(int displayColumn) const;
  /// True when this side has a row for `row`. `RowKind` decides it as well, so
  /// a missing side is also recognised when the core marks it with 0 instead of
  /// the documented -1.
  bool rowPresent(const sc::table::TableRow& row) const;
  /// Cell shown at `row` / `displayColumn`, or nullptr when this side has no
  /// row or no cell there.
  const sc::table::Cell* cellAt(int row, int displayColumn) const;
  QString headerTitle(int displayColumn) const;
  bool columnMoved(int displayColumn) const;
  /// Width of the gutter plus every display column.
  int contentWidth() const;
  void measureColumns();
  void updateScrollBars();
  /// Lazily computed and cached per visible cell.
  bool cellDiffers(int row, int displayColumn);
  static QColor rowTint(sc::table::RowKind kind, bool current);
  static QColor cellTint(sc::table::RowKind kind);

  const sc::table::Sheet* sheet_ = nullptr;
  const sc::table::Sheet* otherSheet_ = nullptr;
  const sc::table::TableDiff* diff_ = nullptr;
  bool leftSide_ = true;

  QFont font_;
  int rowHeight_ = 22;
  int headerHeight_ = 28;
  int gutterWidth_ = 40;

  std::vector<int> columnWidths_;
  int currentRow_ = -1;
  std::unordered_map<std::uint64_t, bool> cellDiffCache_;
};
