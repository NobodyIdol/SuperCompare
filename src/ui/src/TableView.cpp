#include "TableView.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "supercompare/i18n/language_manager.hpp"
#include "theme.h"


namespace {

/// Padding between the gutter border and its row number, in pixels.
constexpr int kGutterPadding = 8;
/// Horizontal padding inside a column, on each side of the text.
constexpr int kCellPadding = 8;
/// Vertical padding added to the font height to get a fixed row height.
constexpr int kRowPadding = 6;
constexpr int kMinRowHeight = 20;
/// Extra height of the fixed header strip above the font height.
constexpr int kHeaderPadding = 10;
/// Column width limits, and how many data rows are measured to fit a column.
constexpr int kMinColumnWidth = 60;
constexpr int kMaxColumnWidth = 260;
constexpr int kMeasuredRows = 200;
/// Slack added to a measured width so a header that fits exactly is not elided
/// by a rounding difference between horizontalAdvance() and elidedText().
constexpr int kWidthSlack = 2;
/// The lazy cell-diff cache is dropped when it grows past this many entries; a
/// full scroll through a huge table must not grow it without bound.
constexpr std::size_t kMaxCellCache = 200000;
/// Rows scrolled per wheel notch.
constexpr int kWheelRows = 3;
/// Horizontal scroll step in pixels.
constexpr int kHorizontalStep = 40;

/// Row background hues from the design tokens of the detail window.
constexpr char kChangedHue[] = "#D29922";   // amber
constexpr char kLeftOnlyHue[] = "#F85149";  // red
constexpr char kRightOnlyHue[] = "#2EA043"; // green

QColor colorOf(const QString& hex) { return QColor::fromString(hex); }

QColor withAlpha(const QString& hex, float alpha) {
  QColor color = colorOf(hex);
  color.setAlphaF(alpha);
  return color;
}

}  // namespace

TableView::TableView(QWidget* parent) : QAbstractScrollArea(parent) {
  // Unlike the text view, the table uses the UI font: cells are short values,
  // not code, and proportional digits read better in a grid.
  font_ = font();
  const QFontMetrics metrics(font_);
  rowHeight_ = std::max(kMinRowHeight, metrics.height() + kRowPadding);
  headerHeight_ = std::max(rowHeight_, metrics.height() + kHeaderPadding);

  setFocusPolicy(Qt::StrongFocus);
  setFrameShape(QFrame::NoFrame);
  setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

  connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
    viewport()->update();
    emit scrolledTo(value);
  });
  connect(horizontalScrollBar(), &QScrollBar::valueChanged, this,
          [this](int) { viewport()->update(); });
}

TableView::~TableView() = default;

void TableView::setContent(const sc::table::Sheet* sheet, const sc::table::TableDiff* diff,
                           bool leftSide, const sc::table::Sheet* otherSheet) {
  sheet_ = sheet;
  otherSheet_ = otherSheet;
  diff_ = diff;
  leftSide_ = leftSide;
  currentRow_ = -1;
  cellDiffCache_.clear();

  const std::size_t rowCount = diff_ != nullptr ? diff_->rows.size() : 0;
  const int digits = static_cast<int>(
      QString::number(static_cast<qulonglong>(std::max<std::size_t>(1, rowCount))).size());
  const QFontMetrics metrics(font_);
  gutterWidth_ = kGutterPadding * 2 + metrics.horizontalAdvance(QLatin1Char('9')) * digits + 1;

  measureColumns();
  verticalScrollBar()->setValue(0);
  horizontalScrollBar()->setValue(0);
  updateScrollBars();
  viewport()->update();
}

void TableView::clearContent() {
  sheet_ = nullptr;
  otherSheet_ = nullptr;
  diff_ = nullptr;
  currentRow_ = -1;
  cellDiffCache_.clear();
  columnWidths_.clear();
  updateScrollBars();
  viewport()->update();
}

int TableView::rowCount() const {
  if (diff_ == nullptr) return 0;
  return static_cast<int>(diff_->rows.size());
}

int TableView::firstVisibleRow() const { return verticalScrollBar()->value(); }

int TableView::visibleRowCount() const {
  if (rowHeight_ <= 0) return 1;
  const int available = viewport()->height() - headerHeight_;
  if (available <= 0) return 1;
  return std::max(1, available / rowHeight_);
}

int TableView::sourceColumn(int displayColumn) const {
  if (diff_ == nullptr || displayColumn < 0 ||
      static_cast<std::size_t>(displayColumn) >= diff_->columns.size()) {
    return -1;
  }
  const sc::table::ColumnPair& pair = diff_->columns[static_cast<std::size_t>(displayColumn)];
  return leftSide_ ? pair.left : pair.right;
}

int TableView::otherColumn(int displayColumn) const {
  if (diff_ == nullptr || displayColumn < 0 ||
      static_cast<std::size_t>(displayColumn) >= diff_->columns.size()) {
    return -1;
  }
  const sc::table::ColumnPair& pair = diff_->columns[static_cast<std::size_t>(displayColumn)];
  return leftSide_ ? pair.right : pair.left;
}

const sc::table::Cell* TableView::cellAt(int row, int displayColumn) const {
  if (sheet_ == nullptr || diff_ == nullptr || row < 0 || row >= rowCount() || displayColumn < 0) {
    return nullptr;
  }
  const sc::table::TableRow& diffRow = diff_->rows[static_cast<std::size_t>(row)];
  if (!rowPresent(diffRow)) return nullptr;
  const int sideIndex = leftSide_ ? diffRow.left : diffRow.right;
  if (sideIndex < 0) return nullptr;
  const int column = sourceColumn(displayColumn);
  if (column < 0) return nullptr;
  return &sheet_->at(static_cast<std::size_t>(sideIndex), static_cast<std::size_t>(column));
}

bool TableView::rowPresent(const sc::table::TableRow& row) const {
  if (leftSide_) {
    if (row.kind == sc::table::RowKind::RightOnly || row.left < 0) return false;
    return true;
  }
  if (row.kind == sc::table::RowKind::LeftOnly || row.right < 0) return false;
  return true;
}

QString TableView::headerTitle(int displayColumn) const {
  if (diff_ == nullptr || displayColumn < 0 ||
      static_cast<std::size_t>(displayColumn) >= diff_->columns.size()) {
    return QString();
  }

  int column = sourceColumn(displayColumn);
  const sc::table::Sheet* titleSheet = sheet_;
  if (column < 0) {
    // The column only exists on the opposite side; borrow its title so that the
    // empty column still identifies what it is aligned with.
    column = otherColumn(displayColumn);
    titleSheet = otherSheet_;
  }
  if (column < 0) return QString();

  const QString fallback = sc::i18n::t("detail.column").arg(column + 1);
  // The core only uses row 0 as a header when both sides have one; with a
  // one-sided file its first row is data, so a placeholder title is correct.
  if (diff_ == nullptr || !diff_->headerUsed || titleSheet == nullptr ||
      titleSheet->rows.empty() || !titleSheet->firstRowIsHeader) {
    return fallback;
  }
  if (static_cast<std::size_t>(column) >= titleSheet->columnCount()) return fallback;
  const std::string text =
      sc::table::cell_text(titleSheet->at(0, static_cast<std::size_t>(column)));
  if (text.empty()) return fallback;
  return QString::fromStdString(text);
}

bool TableView::columnMoved(int displayColumn) const {
  const int column = sourceColumn(displayColumn);
  // The diff lists columns in display order; a difference from that order on
  // this side means the column was moved by the reordering step.
  return column >= 0 && column != displayColumn;
}

int TableView::contentWidth() const {
  int width = gutterWidth_;
  for (const int columnWidth : columnWidths_) width += columnWidth;
  return width;
}

void TableView::measureColumns() {
  columnWidths_.clear();
  if (diff_ == nullptr) return;

  const std::size_t columns = diff_->columns.size();
  columnWidths_.assign(columns, kMinColumnWidth);
  const QFontMetrics metrics(font_);

  for (std::size_t column = 0; column < columns; ++column) {
    // The moved-column marker is painted inside the header cell, so its width
    // has to be part of the column width or the title gets elided.
    const int markerAllowance =
        columnMoved(static_cast<int>(column))
            ? metrics.horizontalAdvance(QStringLiteral("\u25B2")) + kCellPadding
            : 0;
    columnWidths_[column] = metrics.horizontalAdvance(headerTitle(static_cast<int>(column))) +
                            kCellPadding * 2 + kWidthSlack + markerAllowance;
  }

  const int rows = std::min(rowCount(), kMeasuredRows);
  for (int row = 0; row < rows; ++row) {
    for (std::size_t column = 0; column < columns; ++column) {
      const sc::table::Cell* cell = cellAt(row, static_cast<int>(column));
      if (cell == nullptr) continue;
      const QString text = QString::fromStdString(sc::table::cell_text(*cell));
      const int width = metrics.horizontalAdvance(text) + kCellPadding * 2 + kWidthSlack;
      columnWidths_[column] = std::max(columnWidths_[column], width);
    }
  }

  for (int& width : columnWidths_) {
    width = std::clamp(width, kMinColumnWidth, kMaxColumnWidth);
  }
}

void TableView::updateScrollBars() {
  const int rows = rowCount();
  const int visible = visibleRowCount();

  QScrollBar* vertical = verticalScrollBar();
  vertical->setRange(0, std::max(0, rows - visible));
  vertical->setPageStep(std::max(1, visible));
  vertical->setSingleStep(1);

  QScrollBar* horizontal = horizontalScrollBar();
  const int available = std::max(1, viewport()->width());
  horizontal->setRange(0, std::max(0, contentWidth() - available));
  horizontal->setPageStep(available);
  horizontal->setSingleStep(kHorizontalStep);
}

void TableView::setCurrentRow(int row) {
  const int rows = rowCount();
  int clamped = row;
  if (rows == 0 || clamped < 0) {
    clamped = -1;
  } else if (clamped >= rows) {
    clamped = rows - 1;
  }
  if (clamped == currentRow_) return;
  currentRow_ = clamped;
  viewport()->update();
  emit currentRowChanged(currentRow_);
}

int TableView::currentRow() const { return currentRow_; }

void TableView::scrollToRow(int row) {
  if (row < 0) return;
  const int last = std::max(0, rowCount() - 1);
  verticalScrollBar()->setValue(std::min(row, last));
}

QColor TableView::rowTint(sc::table::RowKind kind, bool current) {
  const auto tint = [current](const char* hue, float baseAlpha) {
    return withAlpha(hue, current ? baseAlpha + 0.10F : baseAlpha);
  };
  switch (kind) {
    case sc::table::RowKind::Same:
      // Same rows carry no fill; only the current row gets a subtle marker.
      if (!current) return QColor();
      return withAlpha(sc::ui::tokens::kAccent, 0.10F);
    case sc::table::RowKind::Changed:
      return tint(kChangedHue, 0.12F);
    case sc::table::RowKind::LeftOnly:
      return tint(kLeftOnlyHue, 0.14F);
    case sc::table::RowKind::RightOnly:
      return tint(kRightOnlyHue, 0.14F);
  }
  return QColor();
}

QColor TableView::cellTint(sc::table::RowKind kind) {
  switch (kind) {
    case sc::table::RowKind::Same:
      return QColor();
    case sc::table::RowKind::Changed:
      return withAlpha(kChangedHue, 0.34F);
    case sc::table::RowKind::LeftOnly:
      return withAlpha(kLeftOnlyHue, 0.36F);
    case sc::table::RowKind::RightOnly:
      return withAlpha(kRightOnlyHue, 0.36F);
  }
  return QColor();
}

bool TableView::cellDiffers(int row, int displayColumn) {
  if (diff_ == nullptr || sheet_ == nullptr || otherSheet_ == nullptr || diff_->columns.empty()) {
    return false;
  }
  if (row < 0 || row >= rowCount() || displayColumn < 0 ||
      static_cast<std::size_t>(displayColumn) >= diff_->columns.size()) {
    return false;
  }
  const sc::table::TableRow& diffRow = diff_->rows[static_cast<std::size_t>(row)];
  if (diffRow.kind != sc::table::RowKind::Changed || diffRow.left < 0 || diffRow.right < 0) {
    return false;
  }
  const sc::table::ColumnPair& pair = diff_->columns[static_cast<std::size_t>(displayColumn)];
  if (pair.left < 0 || pair.right < 0) return false;

  const std::uint64_t key = static_cast<std::uint64_t>(row) *
                                static_cast<std::uint64_t>(diff_->columns.size()) +
                            static_cast<std::uint64_t>(displayColumn);
  const auto cached = cellDiffCache_.find(key);
  if (cached != cellDiffCache_.end()) return cached->second;
  if (cellDiffCache_.size() >= kMaxCellCache) cellDiffCache_.clear();

  const sc::table::Sheet* leftSheet = leftSide_ ? sheet_ : otherSheet_;
  const sc::table::Sheet* rightSheet = leftSide_ ? otherSheet_ : sheet_;
  const sc::table::Cell& leftCell = leftSheet->at(static_cast<std::size_t>(diffRow.left),
                                                  static_cast<std::size_t>(pair.left));
  const sc::table::Cell& rightCell = rightSheet->at(static_cast<std::size_t>(diffRow.right),
                                                    static_cast<std::size_t>(pair.right));
  const bool differs = !sc::table::cells_equal(leftCell, rightCell, sc::table::TableOptions{});
  cellDiffCache_.emplace(key, differs);
  return differs;
}

void TableView::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event);

  QPainter painter(viewport());
  painter.fillRect(viewport()->rect(), colorOf(sc::ui::tokens::kBackground));
  if (diff_ == nullptr) return;

  const int gutter = gutterWidth_;
  const int header = headerHeight_;
  const int viewportWidth = viewport()->width();
  const int viewportHeight = viewport()->height();
  if (viewportWidth <= 0 || viewportHeight <= 0) return;

  const QFontMetrics metrics(font_);
  painter.setFont(font_);

  // --- fixed strips -------------------------------------------------------
  painter.fillRect(QRect(0, 0, viewportWidth, header), colorOf(sc::ui::tokens::kSurfaceSunken));
  painter.fillRect(QRect(0, header, gutter, std::max(0, viewportHeight - header)),
                   colorOf(sc::ui::tokens::kSurfaceSunken));

  const int columns = static_cast<int>(columnWidths_.size());
  const int scrollX = horizontalScrollBar()->value();
  const QColor headerTextColor = colorOf(sc::ui::tokens::kTextDim);
  const QColor markerColor = colorOf(sc::ui::tokens::kAccent);

  {
    painter.save();
    painter.setClipRect(QRect(gutter, 0, std::max(0, viewportWidth - gutter), header));
    int x = gutter - scrollX;
    for (int column = 0; column < columns; ++column) {
      const int width = columnWidths_[static_cast<std::size_t>(column)];
      const QRect columnRect(x, 0, width, header);
      if (columnRect.right() >= gutter && columnRect.left() < viewportWidth) {
        const bool moved = columnMoved(column);
        const QString marker = moved ? (sourceColumn(column) > column ? QStringLiteral("\u25B2")
                                                                      : QStringLiteral("\u2192"))
                                     : QString();
        int textWidth = width - kCellPadding * 2;
        if (moved) textWidth -= metrics.horizontalAdvance(marker) + kCellPadding;
        if (textWidth > 0) {
          painter.setPen(headerTextColor);
          const QString shown = metrics.elidedText(headerTitle(column), Qt::ElideRight, textWidth);
          painter.drawText(QRect(x + kCellPadding, 0, textWidth, header),
                           static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter), shown);
        }
        if (moved) {
          painter.setPen(markerColor);
          painter.drawText(QRect(x + kCellPadding, 0, width - kCellPadding * 2, header),
                           static_cast<int>(Qt::AlignRight | Qt::AlignVCenter), marker);
        }
      }
      x += width;
    }
    painter.restore();
  }

  painter.setPen(colorOf(sc::ui::tokens::kBorder));
  painter.drawLine(gutter - 1, 0, gutter - 1, viewportHeight);
  painter.drawLine(0, header - 1, viewportWidth, header - 1);

  // --- rows ---------------------------------------------------------------
  const int rows = rowCount();
  const int first = firstVisibleRow();
  const int visible = visibleRowCount();
  const int last = std::min(rows, first + visible + 1);
  const QColor textColor = colorOf(sc::ui::tokens::kText);
  const QColor numberColor = colorOf(sc::ui::tokens::kTextDim);
  const QColor numberColorCurrent = colorOf(sc::ui::tokens::kText);

  // Row backgrounds and row numbers; the cells are painted in a second pass
  // under a clip rect so that a horizontally scrolled cell cannot paint over
  // the fixed gutter or the header.
  for (int row = first; row < last; ++row) {
    const sc::table::TableRow& diffRow = diff_->rows[static_cast<std::size_t>(row)];
    if (!rowPresent(diffRow)) continue;  // missing side: paint nothing at all
    const int sideIndex = leftSide_ ? diffRow.left : diffRow.right;
    const int y = header + (row - first) * rowHeight_;
    const bool current = row == currentRow_;

    const QColor tint = rowTint(diffRow.kind, current);
    if (tint.isValid()) {
      painter.fillRect(QRect(gutter, y, std::max(0, viewportWidth - gutter), rowHeight_), tint);
    }

    painter.setPen(current ? numberColorCurrent : numberColor);
    painter.drawText(QRect(0, y, gutter - kGutterPadding, rowHeight_),
                     static_cast<int>(Qt::AlignRight | Qt::AlignVCenter),
                     QString::number(sideIndex + 1));
  }

  {
    painter.save();
    painter.setClipRect(QRect(gutter, header, std::max(0, viewportWidth - gutter),
                              std::max(0, viewportHeight - header)));
    painter.setPen(textColor);

    for (int row = first; row < last; ++row) {
      const sc::table::TableRow& diffRow = diff_->rows[static_cast<std::size_t>(row)];
      if (!rowPresent(diffRow)) continue;
      const int y = header + (row - first) * rowHeight_;
      int x = gutter - scrollX;
      for (int column = 0; column < columns; ++column) {
        const int width = columnWidths_[static_cast<std::size_t>(column)];
        const QRect cellRect(x, y, width, rowHeight_);
        if (cellRect.right() >= gutter && cellRect.left() < viewportWidth) {
          if (diffRow.kind == sc::table::RowKind::Changed && cellDiffers(row, column)) {
            const QColor tint = cellTint(diffRow.kind);
            if (tint.isValid()) painter.fillRect(cellRect, tint);
          }
          const sc::table::Cell* cell = cellAt(row, column);
          if (cell != nullptr) {
            const QString text = QString::fromStdString(sc::table::cell_text(*cell));
            if (!text.isEmpty()) {
              const int alignment = (cell->kind == sc::table::CellKind::Number ||
                                     cell->kind == sc::table::CellKind::Date)
                                        ? static_cast<int>(Qt::AlignRight | Qt::AlignVCenter)
                                        : static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
              painter.setPen(textColor);
              const QString shown =
                  metrics.elidedText(text, Qt::ElideRight, std::max(0, width - kCellPadding * 2));
              painter.drawText(QRect(x + kCellPadding, y, std::max(0, width - kCellPadding * 2),
                                     rowHeight_),
                               alignment, shown);
            }
          }
        }
        x += width;
      }
    }

    // Column separators are painted on top of the row tint so a tinted row still
    // reads as a grid.
    painter.setPen(withAlpha(sc::ui::tokens::kBorder, 0.55F));
    int x = gutter - scrollX;
    for (int column = 0; column < columns; ++column) {
      x += columnWidths_[static_cast<std::size_t>(column)];
      if (x >= gutter && x < viewportWidth) {
        painter.drawLine(x, header, x, viewportHeight);
      }
    }
    painter.restore();
  }
}

void TableView::resizeEvent(QResizeEvent* event) {
  QAbstractScrollArea::resizeEvent(event);
  updateScrollBars();
  viewport()->update();
}

void TableView::mousePressEvent(QMouseEvent* event) {
  QAbstractScrollArea::mousePressEvent(event);
  if (event->button() != Qt::LeftButton) return;
  const int rows = rowCount();
  if (rows == 0) return;

  const int y = static_cast<int>(event->position().y());
  if (y < headerHeight_) return;
  const int clicked =
      firstVisibleRow() + (y - headerHeight_) / std::max(1, rowHeight_);
  if (clicked < 0 || clicked >= rows) return;
  setFocus(Qt::MouseFocusReason);
  setCurrentRow(clicked);
  event->accept();
}

void TableView::wheelEvent(QWheelEvent* event) {
  const int delta = event->angleDelta().y();
  if (delta == 0) {
    QAbstractScrollArea::wheelEvent(event);
    return;
  }
  const int notches = std::max(1, std::abs(delta) / 120);
  const int step = notches * kWheelRows;
  QScrollBar* bar = verticalScrollBar();
  const int value = std::clamp(bar->value() + (delta > 0 ? -step : step), bar->minimum(),
                               bar->maximum());
  bar->setValue(value);
  event->accept();
}

void TableView::scrollContentsBy(int dx, int dy) {
  // The default implementation blits the viewport by the scroll bar delta; with
  // a row-based vertical range that would be a one-pixel shift per row.
  Q_UNUSED(dx);
  Q_UNUSED(dy);
  viewport()->update();
}
