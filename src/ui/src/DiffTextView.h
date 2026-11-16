#pragma once

#include <QAbstractScrollArea>
#include <QColor>
#include <QFont>

#include <unordered_map>
#include <vector>

#include "supercompare/text/diff.hpp"

class QMouseEvent;
class QPaintEvent;
class QPainter;
class QResizeEvent;

/// Virtualised, custom painted side-by-side text view.
///
/// The widget never creates one item per line: it paints only the rows that are
/// currently visible, so a 100k-line file costs a screenful of painting per
/// frame instead of 100k widgets. The vertical scroll bar is expressed in rows
/// (not pixels) because every row has the same fixed height.
///
/// The view is given the `TextDiff` produced by the core plus the document of
/// its own side. `otherDoc` is the opposite document; it is only needed to
/// highlight the changed characters inside a `Changed` row, because
/// `sc::text::diff_words()` takes both lines.
class DiffTextView final : public QAbstractScrollArea {
  Q_OBJECT

 public:
  explicit DiffTextView(QWidget* parent = nullptr);
  ~DiffTextView() override;

  /// Points the view at `doc`/`diff`, which must outlive the view. `leftSide`
  /// selects whether the left or the right line of each row is shown.
  ///
  /// `otherDoc` is optional and only feeds character-level highlighting: the
  /// contract `setContent()` API carries this side's document alone, while
  /// `diff_words()` needs both lines of a `Changed` row.
  void setContent(const sc::text::TextDocument* doc, const sc::text::TextDiff* diff,
                  bool leftSide, const sc::text::TextDocument* otherDoc = nullptr);
  void clearContent();

  /// Scrolls so that `row` is the first visible row (clamped to the last
  /// scrollable position).
  void scrollToRow(int row);
  /// Row index of the first visible row.
  int firstVisibleRow() const;
  /// Row index in `TextDiff::rows`; -1 when no row is current.
  int currentRow() const;
  void setCurrentRow(int row);
  /// Fixed height of one row in pixels.
  int rowHeight() const;

 signals:
  /// Emitted whenever the first visible row changes, with its row index.
  void scrolledTo(int row);
  /// Emitted by clicking a row and by setCurrentRow().
  void currentRowChanged(int row);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void scrollContentsBy(int dx, int dy) override;

 private:
  int rowCount() const;
  int visibleRowCount() const;
  /// Gutter width in pixels, from the widest line number currently visible.
  int gutterWidth() const;
  /// Line number shown in the gutter for `row`, or 0 when this side has no line.
  int lineNumberAt(int row) const;
  void updateScrollBars();

  /// Paints the text of one row at `x`/`y`; returns the painted width in pixels.
  int paintLine(QPainter& painter, int row, int x, int y, int baselineOffset);
  const sc::text::LineWordDiff& wordDiffFor(int row);
  static QColor rowTint(sc::text::RowKind kind, bool current);

  const sc::text::TextDocument* document_ = nullptr;
  const sc::text::TextDocument* otherDocument_ = nullptr;
  const sc::text::TextDiff* diff_ = nullptr;
  bool leftSide_ = true;

  QFont font_;
  int rowHeight_ = 20;
  int currentRow_ = -1;
  /// Running maximum text width in pixels; grows lazily as rows are painted.
  int contentWidth_ = 0;
  std::unordered_map<int, sc::text::LineWordDiff> wordCache_;
};
