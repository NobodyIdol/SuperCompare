#include "DetailWindow.h"

#include <QAbstractScrollArea>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QFileInfo>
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
#include <QStyle>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "supercompare/i18n/language_manager.hpp"
#include "DiffTextView.h"
#include "TableView.h"
#include "theme.h"
#include "supercompare/table/diff.hpp"
#include "supercompare/table/types.hpp"
#include "supercompare/text/diff.hpp"
#include "supercompare/version.hpp"

struct DetailWindow::LoadResult {
  std::unique_ptr<sc::text::TextDocument> left;
  std::unique_ptr<sc::text::TextDocument> right;
  std::string leftError;
  std::string rightError;

  std::unique_ptr<sc::table::Workbook> leftWorkbook;
  std::unique_ptr<sc::table::Workbook> rightWorkbook;
  std::unique_ptr<sc::table::TableDiff> tableDiff;
  std::string leftTableError;
  std::string rightTableError;
  std::string tableError;
  bool tableEligible = false;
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

/// File extensions the table loader can read. `.txt` is included because a flat
/// text file is a valid single-column table; everything else stays text-only.
bool isTableCellExtension(const QString& path) {
  if (path.isEmpty()) return false;
  const QString suffix = QFileInfo(path).suffix().toLower();
  return suffix == QLatin1String("csv") || suffix == QLatin1String("tsv") ||
         suffix == QLatin1String("txt") || suffix == QLatin1String("xlsx") ||
           suffix == QLatin1String("xls");
}

/// True when both existing sides of the pair can be read as tables. A missing
/// side (empty path) does not take part, so a one-sided CSV still gets the table
/// view.
bool isTablePair(const QString& leftPath, const QString& rightPath) {
  bool any = false;
  if (!leftPath.isEmpty()) {
    if (!isTableCellExtension(leftPath)) return false;
    any = true;
  }
  if (!rightPath.isEmpty()) {
    if (!isTableCellExtension(rightPath)) return false;
    any = true;
  }
  return any;
}

sc::table::TableOptions makeTableOptions(int keyColumn) {
  sc::table::TableOptions options;
  options.firstRowIsHeader = true;
  options.ignoreCase = true;
  options.trimWhitespace = true;
  options.numberTolerance = 1e-9;
  options.keyColumn = keyColumn;
  return options;
}

/// Loads one side's workbook on the worker thread. A missing side yields an
/// empty sheet so that the table diff reports every row of the other side.
std::unique_ptr<sc::table::Workbook> loadWorkbook(const std::filesystem::path& path,
                                                  std::string& error) {
  auto workbook = std::make_unique<sc::table::Workbook>();
  if (path.empty()) {
    sc::table::Sheet sheet;
    workbook->sheets.push_back(std::move(sheet));
    return workbook;
  }
  try {
    // `load_table` takes a narrow string; `path.string()` round-trips through
    // the platform narrow encoding, which is what the core loader expects.
    *workbook = sc::table::load_table(path.string());
  } catch (const std::exception& exception) {
    error = exception.what() != nullptr ? exception.what() : "unknown error";
    return nullptr;
  } catch (...) {
    error = "unknown error";
    return nullptr;
  }
  if (workbook->sheets.empty()) {
    error = sc::i18n::t("detail.noSheets").toStdString();
    return nullptr;
  }
  return workbook;
}

const sc::table::Sheet* firstSheet(const sc::table::Workbook& workbook) {
  if (workbook.sheets.empty()) return nullptr;
  return &workbook.sheets.front();
}

/// Title of one source column, from the header row when the diff actually used
/// one; otherwise a positional placeholder.
QString columnTitle(const sc::table::Sheet& sheet, int column, bool headerUsed) {
  if (column < 0) return QString();
  const QString fallback = sc::i18n::t("detail.column").arg(column + 1);
  if (!headerUsed || !sheet.firstRowIsHeader || sheet.rows.empty()) return fallback;
  if (static_cast<std::size_t>(column) >= sheet.columnCount()) return fallback;
  const std::string text = sc::table::cell_text(sheet.at(0, static_cast<std::size_t>(column)));
  if (text.empty()) return fallback;
  return QString::fromStdString(text);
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
    painter.setPen(QColor::fromString(dim_ ? sc::ui::tokens::kTextDim
                                           : sc::ui::tokens::kText));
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
  const QString product = QString::fromStdString(sc::version_string());
  setWindowTitle(displayName_.isEmpty()
                     ? product
                     : QStringLiteral("%1 \u2014 %2").arg(displayName_, product));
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
  if (leftTableView_ != nullptr) leftTableView_->clearContent();
  if (rightTableView_ != nullptr) rightTableView_->clearContent();
  if (loadThread_.joinable()) loadThread_.join();
}

void DetailWindow::changeEvent(QEvent* event) {
  QWidget::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslate();
  }
}

void DetailWindow::retranslate() {
  const QString product = QString::fromStdString(sc::version_string());
  setWindowTitle(displayName_.isEmpty()
                     ? product
                     : QStringLiteral("%1 \u2014 %2").arg(displayName_, product));

  // ElidedLabel lives in this translation unit only, which is why the members
  // are QLabel: the cast is safe because buildUi() created exactly that type.
  if (auto* label = dynamic_cast<ElidedLabel*>(leftPathLabel_)) {
    label->setFullText(leftPath_.isEmpty() ? sc::i18n::t("main.missing.left") : leftPath_);
  }
  if (auto* label = dynamic_cast<ElidedLabel*>(rightPathLabel_)) {
    label->setFullText(rightPath_.isEmpty() ? sc::i18n::t("main.missing.right") : rightPath_);
  }
  if (dividerLabel_ != nullptr) dividerLabel_->setToolTip(sc::i18n::t("detail.divider.tooltip"));

  if (textModeButton_ != nullptr) {
    textModeButton_->setText(sc::i18n::t("detail.mode.text"));
    textModeButton_->setToolTip(sc::i18n::t("detail.mode.text.tooltip"));
  }
  if (tableModeButton_ != nullptr) {
    tableModeButton_->setText(sc::i18n::t("detail.mode.table"));
    tableModeButton_->setToolTip(sc::i18n::t("detail.mode.table.tooltip"));
  }
  if (previousButton_ != nullptr) {
    previousButton_->setText(sc::i18n::t("detail.previous"));
    previousButton_->setToolTip(sc::i18n::t("detail.previous.tooltip"));
  }
  if (nextButton_ != nullptr) {
    nextButton_->setText(sc::i18n::t("detail.next"));
    nextButton_->setToolTip(sc::i18n::t("detail.next.tooltip"));
  }
  if (syncScrollCheck_ != nullptr) {
    syncScrollCheck_->setText(sc::i18n::t("detail.syncScroll"));
    syncScrollCheck_->setToolTip(sc::i18n::t("detail.syncScroll.tooltip"));
  }
  if (settingsButton_ != nullptr) settingsButton_->setText(sc::i18n::t("detail.settings"));
  if (keyLabel_ != nullptr) keyLabel_->setText(sc::i18n::t("detail.keyColumn"));
  if (keyColumnCombo_ != nullptr) keyColumnCombo_->setToolTip(sc::i18n::t("detail.keyColumn.tooltip"));

  // The combo items and both summaries are derived from the loaded data, so they
  // are recomputed from what is already in memory instead of being patched.
  // populateKeyColumnCombo() restores the selected key column itself.
  populateKeyColumnCombo();
  updateTableSummary();
  updateDifferenceLabel();
}

void DetailWindow::buildUi() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // --- header: paths and navigation ---------------------------------------
  // Colours come from the style sheet (QWidget#detailHeader and friends), so a
  // theme switch restyles the tab without rebuilding it.
  auto* header = new QWidget(this);
  header->setObjectName(QStringLiteral("detailHeader"));
  auto* headerLayout = new QVBoxLayout(header);
  headerLayout->setContentsMargins(12, 8, 12, 8);
  headerLayout->setSpacing(6);

  auto* paths = new QHBoxLayout();
  paths->setContentsMargins(0, 0, 0, 0);
  paths->setSpacing(8);

  auto* leftLabel = new ElidedLabel(header);
  leftLabel->setFullText(leftPath_.isEmpty() ? sc::i18n::t("main.missing.left") : leftPath_);
  leftLabel->setDim(true);
  paths->addWidget(leftLabel, 1);
  leftPathLabel_ = leftLabel;

  dividerLabel_ = new QLabel(QStringLiteral("\u21C4"), header);  // "⇄"
  dividerLabel_->setObjectName(QStringLiteral("detailDivider"));
  dividerLabel_->setAlignment(Qt::AlignCenter);
  dividerLabel_->setFixedWidth(26);
  dividerLabel_->setToolTip(sc::i18n::t("detail.divider.tooltip"));
  paths->addWidget(dividerLabel_);

  auto* rightLabel = new ElidedLabel(header);
  rightLabel->setFullText(rightPath_.isEmpty() ? sc::i18n::t("main.missing.right") : rightPath_);
  rightLabel->setDim(true);
  paths->addWidget(rightLabel, 1);
  rightPathLabel_ = rightLabel;

  headerLayout->addLayout(paths);

  auto* controls = new QHBoxLayout();
  controls->setContentsMargins(0, 0, 0, 0);
  controls->setSpacing(6);

  // Radio-style representation switch: only one of the two is checked, and the
  // unavailable one is disabled rather than hidden so the layout is stable.
  modeGroup_ = new QButtonGroup(this);
  modeGroup_->setExclusive(true);

  textModeButton_ = new QPushButton(sc::i18n::t("detail.mode.text"), header);
  textModeButton_->setCheckable(true);
  textModeButton_->setToolTip(sc::i18n::t("detail.mode.text.tooltip"));
  modeGroup_->addButton(textModeButton_);
  controls->addWidget(textModeButton_);

  tableModeButton_ = new QPushButton(sc::i18n::t("detail.mode.table"), header);
  tableModeButton_->setCheckable(true);
  tableModeButton_->setToolTip(sc::i18n::t("detail.mode.table.tooltip"));
  modeGroup_->addButton(tableModeButton_);
  controls->addWidget(tableModeButton_);

  controls->addSpacing(8);

  previousButton_ = new QPushButton(sc::i18n::t("detail.previous"), header);
  previousButton_->setToolTip(sc::i18n::t("detail.previous.tooltip"));
  controls->addWidget(previousButton_);

  nextButton_ = new QPushButton(sc::i18n::t("detail.next"), header);
  nextButton_->setToolTip(sc::i18n::t("detail.next.tooltip"));
  controls->addWidget(nextButton_);

  controls->addSpacing(8);

  differenceLabel_ = new QLabel(sc::i18n::t("detail.difference.none"), header);
  differenceLabel_->setProperty("dim", true);
  controls->addWidget(differenceLabel_);

  controls->addStretch(1);

  syncScrollCheck_ = new QCheckBox(sc::i18n::t("detail.syncScroll"), header);
  syncScrollCheck_->setChecked(true);
  syncScrollCheck_->setToolTip(sc::i18n::t("detail.syncScroll.tooltip"));
  controls->addWidget(syncScrollCheck_);

  settingsButton_ = new QPushButton(sc::i18n::t("detail.settings"), header);
  settingsButton_->setEnabled(false);
  settingsButton_->setToolTip(QStringLiteral("M3"));
  controls->addWidget(settingsButton_);

  headerLayout->addLayout(controls);

  // --- second toolbar row: table-only controls ----------------------------
  tableBar_ = new QWidget(header);
  auto* tableBarLayout = new QHBoxLayout(tableBar_);
  tableBarLayout->setContentsMargins(0, 0, 0, 0);
  tableBarLayout->setSpacing(6);

  keyLabel_ = new QLabel(sc::i18n::t("detail.keyColumn"), tableBar_);
  keyLabel_->setProperty("dim", true);
  tableBarLayout->addWidget(keyLabel_);

  keyColumnCombo_ = new QComboBox(tableBar_);
  keyColumnCombo_->setMinimumWidth(180);
  keyColumnCombo_->setToolTip(sc::i18n::t("detail.keyColumn.tooltip"));
  tableBarLayout->addWidget(keyColumnCombo_);

  tableBarLayout->addSpacing(12);

  tableSummaryLabel_ = new QLabel(tableBar_);
  tableSummaryLabel_->setProperty("dim", true);
  tableSummaryLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  tableBarLayout->addWidget(tableSummaryLabel_, 1);

  tableBar_->setVisible(false);
  headerLayout->addWidget(tableBar_);

  root->addWidget(header, 0);

  // --- content ------------------------------------------------------------
  stack_ = new QStackedWidget(this);

  statusPage_ = new QWidget(stack_);
  auto* statusLayout = new QVBoxLayout(statusPage_);
  statusLayout->setContentsMargins(32, 32, 32, 32);
  statusLabel_ = new QLabel(statusPage_);
  statusLabel_->setObjectName(QStringLiteral("detailStatus"));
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
  bannerLabel_->setVisible(false);
  contentLayout->addWidget(bannerLabel_, 0);

  viewStack_ = new QStackedWidget(contentPage_);

  textPage_ = new QWidget(viewStack_);
  auto* textLayout = new QVBoxLayout(textPage_);
  textLayout->setContentsMargins(0, 0, 0, 0);
  textLayout->setSpacing(0);
  splitter_ = new QSplitter(Qt::Horizontal, textPage_);
  splitter_->setHandleWidth(6);
  splitter_->setChildrenCollapsible(false);
  leftView_ = new DiffTextView(splitter_);
  rightView_ = new DiffTextView(splitter_);
  splitter_->addWidget(leftView_);
  splitter_->addWidget(rightView_);
  splitter_->setStretchFactor(0, 1);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes(QList<int>{560, 560});
  textLayout->addWidget(splitter_, 1);
  viewStack_->addWidget(textPage_);

  tablePage_ = new QWidget(viewStack_);
  auto* tableLayout = new QVBoxLayout(tablePage_);
  tableLayout->setContentsMargins(0, 0, 0, 0);
  tableLayout->setSpacing(0);
  tableSplitter_ = new QSplitter(Qt::Horizontal, tablePage_);
  tableSplitter_->setHandleWidth(6);
  tableSplitter_->setChildrenCollapsible(false);
  leftTableView_ = new TableView(tableSplitter_);
  rightTableView_ = new TableView(tableSplitter_);
  tableSplitter_->addWidget(leftTableView_);
  tableSplitter_->addWidget(rightTableView_);
  tableSplitter_->setStretchFactor(0, 1);
  tableSplitter_->setStretchFactor(1, 1);
  tableSplitter_->setSizes(QList<int>{560, 560});
  tableLayout->addWidget(tableSplitter_, 1);
  viewStack_->addWidget(tablePage_);

  contentLayout->addWidget(viewStack_, 1);
  stack_->addWidget(contentPage_);

  root->addWidget(stack_, 1);

  updateModeButtons();
}

void DetailWindow::connectSignals() {
  connect(previousButton_, &QPushButton::clicked, this, [this]() { goToDifference(-1); });
  connect(nextButton_, &QPushButton::clicked, this, [this]() { goToDifference(1); });

  auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_F7), this);
  connect(nextShortcut, &QShortcut::activated, this, [this]() { goToDifference(1); });
  auto* previousShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F7), this);
  connect(previousShortcut, &QShortcut::activated, this, [this]() { goToDifference(-1); });

  connect(textModeButton_, &QPushButton::clicked, this, [this]() {
    if (updatingModeButtons_ || viewMode_ == ViewMode::Text) return;
    setViewMode(ViewMode::Text);
  });
  connect(tableModeButton_, &QPushButton::clicked, this, [this]() {
    if (updatingModeButtons_ || viewMode_ == ViewMode::Table) return;
    setViewMode(ViewMode::Table);
  });

  connect(leftView_, &DiffTextView::currentRowChanged, this,
          [this](int row) { handleCurrentRowChanged(leftView_, row); });
  connect(rightView_, &DiffTextView::currentRowChanged, this,
          [this](int row) { handleCurrentRowChanged(rightView_, row); });

  connect(leftTableView_, &TableView::currentRowChanged, this,
          [this](int row) { handleTableCurrentRowChanged(leftTableView_, row); });
  connect(rightTableView_, &TableView::currentRowChanged, this,
          [this](int row) { handleTableCurrentRowChanged(rightTableView_, row); });

  connect(keyColumnCombo_, qOverload<int>(&QComboBox::currentIndexChanged), this,
          [this](int index) {
            if (updatingKeyCombo_ || index < 0) return;
            applyTableDiff(keyColumnCombo_->itemData(index).toInt());
          });

  syncScrollAreas(leftView_, rightView_);
  syncScrollAreas(rightView_, leftView_);
  syncScrollAreas(leftTableView_, rightTableView_);
  syncScrollAreas(rightTableView_, leftTableView_);
}

void DetailWindow::syncScrollAreas(const QAbstractScrollArea* from, QAbstractScrollArea* to) {
  // Both axes follow: a long line or a wide table needs the horizontal bar to
  // move together as well, otherwise the two sides show different columns of
  // the same row. Each area clamps the value to its own range, so a side that
  // is narrower simply stays at its last position.
  const auto mirror = [this, to](QScrollBar* source, QScrollBar* target) {
    connect(source, &QScrollBar::valueChanged, this, [this, target](int value) {
      if (syncingScroll_ || syncScrollCheck_ == nullptr || !syncScrollCheck_->isChecked()) {
        return;
      }
      syncingScroll_ = true;
      target->setValue(value);
      syncingScroll_ = false;
    });
  };
  mirror(from->verticalScrollBar(), to->verticalScrollBar());
  mirror(from->horizontalScrollBar(), to->horizontalScrollBar());
}

void DetailWindow::startLoading() {
  stack_->setCurrentWidget(statusPage_);
  statusLabel_->setStyleSheet(QString());
  statusLabel_->setText(sc::i18n::t("detail.loading"));
  textAvailable_ = false;
  tableAvailable_ = false;
  tableUnavailableNote_.clear();
  updateModeButtons();
  updateNavigationButtons();

  tableEligible_ = isTablePair(leftPath_, rightPath_);

  auto result = std::make_shared<LoadResult>();
  result->tableEligible = tableEligible_;
  const std::filesystem::path leftPath(leftPath_.toStdWString());
  const std::filesystem::path rightPath(rightPath_.toStdWString());

  try {
    loadThread_ = std::thread([this, result, leftPath, rightPath]() {
      result->left = loadDocument(leftPath, result->leftError);
      result->right = loadDocument(rightPath, result->rightError);

      if (result->tableEligible) {
        result->leftWorkbook = loadWorkbook(leftPath, result->leftTableError);
        result->rightWorkbook = loadWorkbook(rightPath, result->rightTableError);
        const sc::table::Sheet* leftSheet =
            result->leftWorkbook != nullptr ? firstSheet(*result->leftWorkbook) : nullptr;
        const sc::table::Sheet* rightSheet =
            result->rightWorkbook != nullptr ? firstSheet(*result->rightWorkbook) : nullptr;
        if (leftSheet != nullptr && rightSheet != nullptr) {
          try {
            result->tableDiff = std::make_unique<sc::table::TableDiff>(
                sc::table::diff_tables(*leftSheet, *rightSheet,
                                       makeTableOptions(sc::table::kKeyAutoDetect)));
          } catch (const std::exception& exception) {
            result->tableError =
                exception.what() != nullptr ? exception.what() : "unknown error";
          } catch (...) {
            result->tableError = "unknown error";
          }
        } else if (leftSheet != nullptr || rightSheet != nullptr) {
          result->tableError = sc::i18n::t("detail.tableUnreadable").toStdString();
        }
      }

      QMetaObject::invokeMethod(
          this, [this, result]() { finishLoading(result); }, Qt::QueuedConnection);
    });
  } catch (const std::exception& exception) {
    showStatusMessage(
        sc::i18n::t("detail.threadFailed").arg(QString::fromStdString(exception.what())), true);
  }
}

void DetailWindow::finishLoading(const std::shared_ptr<LoadResult>& result) {
  if (loadThread_.joinable()) loadThread_.join();
  if (closing_ || result == nullptr) return;

  leftDocument_ = std::move(result->left);
  rightDocument_ = std::move(result->right);
  leftWorkbook_ = std::move(result->leftWorkbook);
  rightWorkbook_ = std::move(result->rightWorkbook);
  tableDiff_ = std::move(result->tableDiff);
  leftSheet_ = leftWorkbook_ != nullptr ? firstSheet(*leftWorkbook_) : nullptr;
  rightSheet_ = rightWorkbook_ != nullptr ? firstSheet(*rightWorkbook_) : nullptr;

  textAvailable_ = leftDocument_ != nullptr && rightDocument_ != nullptr &&
                   !leftDocument_->binary() && !rightDocument_->binary();
  tableAvailable_ = tableDiff_ != nullptr && leftSheet_ != nullptr && rightSheet_ != nullptr;

  // Collection of read failures. The text and table loaders read the same
  // bytes, so a broken file usually reports the same error twice; prefer the
  // text-side message and only fall back to the table-side one.
  QStringList errors;
  if (!result->leftError.empty()) {
    errors << sc::i18n::t("detail.error.left")
                  .arg(leftPath_, QString::fromStdString(result->leftError));
  }
  if (!result->rightError.empty()) {
    errors << sc::i18n::t("detail.error.right")
                  .arg(rightPath_, QString::fromStdString(result->rightError));
  }
  if (errors.isEmpty()) {
    if (!result->leftTableError.empty()) {
      errors << sc::i18n::t("detail.error.left")
                    .arg(leftPath_, QString::fromStdString(result->leftTableError));
    }
    if (!result->rightTableError.empty()) {
      errors << sc::i18n::t("detail.error.right")
                    .arg(rightPath_, QString::fromStdString(result->rightTableError));
    }
    if (errors.isEmpty() && !result->tableError.empty()) {
      errors << QString::fromStdString(result->tableError);
    }
  }

  if (!textAvailable_ && !tableAvailable_) {
    if (!errors.isEmpty()) {
      showStatusMessage(
          sc::i18n::t("detail.error.unreadable").arg(errors.join(QStringLiteral("\n\n"))), true);
      return;
    }
    if ((leftDocument_ != nullptr && leftDocument_->binary()) ||
        (rightDocument_ != nullptr && rightDocument_->binary())) {
      showStatusMessage(sc::i18n::t("detail.binary"), false);
      return;
    }
    showStatusMessage(sc::i18n::t("detail.unreadable"), true);
    return;
  }

  // When the text representation works but the table one does not, keep the
  // failure visible instead of silently hiding the disabled switch.
  if (tableEligible_ && !tableAvailable_ && !errors.isEmpty()) {
    tableUnavailableNote_ =
        sc::i18n::t("detail.tableUnavailable").arg(errors.join(QStringLiteral("；")));
  }

  if (textAvailable_) {
    diff_ = std::make_unique<sc::text::TextDiff>(sc::text::diff(*leftDocument_, *rightDocument_));
    leftView_->setContent(leftDocument_.get(), diff_.get(), /*leftSide=*/true,
                          rightDocument_.get());
    rightView_->setContent(rightDocument_.get(), diff_.get(), /*leftSide=*/false,
                           leftDocument_.get());
  } else {
    diff_.reset();
    leftView_->clearContent();
    rightView_->clearContent();
  }

  if (tableAvailable_) {
    leftTableView_->setContent(leftSheet_, tableDiff_.get(), /*leftSide=*/true, rightSheet_);
    rightTableView_->setContent(rightSheet_, tableDiff_.get(), /*leftSide=*/false, leftSheet_);
    populateKeyColumnCombo();
    updateTableSummary();
  } else {
    tableDiff_.reset();
    leftSheet_ = nullptr;
    rightSheet_ = nullptr;
    leftTableView_->clearContent();
    rightTableView_->clearContent();
    keyColumnCombo_->clear();
    tableSummaryLabel_->clear();
  }

  updateModeButtons();
  // The table is the default representation whenever it could be produced.
  setViewMode(tableAvailable_ ? ViewMode::Table : ViewMode::Text);
  stack_->setCurrentWidget(contentPage_);
  currentDifference_ = -1;
  updateDifferenceLabel();
  updateNavigationButtons();
  if (!differenceRows_.empty()) jumpToDifference(0);
}

void DetailWindow::showStatusMessage(const QString& text, bool error) {
  statusLabel_->setText(text);
  // The colour comes from the style sheet (QLabel#detailStatus[error="true"]),
  // so a theme switch recolours the message without this method having to run.
  const QString errorValue = error ? QStringLiteral("true") : QStringLiteral("false");
  if (statusLabel_->property("error").toString() != errorValue) {
    statusLabel_->setProperty("error", errorValue);
    statusLabel_->style()->unpolish(statusLabel_);
    statusLabel_->style()->polish(statusLabel_);
  }
  stack_->setCurrentWidget(statusPage_);
  updateNavigationButtons();
}

void DetailWindow::updateModeButtons() {
  textModeButton_->setEnabled(textAvailable_);
  tableModeButton_->setEnabled(tableAvailable_);
  if (!textAvailable_ && !tableAvailable_) {
    updatingModeButtons_ = true;
    textModeButton_->setChecked(false);
    tableModeButton_->setChecked(false);
    updatingModeButtons_ = false;
  }
}

void DetailWindow::setViewMode(ViewMode mode) {
  if (mode == ViewMode::Table && !tableAvailable_) return;
  if (mode == ViewMode::Text && !textAvailable_) return;

  viewMode_ = mode;
  updatingModeButtons_ = true;
  textModeButton_->setChecked(mode == ViewMode::Text);
  tableModeButton_->setChecked(mode == ViewMode::Table);
  updatingModeButtons_ = false;

  tableBar_->setVisible(mode == ViewMode::Table);
  viewStack_->setCurrentWidget(mode == ViewMode::Table ? tablePage_ : textPage_);

  currentDifference_ = -1;
  rebuildDifferenceRows();
  updateDifferenceLabel();
  updateNavigationButtons();
  updateBanner();
}

void DetailWindow::rebuildDifferenceRows() {
  differenceRows_.clear();
  if (viewMode_ == ViewMode::Table) {
    if (tableDiff_ == nullptr) return;
    for (std::size_t index = 0; index < tableDiff_->rows.size(); ++index) {
      if (tableDiff_->rows[index].kind != sc::table::RowKind::Same) {
        differenceRows_.push_back(static_cast<int>(index));
      }
    }
  } else {
    if (diff_ == nullptr) return;
    for (std::size_t index = 0; index < diff_->rows.size(); ++index) {
      if (diff_->rows[index].kind != sc::text::RowKind::Same) {
        differenceRows_.push_back(static_cast<int>(index));
      }
    }
  }
}

void DetailWindow::applyTableDiff(int keyColumn) {
  if (leftSheet_ == nullptr || rightSheet_ == nullptr) return;

  std::unique_ptr<sc::table::TableDiff> computed;
  try {
    computed = std::make_unique<sc::table::TableDiff>(
        sc::table::diff_tables(*leftSheet_, *rightSheet_, makeTableOptions(keyColumn)));
  } catch (const std::exception& exception) {
    showStatusMessage(
        sc::i18n::t("detail.compareFailed").arg(QString::fromStdString(exception.what())), true);
    return;
  } catch (...) {
    showStatusMessage(sc::i18n::t("detail.compareFailedShort"), true);
    return;
  }

  tableDiff_ = std::move(computed);
  leftTableView_->setContent(leftSheet_, tableDiff_.get(), /*leftSide=*/true, rightSheet_);
  rightTableView_->setContent(rightSheet_, tableDiff_.get(), /*leftSide=*/false, leftSheet_);

  currentDifference_ = -1;
  updateTableSummary();
  rebuildDifferenceRows();
  updateDifferenceLabel();
  updateNavigationButtons();
  updateBanner();
}

void DetailWindow::populateKeyColumnCombo() {
  if (tableDiff_ == nullptr) return;
  updatingKeyCombo_ = true;
  keyColumnCombo_->clear();
  // "按位置" must bypass the auto-detection; kKeyPositional is exactly that.
  keyColumnCombo_->addItem(sc::i18n::t("detail.key.positional"), sc::table::kKeyPositional);
  for (std::size_t column = 0; column < tableDiff_->columns.size(); ++column) {
    const sc::table::ColumnPair& pair = tableDiff_->columns[column];
    if (pair.left < 0 || pair.right < 0) continue;
    const QString title = leftSheet_ != nullptr
                              ? columnTitle(*leftSheet_, pair.left, tableDiff_->headerUsed)
                              : sc::i18n::t("detail.column").arg(pair.left + 1);
    keyColumnCombo_->addItem(title, static_cast<int>(column));
  }
  const int wanted = tableDiff_->keyColumn;
  int index = 0;
  if (wanted >= 0) {
    const int found = keyColumnCombo_->findData(wanted);
    if (found >= 0) index = found;
  }
  keyColumnCombo_->setCurrentIndex(index);
  updatingKeyCombo_ = false;
}

void DetailWindow::updateTableSummary() {
  if (tableDiff_ == nullptr) {
    tableSummaryLabel_->clear();
    return;
  }
  const sc::table::TableSummary& summary = tableDiff_->summary;
  tableSummaryLabel_->setText(
      sc::i18n::t("detail.summary")
          .arg(static_cast<qulonglong>(summary.rowsAdded))
          .arg(static_cast<qulonglong>(summary.rowsRemoved))
          .arg(static_cast<qulonglong>(summary.rowsChanged))
          .arg(static_cast<qulonglong>(summary.cellsChanged)));
}

void DetailWindow::updateBanner() {
  QStringList notes;
  if (viewMode_ == ViewMode::Table) {
    const auto addWorkbookNotes = [&notes](const sc::table::Workbook& workbook,
                                           const QString& side) {
      if (workbook.truncated) notes << sc::i18n::t("detail.note.truncated").arg(side);
      if (workbook.converted_gb18030) notes << sc::i18n::t("detail.note.gb18030").arg(side);
    };
    if (leftWorkbook_ != nullptr) addWorkbookNotes(*leftWorkbook_, sc::i18n::t("detail.side.left"));
    if (rightWorkbook_ != nullptr) addWorkbookNotes(*rightWorkbook_, sc::i18n::t("detail.side.right"));
    if (tableDiff_ != nullptr && tableDiff_->approximate) {
      notes << sc::i18n::t("detail.note.alignApproximate");
    }
  } else {
    const auto addNotes = [&notes](const sc::text::TextDocument& document, const QString& side) {
      if (document.truncated()) notes << sc::i18n::t("detail.note.truncated").arg(side);
      if (document.converted_gb18030()) notes << sc::i18n::t("detail.note.gb18030").arg(side);
    };
    if (leftDocument_ != nullptr) addNotes(*leftDocument_, sc::i18n::t("detail.side.left"));
    if (rightDocument_ != nullptr) addNotes(*rightDocument_, sc::i18n::t("detail.side.right"));
  }
  if (!tableUnavailableNote_.isEmpty()) notes << tableUnavailableNote_;
  bannerLabel_->setText(notes.join(QStringLiteral("；")));
  bannerLabel_->setVisible(!notes.isEmpty());
}

void DetailWindow::updateDifferenceLabel() {
  const int total = static_cast<int>(differenceRows_.size());
  if (total == 0) {
    currentDifference_ = -1;
  } else if (currentDifference_ >= total) {
    currentDifference_ = total - 1;
  }
  const int current = currentDifference_ >= 0 ? currentDifference_ + 1 : 0;
  differenceLabel_->setText(sc::i18n::t("detail.difference").arg(current).arg(total));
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
  if (viewMode_ == ViewMode::Table) {
    leftTableView_->setCurrentRow(row);
    rightTableView_->setCurrentRow(row);
    leftTableView_->scrollToRow(row);
    rightTableView_->scrollToRow(row);
  } else {
    leftView_->setCurrentRow(row);
    rightView_->setCurrentRow(row);
    leftView_->scrollToRow(row);
    rightView_->scrollToRow(row);
  }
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

void DetailWindow::handleTableCurrentRowChanged(TableView* source, int row) {
  if (syncingCurrent_) return;
  syncingCurrent_ = true;
  if (source == leftTableView_) {
    rightTableView_->setCurrentRow(row);
  } else {
    leftTableView_->setCurrentRow(row);
  }
  syncingCurrent_ = false;

  const int index = indexOfDifferenceRow(row);
  if (index >= 0) {
    currentDifference_ = index;
    updateDifferenceLabel();
  }
}
