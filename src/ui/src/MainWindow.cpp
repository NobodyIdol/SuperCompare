#include "MainWindow.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMetaObject>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QStatusBar>
#include <QTreeView>
#include <QVBoxLayout>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <string>
#include <utility>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/scanner.hpp"
#include "supercompare/util/progress.hpp"

#include "FolderCompareModel.h"

namespace {

/// Progress is posted to the GUI thread at most once per this many entries;
/// per-entry signals are what make a scan feel slower than it is.
constexpr std::uint64_t kProgressChunk = 4096;

constexpr int kBrowseButtonWidth = 70;
constexpr int kSizeColumnWidth = 88;
constexpr int kTimeColumnWidth = 158;
constexpr int kStatusColumnWidth = 52;

QString grouped(std::uint64_t value) {
  static const QLocale locale(QLocale::English, QLocale::UnitedStates);
  return locale.toString(static_cast<qulonglong>(value));
}

/// Configures one of the two panes: shared model, side-specific columns.
void configureView(QTreeView* view, FolderCompareModel* model, bool leftSide) {
  view->setModel(model);
  view->setAlternatingRowColors(false);
  view->setRootIsDecorated(true);
  view->setUniformRowHeights(true);
  view->setAllColumnsShowFocus(true);
  view->setSelectionBehavior(QAbstractItemView::SelectRows);
  view->setSelectionMode(QAbstractItemView::SingleSelection);
  view->setEditTriggers(QAbstractItemView::NoEditTriggers);
  view->setExpandsOnDoubleClick(true);
  view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  view->setAnimated(false);
  view->setIndentation(16);
  view->setWordWrap(false);
  view->setSortingEnabled(false);
  view->setTextElideMode(Qt::ElideMiddle);

  QHeaderView* header = view->header();
  header->setStretchLastSection(false);
  header->setSectionsMovable(false);
  header->setSectionsClickable(false);
  header->setHighlightSections(false);
  header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  const int nameColumn = leftSide ? FolderCompareModel::LeftName : FolderCompareModel::RightName;
  const int sizeColumn = leftSide ? FolderCompareModel::LeftSize : FolderCompareModel::RightSize;
  const int timeColumn = leftSide ? FolderCompareModel::LeftTime : FolderCompareModel::RightTime;

  header->setSectionResizeMode(nameColumn, QHeaderView::Stretch);
  header->setSectionResizeMode(sizeColumn, QHeaderView::Fixed);
  header->setSectionResizeMode(timeColumn, QHeaderView::Fixed);
  header->setSectionResizeMode(FolderCompareModel::Status, QHeaderView::Fixed);
  view->setColumnWidth(sizeColumn, kSizeColumnWidth);
  view->setColumnWidth(timeColumn, kTimeColumnWidth);
  view->setColumnWidth(FolderCompareModel::Status, kStatusColumnWidth);

  if (leftSide) {
    view->setColumnHidden(FolderCompareModel::RightName, true);
    view->setColumnHidden(FolderCompareModel::RightSize, true);
    view->setColumnHidden(FolderCompareModel::RightTime, true);
  } else {
    view->setColumnHidden(FolderCompareModel::LeftName, true);
    view->setColumnHidden(FolderCompareModel::LeftSize, true);
    view->setColumnHidden(FolderCompareModel::LeftTime, true);
  }
}

}  // namespace

// --- scan plumbing (private to this translation unit) ----------------------

struct MainWindow::ScanJob {
  std::unique_ptr<sc::fs::ScanResult> result;
  std::string error;
  qint64 startedMs = 0;
  std::atomic<std::uint64_t> scanned{0};
};

/// Bridges the core's IProgressSink (called on the worker thread) to the GUI.
struct MainWindow::ProgressSinkImpl final : sc::fs::IProgressSink {
  MainWindow* window = nullptr;
  std::shared_ptr<MainWindow::ScanJob> job;
  std::uint64_t lastPosted = 0;

  ProgressSinkImpl(MainWindow* owner, std::shared_ptr<MainWindow::ScanJob> scanJob)
      : window(owner), job(std::move(scanJob)) {}

  void on_progress(std::uint64_t done) override {
    if (job) job->scanned.store(done, std::memory_order_relaxed);
    if (done - lastPosted < kProgressChunk) return;
    lastPosted = done;
    MainWindow* target = window;
    if (target == nullptr) return;
    // Queued, so the label/progress bar is only ever touched on the GUI thread.
    QMetaObject::invokeMethod(
        target, [target, done]() { target->updateProgress(done); }, Qt::QueuedConnection);
  }

  bool is_cancelled() const override {
    return window != nullptr &&
           window->cancelRequested_.load(std::memory_order_relaxed);
  }
};

// --- construction ----------------------------------------------------------

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), model_(new FolderCompareModel(this)) {
  setMinimumSize(960, 600);
  buildUi();
  // The checkbox starts checked, so the model must start filtered too.
  model_->setShowOnlyDifferences(differencesOnlyCheck_->isChecked());
  connectSignals();
}

MainWindow::~MainWindow() {
  cancelRequested_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
}

void MainWindow::buildUi() {
  auto* central = new QWidget(this);
  auto* outer = new QVBoxLayout(central);
  outer->setContentsMargins(10, 10, 10, 8);
  outer->setSpacing(8);

  // Toolbar row: a plain widget so the style sheet can own every pixel.
  auto* toolbar = new QWidget(central);
  toolbar->setObjectName(QStringLiteral("toolbarRow"));
  auto* row = new QHBoxLayout(toolbar);
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(6);

  row->addWidget(new QLabel(QStringLiteral("左"), toolbar));

  leftPathEdit_ = new QLineEdit(toolbar);
  leftPathEdit_->setPlaceholderText(QStringLiteral("选择左侧文件夹…"));
  leftPathEdit_->setClearButtonEnabled(true);
  row->addWidget(leftPathEdit_, 1);

  browseLeftButton_ = new QPushButton(QStringLiteral("浏览…"), toolbar);
  browseLeftButton_->setFixedWidth(kBrowseButtonWidth);
  browseLeftButton_->setToolTip(QStringLiteral("选择左侧文件夹"));
  row->addWidget(browseLeftButton_);

  swapButton_ = new QPushButton(QStringLiteral("\u21C4"), toolbar);  // "⇄"
  swapButton_->setObjectName(QStringLiteral("swapButton"));
  swapButton_->setFixedWidth(36);
  swapButton_->setToolTip(QStringLiteral("交换左右文件夹"));
  row->addWidget(swapButton_);

  row->addWidget(new QLabel(QStringLiteral("右"), toolbar));

  rightPathEdit_ = new QLineEdit(toolbar);
  rightPathEdit_->setPlaceholderText(QStringLiteral("选择右侧文件夹…"));
  rightPathEdit_->setClearButtonEnabled(true);
  row->addWidget(rightPathEdit_, 1);

  browseRightButton_ = new QPushButton(QStringLiteral("浏览…"), toolbar);
  browseRightButton_->setFixedWidth(kBrowseButtonWidth);
  browseRightButton_->setToolTip(QStringLiteral("选择右侧文件夹"));
  row->addWidget(browseRightButton_);

  row->addSpacing(8);

  compareButton_ = new QPushButton(QStringLiteral("对比"), toolbar);
  compareButton_->setProperty("accent", true);
  compareButton_->setMinimumWidth(78);
  compareButton_->setToolTip(QStringLiteral("开始对比 (Enter)"));
  row->addWidget(compareButton_);

  refreshButton_ = new QPushButton(QStringLiteral("刷新"), toolbar);
  refreshButton_->setToolTip(QStringLiteral("重新扫描当前左右文件夹"));
  row->addWidget(refreshButton_);

  modeCombo_ = new QComboBox(toolbar);
  modeCombo_->addItem(QStringLiteral("快速（大小+时间）"),
                      static_cast<int>(sc::fs::CompareMode::Fast));
  modeCombo_->addItem(QStringLiteral("仅时间"), static_cast<int>(sc::fs::CompareMode::TimeOnly));
  modeCombo_->addItem(QStringLiteral("内容"), static_cast<int>(sc::fs::CompareMode::Content));
  modeCombo_->setMinimumWidth(150);
  modeCombo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  modeCombo_->setToolTip(QStringLiteral("对比模式"));
  row->addWidget(modeCombo_);

  differencesOnlyCheck_ = new QCheckBox(QStringLiteral("只显示差异"), toolbar);
  differencesOnlyCheck_->setChecked(true);
  differencesOnlyCheck_->setToolTip(QStringLiteral("隐藏两侧完全相同的子目录"));
  row->addWidget(differencesOnlyCheck_);

  splitter_ = new QSplitter(Qt::Horizontal, central);
  splitter_->setHandleWidth(6);
  splitter_->setChildrenCollapsible(false);
  leftView_ = new QTreeView(splitter_);
  rightView_ = new QTreeView(splitter_);
  configureView(leftView_, model_, /*leftSide=*/true);
  configureView(rightView_, model_, /*leftSide=*/false);
  splitter_->addWidget(leftView_);
  splitter_->addWidget(rightView_);
  splitter_->setStretchFactor(0, 1);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes(QList<int>{640, 640});

  outer->addWidget(toolbar, 0);
  outer->addWidget(splitter_, 1);
  setCentralWidget(central);

  QStatusBar* bar = statusBar();
  bar->setSizeGripEnabled(false);

  countsLabel_ = new QLabel(bar);
  countsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  statsLabel_ = new QLabel(bar);
  statsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);

  progressBar_ = new QProgressBar(bar);
  progressBar_->setRange(0, 0);  // indeterminate while scanning
  progressBar_->setTextVisible(false);
  progressBar_->setFixedWidth(150);
  progressBar_->setVisible(false);

  bar->addPermanentWidget(countsLabel_);
  bar->addPermanentWidget(statsLabel_);
  bar->addPermanentWidget(progressBar_);
  bar->showMessage(QStringLiteral("选择左右文件夹后点击“对比”"));

  swapButton_->setCursor(Qt::PointingHandCursor);
  compareButton_->setCursor(Qt::PointingHandCursor);
  refreshButton_->setCursor(Qt::PointingHandCursor);
}

void MainWindow::connectSignals() {
  connect(compareButton_, &QPushButton::clicked, this, &MainWindow::startCompare);
  connect(refreshButton_, &QPushButton::clicked, this, &MainWindow::startCompare);
  connect(swapButton_, &QPushButton::clicked, this, &MainWindow::swapPaths);

  connect(browseLeftButton_, &QPushButton::clicked, this,
          [this]() { browseInto(leftPathEdit_, QStringLiteral("选择左侧文件夹")); });
  connect(browseRightButton_, &QPushButton::clicked, this,
          [this]() { browseInto(rightPathEdit_, QStringLiteral("选择右侧文件夹")); });

  connect(leftPathEdit_, &QLineEdit::returnPressed, this, &MainWindow::startCompare);
  connect(rightPathEdit_, &QLineEdit::returnPressed, this, &MainWindow::startCompare);

  connect(differencesOnlyCheck_, &QCheckBox::toggled, this,
          &MainWindow::applyDifferenceFilter);

  // The panes must scroll together, otherwise rows stop lining up.
  const auto mirrorScroll = [this](QTreeView* from, QTreeView* to) {
    connect(from->verticalScrollBar(), &QScrollBar::valueChanged, this, [this, to](int value) {
      if (syncingScroll_) return;
      syncingScroll_ = true;
      to->verticalScrollBar()->setValue(value);
      syncingScroll_ = false;
    });
  };
  mirrorScroll(leftView_, rightView_);
  mirrorScroll(rightView_, leftView_);

  // Expand/collapse state has to match as well; a row structure that differs
  // between the panes would make the scroll sync meaningless.
  const auto mirrorExpansion = [this](QTreeView* from, QTreeView* to) {
    connect(from, &QTreeView::expanded, this, [this, to](const QModelIndex& index) {
      if (syncingExpansion_) return;
      syncingExpansion_ = true;
      to->expand(index);
      syncingExpansion_ = false;
    });
    connect(from, &QTreeView::collapsed, this, [this, to](const QModelIndex& index) {
      if (syncingExpansion_) return;
      syncingExpansion_ = true;
      to->collapse(index);
      syncingExpansion_ = false;
    });
  };
  mirrorExpansion(leftView_, rightView_);
  mirrorExpansion(rightView_, leftView_);
}

// --- actions ---------------------------------------------------------------

void MainWindow::browseInto(QLineEdit* edit, const QString& title) {
  const QString current = edit->text().trimmed();
  const QString startDir = current.isEmpty() ? QDir::homePath() : current;
  const QString chosen = QFileDialog::getExistingDirectory(this, title, startDir);
  if (!chosen.isEmpty()) {
    edit->setText(QDir::toNativeSeparators(chosen));
  }
}

void MainWindow::swapPaths() {
  const QString left = leftPathEdit_->text();
  leftPathEdit_->setText(rightPathEdit_->text());
  rightPathEdit_->setText(left);
}

void MainWindow::startComparison(const QString& left, const QString& right) {
  leftPathEdit_->setText(QDir::toNativeSeparators(left));
  rightPathEdit_->setText(QDir::toNativeSeparators(right));
  // Show the beginning of the path rather than the tail that setText leaves
  // the cursor at.
  leftPathEdit_->setCursorPosition(0);
  rightPathEdit_->setCursorPosition(0);
  startCompare();
}

sc::fs::CompareMode MainWindow::currentMode() const {
  const int value = modeCombo_ != nullptr ? modeCombo_->currentData().toInt() : 0;
  switch (static_cast<sc::fs::CompareMode>(value)) {
    case sc::fs::CompareMode::Fast:
      return sc::fs::CompareMode::Fast;
    case sc::fs::CompareMode::TimeOnly:
      return sc::fs::CompareMode::TimeOnly;
    case sc::fs::CompareMode::Content:
      return sc::fs::CompareMode::Content;
  }
  return sc::fs::CompareMode::Fast;
}

void MainWindow::startCompare() {
  if (scanning_) return;

  const QString leftText = leftPathEdit_->text().trimmed();
  const QString rightText = rightPathEdit_->text().trimmed();
  if (leftText.isEmpty() || rightText.isEmpty()) {
    QMessageBox::information(this, QStringLiteral("SuperCompare"),
                             QStringLiteral("请先选择左侧和右侧文件夹。"));
    return;
  }
  if (worker_.joinable()) worker_.join();

  auto job = std::make_shared<ScanJob>();
  job->startedMs = QDateTime::currentMSecsSinceEpoch();

  sc::fs::ScanOptions options;
  options.mode = currentMode();
  options.ignoreCase = true;
  options.mtimeToleranceSeconds = 2;
  options.threads = 0;

  const std::filesystem::path leftPath(leftText.toStdWString());
  const std::filesystem::path rightPath(rightText.toStdWString());

  scanning_ = true;
  cancelRequested_.store(false, std::memory_order_relaxed);
  compareButton_->setEnabled(false);
  refreshButton_->setEnabled(false);
  progressBar_->setVisible(true);
  progressBar_->setRange(0, 0);
  setCountsText(QString());
  setStatsText(QStringLiteral("正在扫描…"));
  statusBar()->showMessage(QStringLiteral("正在对比…"));

  worker_ = std::thread([this, job, leftPath, rightPath, options]() {
    ProgressSinkImpl sink(this, job);
    try {
      job->result = std::make_unique<sc::fs::ScanResult>(
          sc::fs::compare(leftPath, rightPath, options, sink));
    } catch (const std::exception& error) {
      job->error = error.what() != nullptr ? error.what() : "unknown error";
    } catch (...) {
      job->error = "unknown error";
    }
    // Hand the (move-only) result over to the GUI thread; dropping the job here
    // would destroy it, so ownership travels with this queued call.
    QMetaObject::invokeMethod(
        this, [this, job]() { finishScan(job); }, Qt::QueuedConnection);
  });
}

void MainWindow::finishScan(const std::shared_ptr<ScanJob>& job) {
  if (worker_.joinable()) worker_.join();
  scanning_ = false;
  cancelRequested_.store(false, std::memory_order_relaxed);
  progressBar_->setVisible(false);
  progressBar_->setRange(0, 0);
  compareButton_->setEnabled(true);
  refreshButton_->setEnabled(true);
  statusBar()->clearMessage();

  if (!job) {
    setStatsText(QStringLiteral("对比失败"));
    updateCountsText();
    return;
  }
  if (!job->error.empty()) {
    setStatsText(QStringLiteral("对比失败"));
    updateCountsText();
    QMessageBox::warning(this, QStringLiteral("对比失败"), QString::fromStdString(job->error));
    return;
  }
  if (!job->result) {
    setStatsText(QStringLiteral("对比失败"));
    updateCountsText();
    return;
  }

  const sc::fs::Summary summary = job->result->summary();
  const qint64 wallMs = QDateTime::currentMSecsSinceEpoch() - job->startedMs;
  const double elapsedSeconds =
      (summary.elapsedMs > 0.0 ? summary.elapsedMs : static_cast<double>(wallMs)) / 1000.0;
  const std::uint64_t scannedFiles =
      summary.total > 0 ? summary.total : static_cast<std::uint64_t>(job->result->size());

  model_->setResult(std::move(job->result));
  leftView_->expandToDepth(0);
  rightView_->expandToDepth(0);
  updateCountsText();
  setStatsText(QStringLiteral("扫描 %1 个文件 / %2 s")
                   .arg(grouped(scannedFiles), QString::number(elapsedSeconds, 'f', 2)));
}

void MainWindow::updateProgress(std::uint64_t scanned) {
  if (!scanning_) return;
  progressBar_->setVisible(true);
  setStatsText(QStringLiteral("正在扫描… %1 个文件").arg(grouped(scanned)));
}

void MainWindow::applyDifferenceFilter(bool enabled) {
  model_->setShowOnlyDifferences(enabled);
  if (!model_->hasResult()) return;
  leftView_->expandToDepth(0);
  rightView_->expandToDepth(0);
  updateCountsText();
}

void MainWindow::updateCountsText() {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) {
    setCountsText(QString());
    return;
  }
  const sc::fs::Summary& summary = result->summary();
  QString text =
      QStringLiteral("共 %1 · 相同 %2 · 不同 %3")
          .arg(grouped(summary.total), grouped(summary.same), grouped(summary.different));
  if (summary.newer > 0) text += QStringLiteral(" · 较新 %1").arg(grouped(summary.newer));
  if (summary.older > 0) text += QStringLiteral(" · 较旧 %1").arg(grouped(summary.older));
  text += QStringLiteral(" · 仅左 %1 · 仅右 %2")
              .arg(grouped(summary.leftOnly), grouped(summary.rightOnly));
  if (summary.error > 0) text += QStringLiteral(" · 错误 %1").arg(grouped(summary.error));
  setCountsText(text);
}

void MainWindow::setStatsText(const QString& text) { statsLabel_->setText(text); }

void MainWindow::setCountsText(const QString& text) { countsLabel_->setText(text); }

void MainWindow::closeEvent(QCloseEvent* event) {
  cancelRequested_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
  QMainWindow::closeEvent(event);
}
