#include "DetailWindow.h"

#include <QCheckBox>
#include <QColor>
#include <QFont>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QList>
#include <QMetaObject>
#include <QPaintEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSizePolicy>
#include <QSplitter>
#include <QStackedWidget>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "DiffTextView.h"
#include "theme.h"
#include "supercompare/text/diff.hpp"

struct DetailWindow::LoadResult {
  std::unique_ptr<sc::text::TextDocument> left;
  std::unique_ptr<sc::text::TextDocument> right;
  std::string leftError;
  std::string rightError;
};

namespace {

/// Loads one side on the worker thread. An empty path means "this side does not
/// exist" and yields an empty document; read failures are reported in `error`
/// instead of propagating out of the thread.
std::unique_ptr<sc::text::TextDocument> loadDocument(const std::filesystem::path& path,
                                                     std::string& error) {
  auto document = std::make_unique<sc::text::TextDocument>();
  if (path.empty()) return document;
  try {
    *document = sc::text::TextDocument::load(path);
  } catch (const std::exception& exception) {
    error = exception.what() != nullptr ? exception.what() : "unknown error";
    document.reset();
  } catch (...) {
    error = "unknown error";
    document.reset();
  }
  return document;
}

/// A QLabel that draws its full text elided in the middle, keeping the full
/// value in a tooltip. QLabel itself has no elide support outside item views.
class ElidedLabel final : public QLabel {
 public:
  explicit ElidedLabel(QWidget* parent = nullptr) : QLabel(parent) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  }

  void setFullText(const QString& text) {
    fullText_ = text;
    setToolTip(text);
    update();
  }

  void setDim(bool dim) {
    dim_ = dim;
    update();
  }

 protected:
  void paintEvent(QPaintEvent* event) override {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setFont(font());
    painter.setPen(QColor::fromString(QLatin1String(
        dim_ ? sc::ui::tokens::kTextDim : sc::ui::tokens::kText)));
    const QRect area = contentsRect();
    const QString shown = fontMetrics().elidedText(fullText_, Qt::ElideMiddle, area.width());
    painter.drawText(area, static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter), shown);
  }

 private:
  QString fullText_;
  bool dim_ = false;
};

}  // namespace

DetailWindow::DetailWindow(const QString& leftPath, const QString& rightPath,
                           const QString& displayName, QWidget* parent)
    : QWidget(parent), leftPath_(leftPath), rightPath_(rightPath), displayName_(displayName) {
  setAttribute(Qt::WA_DeleteOnClose);
  setWindowTitle(displayName_.isEmpty()
                     ? QStringLiteral("SuperCompare 0.3")
                     : QStringLiteral("%1 \u2014 SuperCompare 0.3").arg(displayName_));
  resize(1120, 720);
  setMinimumSize(680, 420);

  buildUi();
  connectSignals();
  startLoading();
}

DetailWindow::~DetailWindow() {
  closing_ = true;
  // The views must not be painted against documents that are about to die; the
  // widgets themselves are destroyed later, by the QWidget destructor.
  if (leftView_ != nullptr) leftView_->clearContent();
  if (rightView_ != nullptr) rightView_->clearContent();
  if (loadThread_.joinable()) loadThread_.join();
}

void DetailWindow::buildUi() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // --- header: paths and navigation ---------------------------------------
  auto* header = new QWidget(this);
  header->setObjectName(QStringLiteral("detailHeader"));
  header->setStyleSheet(
      QStringLiteral("QWidget#detailHeader { background: %1; border-bottom: 1px solid %2; }")
          .arg(QLatin1String(sc::ui::tokens::kSurface),
               QLatin1String(sc::ui::tokens::kBorder)));
  auto* headerLayout = new QVBoxLayout(header);
  headerLayout->setContentsMargins(12, 8, 12, 8);
  headerLayout->setSpacing(6);

  auto* paths = new QHBoxLayout();
  paths->setContentsMargins(0, 0, 0, 0);
  paths->setSpacing(8);

  auto* leftLabel = new ElidedLabel(header);
  leftLabel->setFullText(leftPath_.isEmpty() ? QStringLiteral("（左侧无此文件）") : leftPath_);
  leftLabel->setDim(true);
  paths->addWidget(leftLabel, 1);

  auto* divider = new QLabel(QStringLiteral("\u21C4"), header);  // "⇄"
  divider->setAlignment(Qt::AlignCenter);
  divider->setFixedWidth(26);
  divider->setStyleSheet(
      QStringLiteral("color: %1;").arg(QLatin1String(sc::ui::tokens::kTextDisabled)));
  divider->setToolTip(QStringLiteral("左 / 右"));
  paths->addWidget(divider);

  auto* rightLabel = new ElidedLabel(header);
  rightLabel->setFullText(rightPath_.isEmpty() ? QStringLiteral("（右侧无此文件）") : rightPath_);
  rightLabel->setDim(true);
  paths->addWidget(rightLabel, 1);

  headerLayout->addLayout(paths);

  auto* controls = new QHBoxLayout();
  controls->setContentsMargins(0, 0, 0, 0);
  controls->setSpacing(6);

  previousButton_ = new QPushButton(QStringLiteral("上一处"), header);
  previousButton_->setToolTip(QStringLiteral("上一处 (Shift+F7)"));
  controls->addWidget(previousButton_);

  nextButton_ = new QPushButton(QStringLiteral("下一处"), header);
  nextButton_->setToolTip(QStringLiteral("下一处 (F7)"));
  controls->addWidget(nextButton_);

  controls->addSpacing(8);

  differenceLabel_ = new QLabel(QStringLiteral("第 0 / 0 处差异"), header);
  differenceLabel_->setProperty("dim", true);
  controls->addWidget(differenceLabel_);

  controls->addStretch(1);

  syncScrollCheck_ = new QCheckBox(QStringLiteral("滚动联动"), header);
  syncScrollCheck_->setChecked(true);
  syncScrollCheck_->setToolTip(QStringLiteral("左右视图垂直滚动联动"));
  controls->addWidget(syncScrollCheck_);

  auto* settingsButton = new QPushButton(QStringLiteral("对比设置"), header);
  settingsButton->setEnabled(false);
  settingsButton->setToolTip(QStringLiteral("M3"));
  controls->addWidget(settingsButton);

  headerLayout->addLayout(controls);
  root->addWidget(header, 0);

  // --- content ------------------------------------------------------------
  stack_ = new QStackedWidget(this);

  statusPage_ = new QWidget(stack_);
  auto* statusLayout = new QVBoxLayout(statusPage_);
  statusLayout->setContentsMargins(32, 32, 32, 32);
  statusLabel_ = new QLabel(statusPage_);
  statusLabel_->setAlignment(Qt::AlignCenter);
  statusLabel_->setWordWrap(true);
  statusLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  statusLayout->addWidget(statusLabel_, 1);
  stack_->addWidget(statusPage_);

  contentPage_ = new QWidget(stack_);
  auto* contentLayout = new QVBoxLayout(contentPage_);
  contentLayout->setContentsMargins(0, 0, 0, 0);
  contentLayout->setSpacing(0);

  bannerLabel_ = new QLabel(contentPage_);
  bannerLabel_->setObjectName(QStringLiteral("detailBanner"));
  bannerLabel_->setWordWrap(false);
  bannerLabel_->setStyleSheet(
      QStringLiteral("QLabel#detailBanner { background: rgba(210, 153, 34, 0.12); color: %1; "
                     "padding: 3px 10px; border-bottom: 1px solid %2; }")
          .arg(QLatin1String(sc::ui::tokens::kStatusNewer),
               QLatin1String(sc::ui::tokens::kBorder)));
  bannerLabel_->setVisible(false);
  contentLayout->addWidget(bannerLabel_, 0);

  splitter_ = new QSplitter(Qt::Horizontal, contentPage_);
  splitter_->setHandleWidth(6);
  splitter_->setChildrenCollapsible(false);
  leftView_ = new DiffTextView(splitter_);
  rightView_ = new DiffTextView(splitter_);
  splitter_->addWidget(leftView_);
  splitter_->addWidget(rightView_);
  splitter_->setStretchFactor(0, 1);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes(QList<int>{560, 560});
  contentLayout->addWidget(splitter_, 1);
  stack_->addWidget(contentPage_);

  root->addWidget(stack_, 1);
}

void DetailWindow::connectSignals() {
  connect(previousButton_, &QPushButton::clicked, this, [this]() { goToDifference(-1); });
  connect(nextButton_, &QPushButton::clicked, this, [this]() { goToDifference(1); });

  auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F7), this);
  connect(nextShortcut, &QShortcut::activated, this, [this]() { goToDifference(1); });
  auto* previousShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F7), this);
  connect(previousShortcut, &QShortcut::activated, this, [this]() { goToDifference(-1); });

  connect(leftView_, &DiffTextView::currentRowChanged, this,
          [this](int row) { handleCurrentRowChanged(leftView_, row); });
  connect(rightView_, &DiffTextView::currentRowChanged, this,
          [this](int row) { handleCurrentRowChanged(rightView_, row); });

  syncScroll(leftView_, rightView_);
  syncScroll(rightView_, leftView_);
}

void DetailWindow::syncScroll(DiffTextView* from, DiffTextView* to) {
  connect(from->verticalScrollBar(), &QScrollBar::valueChanged, this, [this, to](int value) {
    if (syncingScroll_ || syncScrollCheck_ == nullptr || !syncScrollCheck_->isChecked()) return;
    syncingScroll_ = true;
    to->verticalScrollBar()->setValue(value);
    syncingScroll_ = false;
  });
}

void DetailWindow::startLoading() {
  stack_->setCurrentWidget(statusPage_);
  statusLabel_->setStyleSheet(QString());
  statusLabel_->setText(QStringLiteral("正在加载…"));
  updateNavigationButtons();

  auto result = std::make_shared<LoadResult>();
  const std::filesystem::path leftPath(leftPath_.toStdWString());
  const std::filesystem::path rightPath(rightPath_.toStdWString());

  try {
    loadThread_ = std::thread([this, result, leftPath, rightPath]() {
      result->left = loadDocument(leftPath, result->leftError);
      result->right = loadDocument(rightPath, result->rightError);
      QMetaObject::invokeMethod(
          this, [this, result]() { finishLoading(result); }, Qt::QueuedConnection);
    });
  } catch (const std::exception& exception) {
    showStatusMessage(
        QStringLiteral("无法启动加载线程：%1").arg(QString::fromStdString(exception.what())), true);
  }
}

void DetailWindow::finishLoading(const std::shared_ptr<LoadResult>& result) {
  if (loadThread_.joinable()) loadThread_.join();
  if (closing_ || result == nullptr) return;

  QStringList errors;
  if (!result->leftError.empty()) {
    errors << QStringLiteral("左侧：%1\n%2")
                  .arg(leftPath_, QString::fromStdString(result->leftError));
  }
  if (!result->rightError.empty()) {
    errors << QStringLiteral("右侧：%1\n%2")
                  .arg(rightPath_, QString::fromStdString(result->rightError));
  }
  if (!errors.isEmpty()) {
    showStatusMessage(QStringLiteral("无法读取文件\n\n%1").arg(errors.join(QStringLiteral("\n\n"))),
                      true);
    return;
  }
  if (result->left == nullptr || result->right == nullptr) {
    showStatusMessage(QStringLiteral("无法读取文件"), true);
    return;
  }

  leftDocument_ = std::move(result->left);
  rightDocument_ = std::move(result->right);

  if (leftDocument_->binary() || rightDocument_->binary()) {
    showStatusMessage(QStringLiteral("二进制文件，暂不支持文本对比"), false);
    return;
  }

  diff_ = std::make_unique<sc::text::TextDiff>(sc::text::diff(*leftDocument_, *rightDocument_));

  differenceRows_.clear();
  for (std::size_t index = 0; index < diff_->rows.size(); ++index) {
    if (diff_->rows[index].kind != sc::text::RowKind::Same) {
      differenceRows_.push_back(static_cast<int>(index));
    }
  }

  leftView_->setContent(leftDocument_.get(), diff_.get(), /*leftSide=*/true,
                        rightDocument_.get());
  rightView_->setContent(rightDocument_.get(), diff_.get(), /*leftSide=*/false,
                         leftDocument_.get());

  updateBanner();
  stack_->setCurrentWidget(contentPage_);
  updateNavigationButtons();
  currentDifference_ = -1;
  updateDifferenceLabel();
  if (!differenceRows_.empty()) jumpToDifference(0);
}

void DetailWindow::showStatusMessage(const QString& text, bool error) {
  statusLabel_->setText(text);
  statusLabel_->setStyleSheet(
      QStringLiteral("color: %1;")
          .arg(QLatin1String(error ? sc::ui::tokens::kStatusDifferent
                                   : sc::ui::tokens::kTextDim)));
  stack_->setCurrentWidget(statusPage_);
  updateNavigationButtons();
}

void DetailWindow::updateBanner() {
  QStringList notes;
  const auto addNotes = [&notes](const sc::text::TextDocument& document, const QString& side) {
    if (document.truncated()) notes << QStringLiteral("%1文件过大，已截断显示").arg(side);
    if (document.converted_gb18030()) notes << QStringLiteral("%1文件按 GB18030 解码").arg(side);
  };
  if (leftDocument_ != nullptr) addNotes(*leftDocument_, QStringLiteral("左侧"));
  if (rightDocument_ != nullptr) addNotes(*rightDocument_, QStringLiteral("右侧"));
  bannerLabel_->setText(notes.join(QStringLiteral("；")));
  bannerLabel_->setVisible(!notes.isEmpty());
}

void DetailWindow::updateDifferenceLabel() {
  const int total = static_cast<int>(differenceRows_.size());
  const int current = currentDifference_ >= 0 ? currentDifference_ + 1 : 0;
  differenceLabel_->setText(QStringLiteral("第 %1 / %2 处差异").arg(current).arg(total));
}

void DetailWindow::updateNavigationButtons() {
  const bool hasDifferences = !differenceRows_.empty();
  previousButton_->setEnabled(hasDifferences);
  nextButton_->setEnabled(hasDifferences);
}

int DetailWindow::indexOfDifferenceRow(int row) const {
  const auto found = std::lower_bound(differenceRows_.begin(), differenceRows_.end(), row);
  if (found == differenceRows_.end() || *found != row) return -1;
  return static_cast<int>(found - differenceRows_.begin());
}

void DetailWindow::goToDifference(int delta) {
  const int total = static_cast<int>(differenceRows_.size());
  if (total == 0 || delta == 0) return;
  if (currentDifference_ < 0 || currentDifference_ >= total) {
    currentDifference_ = delta > 0 ? 0 : total - 1;
  } else {
    currentDifference_ = ((currentDifference_ + delta) % total + total) % total;
  }
  jumpToDifference(currentDifference_);
}

void DetailWindow::jumpToDifference(int index) {
  const int total = static_cast<int>(differenceRows_.size());
  if (index < 0 || index >= total) return;
  currentDifference_ = index;
  const int row = differenceRows_[static_cast<std::size_t>(index)];
  leftView_->setCurrentRow(row);
  rightView_->setCurrentRow(row);
  leftView_->scrollToRow(row);
  rightView_->scrollToRow(row);
  updateDifferenceLabel();
}

void DetailWindow::handleCurrentRowChanged(DiffTextView* source, int row) {
  if (syncingCurrent_) return;
  syncingCurrent_ = true;
  if (source == leftView_) {
    rightView_->setCurrentRow(row);
  } else {
    leftView_->setCurrentRow(row);
  }
  syncingCurrent_ = false;

  const int index = indexOfDifferenceRow(row);
  if (index >= 0) {
    currentDifference_ = index;
    updateDifferenceLabel();
  }
}
