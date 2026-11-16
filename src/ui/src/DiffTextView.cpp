#include "DiffTextView.h"

#include <QFontDatabase>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QScrollBar>
#include <QString>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "theme.h"

namespace {

/// Padding between the gutter border and the line number, and between the
/// gutter border and the line text, in pixels.
constexpr int kGutterPadding = 8;
constexpr int kTextLeftPad = 8;
/// Vertical padding added to the font height to get the fixed row height.
constexpr int kRowPadding = 4;
constexpr int kMinRowHeight = 18;
/// Character-level highlight results are kept for at most this many rows; a
/// full repaint of a huge file must not grow the cache without bound.
constexpr std::size_t kMaxWordCache = 2000;
/// Horizontal scroll step, in characters.
constexpr int kHorizontalStepChars = 4;

/// Row background hues from the design tokens of the detail window.
constexpr char kChangedHue[] = "#D29922";  // amber
constexpr char kLeftOnlyHue[] = "#F85149"; // red
constexpr char kRightOnlyHue[] = "#2EA043";  // green

QColor colorOf(const char* hex) { return QColor::fromString(QLatin1String(hex)); }

QColor withAlpha(const char* hex, float alpha) {
  QColor color = colorOf(hex);
  color.setAlphaF(alpha);
  return color;
}

}  // namespace

DiffTextView::DiffTextView(QWidget* parent) : QAbstractScrollArea(parent) {
  // A fixed font keeps the row height and the gutter width stable; the design
  // token is in pixels, so the view does not follow the UI font size.
  font_ = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  font_.setPixelSize(std::max(10, sc::ui::tokens::kMonoFontPx));
  font_.setStyleHint(QFont::Monospace);
  const QFontMetrics metrics(font_);
  rowHeight_ = std::max(kMinRowHeight, metrics.height() + kRowPadding);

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

DiffTextView::~DiffTextView() = default;

void DiffTextView::setContent(const sc::text::TextDocument* doc, const sc::text::TextDiff* diff,
                              bool leftSide, const sc::text::TextDocument* otherDoc) {
  document_ = doc;
  otherDocument_ = otherDoc;
  diff_ = diff;
  leftSide_ = leftSide;
  currentRow_ = -1;
  contentWidth_ = 0;
  wordCache_.clear();
  verticalScrollBar()->setValue(0);
  horizontalScrollBar()->setValue(0);
  updateScrollBars();
  viewport()->update();
}

void DiffTextView::clearContent() {
  document_ = nullptr;
  otherDocument_ = nullptr;
  diff_ = nullptr;
  currentRow_ = -1;
  contentWidth_ = 0;
  wordCache_.clear();
  updateScrollBars();
  viewport()->update();
}

int DiffTextView::rowCount() const {
  if (diff_ == nullptr) return 0;
  return static_cast<int>(diff_->rows.size());
}

int DiffTextView::visibleRowCount() const {
  if (rowHeight_ <= 0 || viewport()->height() <= 0) return 1;
  return std::max(1, viewport()->height() / rowHeight_);
}

int DiffTextView::firstVisibleRow() const { return verticalScrollBar()->value(); }

int DiffTextView::currentRow() const { return currentRow_; }

int DiffTextView::rowHeight() const { return rowHeight_; }

int DiffTextView::lineNumberAt(int row) const {
  if (diff_ == nullptr || row < 0 || row >= rowCount()) return 0;
  const sc::text::Row& diffRow = diff_->rows[static_cast<std::size_t>(row)];
  const std::uint32_t line = leftSide_ ? diffRow.left : diffRow.right;
  if (line == sc::text::kNoLine) return 0;
  return static_cast<int>(line) + 1;
}

int DiffTextView::gutterWidth() const {
  const int first = verticalScrollBar()->value();
  const int last = std::min(rowCount(), first + visibleRowCount() + 1);
  int largest = 1;
  for (int row = first; row < last; ++row) {
    largest = std::max(largest, lineNumberAt(row));
  }
  const int digits = static_cast<int>(QString::number(largest).size());
  const QFontMetrics metrics(font_);
  return kGutterPadding * 2 + metrics.horizontalAdvance(QLatin1Char('9')) * digits + 1;
}

void DiffTextView::updateScrollBars() {
  const int rows = rowCount();
  const int visible = visibleRowCount();

  QScrollBar* vertical = verticalScrollBar();
  vertical->setRange(0, std::max(0, rows - visible));
  vertical->setPageStep(std::max(1, visible));
  vertical->setSingleStep(1);

  QScrollBar* horizontal = horizontalScrollBar();
  const int available = std::max(1, viewport()->width() - gutterWidth() - kTextLeftPad);
  horizontal->setRange(0, std::max(0, contentWidth_ - available));
  horizontal->setPageStep(available);
  const QFontMetrics metrics(font_);
  horizontal->setSingleStep(
      std::max(8, metrics.horizontalAdvance(QLatin1Char(' ')) * kHorizontalStepChars));
}

void DiffTextView::setCurrentRow(int row) {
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

void DiffTextView::scrollToRow(int row) {
  if (row < 0) return;
  const int last = std::max(0, rowCount() - 1);
  verticalScrollBar()->setValue(std::min(row, last));
}

QColor DiffTextView::rowTint(sc::text::RowKind kind, bool current) {
  const auto tint = [current](const char* hue, float baseAlpha) {
    QColor color = withAlpha(hue, current ? baseAlpha + 0.10F : baseAlpha);
    return color;
  };
  switch (kind) {
    case sc::text::RowKind::Same:
      // Same rows carry no fill; only the current row gets a subtle marker.
      if (!current) return QColor();
      return withAlpha(sc::ui::tokens::kAccent, 0.10F);
    case sc::text::RowKind::Changed:
      return tint(kChangedHue, 0.12F);
    case sc::text::RowKind::LeftOnly:
      return tint(kLeftOnlyHue, 0.14F);
    case sc::text::RowKind::RightOnly:
      return tint(kRightOnlyHue, 0.14F);
  }
  return QColor();
}

const sc::text::LineWordDiff& DiffTextView::wordDiffFor(int row) {
  const auto cached = wordCache_.find(row);
  if (cached != wordCache_.end()) return cached->second;
  if (wordCache_.size() >= kMaxWordCache) wordCache_.clear();

  sc::text::LineWordDiff computed;
  if (document_ != nullptr && otherDocument_ != nullptr && diff_ != nullptr && row >= 0 &&
      row < rowCount()) {
    const sc::text::Row& diffRow = diff_->rows[static_cast<std::size_t>(row)];
    if (diffRow.left != sc::text::kNoLine && diffRow.right != sc::text::kNoLine) {
      const sc::text::TextDocument& leftDoc = leftSide_ ? *document_ : *otherDocument_;
      const sc::text::TextDocument& rightDoc = leftSide_ ? *otherDocument_ : *document_;
      computed = sc::text::diff_words(leftDoc.line(diffRow.left), rightDoc.line(diffRow.right));
    }
  }
  const auto inserted = wordCache_.emplace(row, std::move(computed));
  return inserted.first->second;
}

int DiffTextView::paintLine(QPainter& painter, int row, int x, int y, int baselineOffset) {
  if (document_ == nullptr || diff_ == nullptr) return 0;
  const sc::text::Row& diffRow = diff_->rows[static_cast<std::size_t>(row)];
  const std::uint32_t line = leftSide_ ? diffRow.left : diffRow.right;
  if (line == sc::text::kNoLine || static_cast<std::size_t>(line) >= document_->line_count()) {
    return 0;
  }

  const QFontMetrics metrics(font_);
  const std::string_view raw = document_->line(line);
  const int baseline = y + baselineOffset;

  if (diffRow.kind != sc::text::RowKind::Changed) {
    const QString whole = QString::fromUtf8(raw.data(), static_cast<int>(raw.size()));
    painter.drawText(x, baseline, whole);
    return metrics.horizontalAdvance(whole);
  }

  const sc::text::LineWordDiff& wordDiff = wordDiffFor(row);
  const std::vector<sc::text::Span>& spans = leftSide_ ? wordDiff.left : wordDiff.right;
  if (spans.empty()) {
    const QString whole = QString::fromUtf8(raw.data(), static_cast<int>(raw.size()));
    painter.drawText(x, baseline, whole);
    return metrics.horizontalAdvance(whole);
  }

  const QColor changedBackground = withAlpha(kChangedHue, 0.35F);
  int cursor = x;
  for (const sc::text::Span& span : spans) {
    if (span.start > raw.size() || span.length > raw.size() - span.start) continue;
    const QString segment =
        QString::fromUtf8(raw.data() + span.start, static_cast<int>(span.length));
    const int advance = metrics.horizontalAdvance(segment);
    if (span.changed && advance > 0) {
      painter.fillRect(QRect(cursor, y, advance, rowHeight_), changedBackground);
    }
    painter.drawText(cursor, baseline, segment);
    cursor += advance;
  }
  return cursor - x;
}

void DiffTextView::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event);

  QPainter painter(viewport());
  painter.fillRect(viewport()->rect(), colorOf(sc::ui::tokens::kBackground));

  const int rows = rowCount();
  if (rows == 0) return;

  const QFontMetrics metrics(font_);
  const int first = verticalScrollBar()->value();
  const int last = std::min(rows, first + visibleRowCount() + 1);
  const int gutter = gutterWidth();

  // The gutter stays put while the text scrolls horizontally underneath it.
  painter.fillRect(QRect(0, 0, gutter, viewport()->height()),
                   colorOf(sc::ui::tokens::kSurfaceSunken));
  painter.setPen(colorOf(sc::ui::tokens::kBorder));
  painter.drawLine(gutter - 1, 0, gutter - 1, viewport()->height());

  const int textX = gutter + kTextLeftPad - horizontalScrollBar()->value();
  const int baselineOffset = (rowHeight_ - metrics.height()) / 2 + metrics.ascent();
  const QColor numberColor = colorOf(sc::ui::tokens::kTextDim);
  const QColor numberColorCurrent = colorOf(sc::ui::tokens::kText);
  const QColor textColor = colorOf(sc::ui::tokens::kText);

  bool contentWidthGrew = false;
  painter.setFont(font_);

  for (int row = first; row < last; ++row) {
    const int y = (row - first) * rowHeight_;
    const sc::text::Row& diffRow = diff_->rows[static_cast<std::size_t>(row)];
    const bool current = row == currentRow_;

    const QColor tint = rowTint(diffRow.kind, current);
    if (tint.isValid()) {
      painter.fillRect(QRect(0, y, viewport()->width(), rowHeight_), tint);
    }

    const int number = lineNumberAt(row);
    if (number > 0) {
      painter.setPen(current ? numberColorCurrent : numberColor);
      painter.drawText(QRect(0, y, gutter - kGutterPadding, rowHeight_),
                       static_cast<int>(Qt::AlignRight | Qt::AlignVCenter),
                       QString::number(number));
    }

    painter.setPen(textColor);
    const int paintedWidth = paintLine(painter, row, textX, y, baselineOffset);
    if (paintedWidth > contentWidth_) {
      contentWidth_ = paintedWidth;
      contentWidthGrew = true;
    }
  }

  // The lazy running maximum can make the horizontal range larger; do it after
  // painting so the visible rows are measured first.
  if (contentWidthGrew) updateScrollBars();
}

void DiffTextView::resizeEvent(QResizeEvent* event) {
  QAbstractScrollArea::resizeEvent(event);
  updateScrollBars();
  viewport()->update();
}

void DiffTextView::mousePressEvent(QMouseEvent* event) {
  QAbstractScrollArea::mousePressEvent(event);
  if (event->button() != Qt::LeftButton || rowCount() == 0) return;
  const int clicked =
      firstVisibleRow() + static_cast<int>(event->position().y()) / std::max(1, rowHeight_);
  if (clicked < 0 || clicked >= rowCount()) return;
  setFocus(Qt::MouseFocusReason);
  setCurrentRow(clicked);
  event->accept();
}

void DiffTextView::scrollContentsBy(int dx, int dy) {
  // The default implementation blits the viewport by the scroll bar delta; with
  // a row-based vertical range that would be a one-pixel shift per row.
  Q_UNUSED(dx);
  Q_UNUSED(dy);
  viewport()->update();
}
