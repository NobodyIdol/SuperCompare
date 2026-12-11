#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QFrame>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaObject>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/scanner.hpp"
#include "supercompare/fs/sync.hpp"
#include "supercompare/i18n/language_manager.hpp"
#include "supercompare/util/progress.hpp"

#include "AboutDialog.h"
#include "DetailWindow.h"
#include "FolderCompareModel.h"
#include "HistoryPanel.h"
#include "language.h"
#include "ShortcutsDialog.h"
#include "theme.h"
#include "update_ui.h"

namespace {

/// Progress is posted to the GUI thread at most once per this many entries;
/// per-entry signals are what make a scan feel slower than it is.
constexpr std::uint64_t kProgressChunk = 4096;

/// A sync run posts its progress at most roughly this many times, regardless of
/// how many operations the plan contains.
constexpr std::uint32_t kSyncProgressPosts = 50;

/// Minimum width of the two 浏览… buttons. A minimum, not a fixed width: "Browse…"
/// is wider than 浏览…, and a user-supplied language can be wider still — a
/// clipped button label is the kind of bug that only shows up after translation.
constexpr int kBrowseButtonWidth = 70;
constexpr int kSizeColumnWidth = 88;
constexpr int kTimeColumnWidth = 158;
constexpr int kStatusColumnWidth = 52;
constexpr int kSyncColumnWidth = 46;

/// Indeterminate progress bar width in the status bar.
constexpr int kProgressBarWidth = 150;

/// Edge-style tab close glyph, drawn rather than loaded so it follows the theme
/// and no icon file has to ship.
QIcon tabCloseIcon() {
  QPixmap pixmap(12, 12);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(QColor::fromString(sc::ui::tokens::kTextDim), 1.4));
  painter.drawLine(QPointF(3.0, 3.0), QPointF(9.0, 9.0));
  painter.drawLine(QPointF(9.0, 3.0), QPointF(3.0, 9.0));
  return QIcon(pixmap);
}

/// Session token of a comparison mode, as written to recent.json.
QString modeToken(sc::fs::CompareMode mode) {
  switch (mode) {
    case sc::fs::CompareMode::Fast:
      return QStringLiteral("fast");
    case sc::fs::CompareMode::TimeOnly:
      return QStringLiteral("time");
    case sc::fs::CompareMode::Content:
      return QStringLiteral("content");
  }
  return QStringLiteral("fast");
}

/// Parses a session token; returns false (leaving `mode` untouched) when the
/// stored value is not one of the known modes.
bool modeFromToken(const QString& token, sc::fs::CompareMode& mode) {
  if (token == QStringLiteral("fast")) {
    mode = sc::fs::CompareMode::Fast;
  } else if (token == QStringLiteral("time")) {
    mode = sc::fs::CompareMode::TimeOnly;
  } else if (token == QStringLiteral("content")) {
    mode = sc::fs::CompareMode::Content;
  } else {
    return false;
  }
  return true;
}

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
  // Rows are selected in one pane only; the mark actions then apply to all of
  // them, which is how a user marks several files at once.
  view->setSelectionMode(QAbstractItemView::ExtendedSelection);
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
  header->setSectionResizeMode(FolderCompareModel::Sync, QHeaderView::Fixed);
  view->setColumnWidth(sizeColumn, kSizeColumnWidth);
  view->setColumnWidth(timeColumn, kTimeColumnWidth);
  view->setColumnWidth(FolderCompareModel::Status, kStatusColumnWidth);
  view->setColumnWidth(FolderCompareModel::Sync, kSyncColumnWidth);

  if (leftSide) {
    view->setColumnHidden(FolderCompareModel::RightName, true);
    view->setColumnHidden(FolderCompareModel::RightSize, true);
    view->setColumnHidden(FolderCompareModel::RightTime, true);
  } else {
    view->setColumnHidden(FolderCompareModel::LeftName, true);
    view->setColumnHidden(FolderCompareModel::LeftSize, true);
    view->setColumnHidden(FolderCompareModel::LeftTime, true);
  }
  // Sync marks are edited from the left pane only; the right pane keeps its
  // three file columns plus the shared status column.
  view->setColumnHidden(FolderCompareModel::Sync, !leftSide);
}

/// Direction cell of the sync preview: the same glyphs as the tree, plus a
/// spelled-out form for the deletions.
QString directionText(sc::fs::SyncAction action) {
  switch (action) {
    case sc::fs::SyncAction::None:
      break;
    case sc::fs::SyncAction::CopyToRight:
      return QStringLiteral("\u2192");  // "→"
    case sc::fs::SyncAction::CopyToLeft:
      return QStringLiteral("\u2190");  // "←"
    case sc::fs::SyncAction::DeleteLeft:
      return sc::i18n::t("sync.direction.deleteLeft");
    case sc::fs::SyncAction::DeleteRight:
      return sc::i18n::t("sync.direction.deleteRight");
  }
  return {};
}

QString operationText(const sc::fs::SyncOp& op) {
  switch (op.action) {
    case sc::fs::SyncAction::None:
      break;
    case sc::fs::SyncAction::CopyToRight:
    case sc::fs::SyncAction::CopyToLeft:
      return op.overwrite ? sc::i18n::t("sync.op.overwrite") : sc::i18n::t("sync.op.create");
    case sc::fs::SyncAction::DeleteLeft:
    case sc::fs::SyncAction::DeleteRight:
      return sc::i18n::t("sync.op.delete");
  }
  return {};
}

/// The words for one sync issue. The engine reports a code plus the system's own
/// error text; the sentence that wraps it belongs here, where the language is
/// known.
QString syncIssueText(sc::fs::SyncIssueCode code, const std::string& detail) {
  const QString raw = QString::fromStdString(detail);
  switch (code) {
    case sc::fs::SyncIssueCode::DirectoryNotExpanded:
      return sc::i18n::t("error.sync.directoryExpansion");
    case sc::fs::SyncIssueCode::LeftMissingForCopy:
      return sc::i18n::t("error.sync.leftMissing");
    case sc::fs::SyncIssueCode::RightMissingForCopy:
      return sc::i18n::t("error.sync.rightMissing");
    case sc::fs::SyncIssueCode::LeftMissingForDelete:
      return sc::i18n::t("error.sync.deleteLeftMissing");
    case sc::fs::SyncIssueCode::RightMissingForDelete:
      return sc::i18n::t("error.sync.deleteRightMissing");
    case sc::fs::SyncIssueCode::SameRoots:
      return sc::i18n::t("error.sync.sameRoots");
    case sc::fs::SyncIssueCode::CreateTargetDirectoryFailed:
      return sc::i18n::t("error.sync.createDir").arg(raw);
    case sc::fs::SyncIssueCode::CopyFailed:
      return sc::i18n::t("error.sync.copy").arg(raw);
    case sc::fs::SyncIssueCode::ReplaceFailed:
      return sc::i18n::t("error.sync.replace").arg(raw);
    case sc::fs::SyncIssueCode::RecycleFailed:
      return sc::i18n::t("error.sync.recycle").arg(raw);
    case sc::fs::SyncIssueCode::DeleteFailed:
      return sc::i18n::t("error.sync.delete").arg(raw);
    case sc::fs::SyncIssueCode::DeleteMissing:
      return sc::i18n::t("error.sync.deleteMissing");
    case sc::fs::SyncIssueCode::None:
      break;
  }
  return raw;
}

/// The direction Space applies to an unmarked row: a file that is only on the
/// left (or newer / older / different there) goes to the right; a file that is
/// only on the right comes over to the left. `None` means "no sensible
/// direction", which is also what the toggle does then.
sc::fs::SyncAction suggestedMark(const sc::fs::Entry& entry) {
  if (entry.kind == sc::fs::EntryKind::Directory) return sc::fs::SyncAction::None;
  switch (entry.status) {
    case sc::fs::EntryStatus::LeftOnly:
    case sc::fs::EntryStatus::Newer:
    case sc::fs::EntryStatus::Older:
    case sc::fs::EntryStatus::Different:
      return entry.hasL ? sc::fs::SyncAction::CopyToRight : sc::fs::SyncAction::None;
    case sc::fs::EntryStatus::RightOnly:
      return entry.hasR ? sc::fs::SyncAction::CopyToLeft : sc::fs::SyncAction::None;
    case sc::fs::EntryStatus::Same:
    case sc::fs::EntryStatus::Filtered:
    case sc::fs::EntryStatus::Error:
      break;
  }
  return sc::fs::SyncAction::None;
}

/// Modal confirmation for a plan. Returns true when the user accepted and the
/// plan contains at least one operation.
bool confirmSyncPlan(QWidget* parent, const sc::fs::SyncPlan& plan) {
  QDialog dialog(parent);
  dialog.setWindowTitle(sc::i18n::t("sync.preview.title"));
  dialog.setMinimumSize(760, 500);
  dialog.resize(860, 560);

  auto* layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(12, 12, 12, 10);
  layout->setSpacing(8);

  auto* header = new QLabel(sc::i18n::t("sync.preview.summary")
                                .arg(grouped(plan.created), grouped(plan.overwritten),
                                     grouped(plan.deleted)),
                            &dialog);
  header->setStyleSheet(QStringLiteral("font-weight:600;"));
  layout->addWidget(header);

  auto* hint = new QLabel(
      sc::i18n::t("sync.preview.hint")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::CopyToRight),
               sc::shortcuts::keysText(sc::shortcuts::Id::CopyToLeft),
               sc::shortcuts::keysText(sc::shortcuts::Id::ToggleMark)),
      &dialog);
  hint->setProperty("dim", true);
  layout->addWidget(hint);

  auto* table = new QTableWidget(static_cast<int>(plan.ops.size()), 3, &dialog);
  table->setHorizontalHeaderLabels(
      {sc::i18n::t("sync.preview.column.direction"), sc::i18n::t("sync.preview.column.operation"), sc::i18n::t("sync.preview.column.path")});
  table->verticalHeader()->setVisible(false);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setWordWrap(false);
  table->setTextElideMode(Qt::ElideMiddle);
  table->setShowGrid(false);
  table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  for (int row = 0; row < static_cast<int>(plan.ops.size()); ++row) {
    const sc::fs::SyncOp& op = plan.ops[static_cast<std::size_t>(row)];
    auto* direction = new QTableWidgetItem(directionText(op.action));
    direction->setTextAlignment(Qt::AlignCenter);
    table->setItem(row, 0, direction);
    table->setItem(row, 1, new QTableWidgetItem(operationText(op)));
    const QString path = QString::fromStdString(op.relPath);
    auto* pathItem = new QTableWidgetItem(path);
    pathItem->setToolTip(path);
    table->setItem(row, 2, pathItem);
  }
  layout->addWidget(table, 1);

  if (!plan.issues.empty()) {
    auto* issuesLabel = new QLabel(
        sc::i18n::t("sync.preview.issues").arg(grouped(plan.issues.size())), &dialog);
    issuesLabel->setProperty("dim", true);
    layout->addWidget(issuesLabel);

    auto* issues = new QListWidget(&dialog);
    issues->setMaximumHeight(110);
    for (const sc::fs::SyncPlanIssue& issue : plan.issues) {
      issues->addItem(QStringLiteral("%1 — %2")
                          .arg(QString::fromStdString(issue.relPath),
                               syncIssueText(issue.code, issue.detail)));
    }
    layout->addWidget(issues, 0);
  }

  auto* buttons = new QDialogButtonBox(&dialog);
  auto* cancelButton = buttons->addButton(sc::i18n::t("common.cancel"), QDialogButtonBox::RejectRole);
  // The accent property must be set before the button is polished; the button
  // created by addButton(text, role) is already polished, so build it here.
  auto* executeButton = new QPushButton(sc::i18n::t("sync.preview.execute"));
  executeButton->setProperty("accent", true);
  buttons->addButton(executeButton, QDialogButtonBox::AcceptRole);
  executeButton->setEnabled(!plan.ops.empty());
  // Overwrite and delete are destructive: Enter must not run the plan by
  // accident, so the cancel button owns the default role.
  cancelButton->setDefault(true);
  QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  layout->addWidget(buttons);

  return dialog.exec() == QDialog::Accepted && !plan.ops.empty();
}

/// Modal summary after execute_sync() finished. Lists failures with their
/// message so a partially successful batch can be acted upon.
void showSyncResultDialog(QWidget* parent, const sc::fs::SyncReport& report) {
  const bool hasFailures = !report.failures.empty();

  QDialog dialog(parent);
  dialog.setWindowTitle(sc::i18n::t("sync.result.title"));
  dialog.setMinimumWidth(520);
  dialog.resize(hasFailures ? 680 : 540, hasFailures ? 460 : 240);

  auto* layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(14, 14, 14, 10);
  layout->setSpacing(8);

  QString summary = sc::i18n::t("sync.result.summary")
                        .arg(grouped(report.created), grouped(report.overwritten),
                             grouped(report.deleted), grouped(report.failed));
  if (report.cancelled > 0) {
    summary += sc::i18n::t("sync.result.cancelled").arg(grouped(report.cancelled));
  }
  auto* summaryLabel = new QLabel(summary, &dialog);
  summaryLabel->setStyleSheet(QStringLiteral("font-weight:600;"));
  layout->addWidget(summaryLabel);
  layout->addWidget(new QLabel(
      sc::i18n::t("sync.result.elapsed").arg(QString::number(report.elapsedMs / 1000.0, 'f', 2)),
      &dialog));

  if (hasFailures) {
    auto* label = new QLabel(sc::i18n::t("sync.result.failures").arg(grouped(report.failures.size())),
                             &dialog);
    label->setProperty("dim", true);
    layout->addWidget(label);

    auto* list = new QListWidget(&dialog);
    for (const sc::fs::SyncItemResult& failure : report.failures) {
      QString text = QStringLiteral("%1  %2")
                         .arg(directionText(failure.action),
                              QString::fromStdString(failure.relPath));
      if (failure.code != sc::fs::SyncIssueCode::None) {
        text += QStringLiteral(" — %1").arg(syncIssueText(failure.code, failure.detail));
      }
      list->addItem(text);
    }
    layout->addWidget(list, 1);
  } else {
    layout->addStretch(1);
  }

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok, &dialog);
  QPushButton* okButton = buttons->button(QDialogButtonBox::Ok);
  if (okButton != nullptr) okButton->setText(sc::i18n::t("common.ok"));
  QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  layout->addWidget(buttons);

  dialog.exec();
}

}  // namespace

// --- worker plumbing (private to this translation unit) --------------------

struct MainWindow::ScanJob {
  std::unique_ptr<sc::fs::ScanResult> result;
  std::string error;
  std::filesystem::path leftRoot;
  std::filesystem::path rightRoot;
  /// Session data of this very scan: reported on success even if the user
  /// changes the controls while the worker runs.
  QString mode;
  QStringList excludes;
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

struct MainWindow::SyncJob {
  std::vector<sc::fs::SyncOp> ops;
  std::filesystem::path leftRoot;
  std::filesystem::path rightRoot;
  sc::fs::SyncReport report;
  std::string error;
};

/// Bridges ISyncProgress to the GUI. execute_sync() calls back once per item;
/// posting each of those would flood the event loop, so updates are batched to
/// roughly kSyncProgressPosts messages per run (plus the final one).
struct MainWindow::SyncProgressSinkImpl final : sc::fs::ISyncProgress {
  MainWindow* window = nullptr;
  std::uint32_t lastPosted = 0;

  explicit SyncProgressSinkImpl(MainWindow* owner) : window(owner) {}

  void on_progress(std::uint32_t done, std::uint32_t total) override {
    if (total == 0) return;
    const std::uint32_t chunk = std::max<std::uint32_t>(
        1U, (total + kSyncProgressPosts - 1U) / kSyncProgressPosts);
    if (done != total && done - lastPosted < chunk) return;
    lastPosted = done;
    MainWindow* target = window;
    if (target == nullptr) return;
    QMetaObject::invokeMethod(
        target, [target, done, total]() { target->updateSyncProgress(done, total); },
        Qt::QueuedConnection);
  }

  bool is_cancelled() const override {
    return window != nullptr &&
           window->syncCancelRequested_.load(std::memory_order_relaxed);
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
  // Start with the cursor where the user is most likely to type, not on the
  // mode combo (whose focus ring is loud at startup).
  leftPathEdit_->setFocus(Qt::OtherFocusReason);
  updateSyncUi();
  updateMarkActions();
}

MainWindow::~MainWindow() {
  closing_ = true;
  cancelRequested_.store(true, std::memory_order_relaxed);
  syncCancelRequested_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
  if (syncWorker_.joinable()) syncWorker_.join();
}

void MainWindow::buildUi() {
  auto* central = new QWidget(this);
  auto* outer = new QVBoxLayout(central);
  outer->setContentsMargins(10, 10, 10, 8);
  outer->setSpacing(8);

  // Toolbar: a plain widget so the style sheet can own every pixel. Two rows:
  // paths/compare on top, ignore rules and sync below.
  toolbar_ = new QWidget(central);
  toolbar_->setObjectName(QStringLiteral("toolbarRow"));
  auto* toolbarLayout = new QVBoxLayout(toolbar_);
  toolbarLayout->setContentsMargins(0, 0, 0, 0);
  toolbarLayout->setSpacing(6);

  // The actions get their own strip directly under the menu bar, above the
  // folder paths: they apply to the comparison as a whole, not to one field.
  auto* actionRow = new QHBoxLayout();
  actionRow->setContentsMargins(0, 0, 0, 0);
  actionRow->setSpacing(6);

  auto* row = new QHBoxLayout();
  row->setContentsMargins(0, 0, 0, 0);
  row->setSpacing(6);

  leftLabel_ = new QLabel(sc::i18n::t("main.side.left"), toolbar_);
  row->addWidget(leftLabel_);

  leftPathEdit_ = new QLineEdit(toolbar_);
  leftPathEdit_->setObjectName(QStringLiteral("leftPathEdit"));
  leftPathEdit_->setPlaceholderText(sc::i18n::t("main.left.placeholder"));
  leftPathEdit_->setClearButtonEnabled(true);
  row->addWidget(leftPathEdit_, 1);

  browseLeftButton_ = new QPushButton(sc::i18n::t("common.browse"), toolbar_);
  browseLeftButton_->setMinimumWidth(kBrowseButtonWidth);
  browseLeftButton_->setToolTip(sc::i18n::t("main.left.title"));
  row->addWidget(browseLeftButton_);

  swapButton_ = new QPushButton(QStringLiteral("\u21C4"), toolbar_);  // "⇄"
  swapButton_->setObjectName(QStringLiteral("swapButton"));
  swapButton_->setFixedWidth(36);
  swapButton_->setToolTip(
      sc::i18n::t("main.swap.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::SwapPaths)));
  row->addWidget(swapButton_);

  rightLabel_ = new QLabel(sc::i18n::t("main.side.right"), toolbar_);
  row->addWidget(rightLabel_);

  rightPathEdit_ = new QLineEdit(toolbar_);
  rightPathEdit_->setObjectName(QStringLiteral("rightPathEdit"));
  rightPathEdit_->setPlaceholderText(sc::i18n::t("main.right.placeholder"));
  rightPathEdit_->setClearButtonEnabled(true);
  row->addWidget(rightPathEdit_, 1);

  browseRightButton_ = new QPushButton(sc::i18n::t("common.browse"), toolbar_);
  browseRightButton_->setMinimumWidth(kBrowseButtonWidth);
  browseRightButton_->setToolTip(sc::i18n::t("main.right.title"));
  row->addWidget(browseRightButton_);

  compareButton_ = new QPushButton(sc::i18n::t("main.compare"), toolbar_);
  compareButton_->setProperty("accent", true);
  compareButton_->setMinimumWidth(78);
  compareButton_->setToolTip(sc::i18n::t("main.compare.tooltip"));
  actionRow->addWidget(compareButton_);

  refreshButton_ = new QPushButton(sc::i18n::t("main.refresh"), toolbar_);
  refreshButton_->setToolTip(
      sc::i18n::t("main.refresh.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::Refresh)));
  actionRow->addWidget(refreshButton_);

  modeCombo_ = new QComboBox(toolbar_);
  modeCombo_->addItem(sc::i18n::t("main.mode.fast"),
                      static_cast<int>(sc::fs::CompareMode::Fast));
  modeCombo_->addItem(sc::i18n::t("main.mode.time"), static_cast<int>(sc::fs::CompareMode::TimeOnly));
  modeCombo_->addItem(sc::i18n::t("main.mode.content"), static_cast<int>(sc::fs::CompareMode::Content));
  modeCombo_->setMinimumWidth(150);
  modeCombo_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
  modeCombo_->setToolTip(sc::i18n::t("main.mode.tooltip"));
  actionRow->addWidget(modeCombo_);

  differencesOnlyCheck_ = new QCheckBox(sc::i18n::t("main.onlyDifferences"), toolbar_);
  differencesOnlyCheck_->setChecked(true);
  differencesOnlyCheck_->setToolTip(sc::i18n::t("main.onlyDifferences.tooltip"));
  actionRow->addWidget(differencesOnlyCheck_);

  toolbarLayout->addLayout(actionRow);
  toolbarLayout->addLayout(row);

  // Second toolbar row: ignore rules (session scoped) and the sync controls.
  // Ignore rules and the sync controls belong on the same strip: both act on
  // the comparison as a whole, and the rule field absorbs the leftover width.
  // A hairline keeps the comparison settings from reading as one cluster with
  // the ignore rules.
  actionRow->addSpacing(6);
  auto* divider = new QFrame(toolbar_);
  divider->setObjectName(QStringLiteral("toolbarDivider"));
  divider->setFixedWidth(1);
  divider->setFrameShape(QFrame::NoFrame);
  actionRow->addWidget(divider);
  actionRow->addSpacing(6);

  ignoreLabel_ = new QLabel(sc::i18n::t("main.ignore"), toolbar_);
  ignoreLabel_->setProperty("dim", true);
  actionRow->addWidget(ignoreLabel_);

  ignoreEdit_ = new QLineEdit(toolbar_);
  ignoreEdit_->setObjectName(QStringLiteral("ignoreEdit"));
  ignoreEdit_->setPlaceholderText(sc::i18n::t("main.ignore.placeholder"));
  ignoreEdit_->setClearButtonEnabled(true);
  ignoreEdit_->setToolTip(
      sc::i18n::t("main.ignore.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::FocusIgnoreRules)));
  actionRow->addWidget(ignoreEdit_, 1);

  actionRow->addSpacing(8);

  syncCountLabel_ = new QLabel(sc::i18n::t("main.sync.pendingZero"), toolbar_);
  syncCountLabel_->setProperty("dim", true);
  syncCountLabel_->setToolTip(
      sc::i18n::t("main.sync.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::CopyToRight),
               sc::shortcuts::keysText(sc::shortcuts::Id::CopyToLeft),
               sc::shortcuts::keysText(sc::shortcuts::Id::ToggleMark)));
  actionRow->addWidget(syncCountLabel_);

  syncButton_ = new QPushButton(sc::i18n::t("main.sync.button"), toolbar_);
  syncButton_->setEnabled(false);
  syncButton_->setToolTip(sc::i18n::t("main.sync.button.tooltip"));
  actionRow->addWidget(syncButton_);

  splitter_ = new QSplitter(Qt::Horizontal, central);
  splitter_->setHandleWidth(6);
  splitter_->setChildrenCollapsible(false);
  leftView_ = new QTreeView(splitter_);
  leftView_->setObjectName(QStringLiteral("leftView"));
  rightView_ = new QTreeView(splitter_);
  rightView_->setObjectName(QStringLiteral("rightView"));
  configureView(leftView_, model_, /*leftSide=*/true);
  configureView(rightView_, model_, /*leftSide=*/false);
  splitter_->addWidget(leftView_);
  splitter_->addWidget(rightView_);
  splitter_->setStretchFactor(0, 1);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes(QList<int>{640, 640});

  // The history pane lives in a second splitter so it can slide in and out
  // without the two comparison trees knowing about it.
  historyPanel_ = new sc::ui::HistoryPanel(central);
  historyPanel_->hide();

  bodySplitter_ = new QSplitter(Qt::Horizontal, central);
  bodySplitter_->setObjectName(QStringLiteral("bodySplitter"));
  bodySplitter_->setHandleWidth(5);
  bodySplitter_->setChildrenCollapsible(false);
  bodySplitter_->addWidget(splitter_);
  bodySplitter_->addWidget(historyPanel_);
  bodySplitter_->setStretchFactor(0, 1);
  bodySplitter_->setStretchFactor(1, 0);
  // The handle colours live in the application style sheet (#bodySplitter).

  // The folder comparison is the first page of the tab host; every double-click
  // on a file adds another page, so details no longer take over the desktop.
  folderPage_ = new QWidget(central);
  folderPage_->setObjectName(QStringLiteral("folderComparePage"));
  auto* folderLayout = new QVBoxLayout(folderPage_);
  folderLayout->setContentsMargins(0, 0, 0, 0);
  folderLayout->setSpacing(0);
  folderLayout->addWidget(bodySplitter_, 1);

  tabs_ = new QTabWidget(central);
  tabs_->setObjectName(QStringLiteral("comparisonTabs"));
  tabs_->setDocumentMode(true);
  tabs_->setMovable(true);
  tabs_->setElideMode(Qt::ElideRight);
  tabs_->setUsesScrollButtons(true);
  tabs_->tabBar()->setExpanding(false);
  tabs_->tabBar()->setDrawBase(false);
  tabs_->addTab(folderPage_, sc::i18n::t("main.tab.folders"));
  // The folder page must stay open; it has no close button of its own.
  tabs_->tabBar()->setTabButton(0, QTabBar::RightSide, nullptr);
  connect(tabs_, &QTabWidget::tabCloseRequested, this, &MainWindow::closeDetailTab);

  outer->addWidget(toolbar_, 0);
  outer->addWidget(tabs_, 1);
  setCentralWidget(central);

  QStatusBar* bar = statusBar();
  bar->setSizeGripEnabled(false);

  countsLabel_ = new QLabel(bar);
  countsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  statsLabel_ = new QLabel(bar);
  statsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);

  cancelSyncButton_ = new QPushButton(sc::i18n::t("main.cancelSync"), bar);
  cancelSyncButton_->setToolTip(sc::i18n::t("main.cancelSync.tooltip"));
  cancelSyncButton_->setVisible(false);

  progressBar_ = new QProgressBar(bar);
  progressBar_->setRange(0, 0);  // indeterminate while scanning
  progressBar_->setTextVisible(false);
  progressBar_->setFixedWidth(kProgressBarWidth);
  progressBar_->setVisible(false);

  bar->addPermanentWidget(countsLabel_);
  bar->addPermanentWidget(statsLabel_);
  bar->addPermanentWidget(cancelSyncButton_);
  bar->addPermanentWidget(progressBar_);
  bar->showMessage(sc::i18n::t("main.status.ready"));

  swapButton_->setCursor(Qt::PointingHandCursor);
  compareButton_->setCursor(Qt::PointingHandCursor);
  refreshButton_->setCursor(Qt::PointingHandCursor);

  // Del, Space and the unmodified arrow keys must keep editing text instead of
  // triggering the window-level shortcuts; see eventFilter().
  for (QLineEdit* edit : {leftPathEdit_, rightPathEdit_, ignoreEdit_}) {
    edit->installEventFilter(this);
  }

  buildMenu();
}

void MainWindow::buildMenu() {
  // The start page owns the entry flow; this menu only asks the controller,
  // which keeps the two window types from reaching into each other. Every
  // key binding comes from the shared table in ShortcutsDialog.h.
  fileMenu_ = menuBar()->addMenu(sc::i18n::t("menu.file"));

  newComparisonAction_ = fileMenu_->addAction(sc::i18n::t("menu.file.new"));
  newComparisonAction_->setObjectName(QStringLiteral("actionNewComparison"));
  newComparisonAction_->setShortcut(sc::shortcuts::key(sc::shortcuts::Id::NewComparison));
  newComparisonAction_->setToolTip(
      sc::i18n::t("menu.file.new.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::NewComparison)));
  connect(newComparisonAction_, &QAction::triggered, this, &MainWindow::newComparisonRequested);

  startPageAction_ = fileMenu_->addAction(sc::i18n::t("menu.file.startPage"));
  startPageAction_->setToolTip(sc::i18n::t("menu.file.startPage.tooltip"));
  connect(startPageAction_, &QAction::triggered, this, &MainWindow::showStartPageRequested);

  historyAction_ = fileMenu_->addAction(sc::i18n::t("menu.file.history"));
  historyAction_->setObjectName(QStringLiteral("actionHistory"));
  historyAction_->setCheckable(true);
  historyAction_->setShortcut(sc::shortcuts::key(sc::shortcuts::Id::History));
  historyAction_->setToolTip(
      sc::i18n::t("menu.file.history.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::History)));
  connect(historyAction_, &QAction::toggled, this, &MainWindow::setHistoryPanelVisible);

  // --- theme ---------------------------------------------------------------
  themeMenu_ = menuBar()->addMenu(sc::i18n::t("menu.theme"));

  themeToggleAction_ = themeMenu_->addAction(sc::i18n::t("menu.theme.toggle"));
  themeToggleAction_->setObjectName(QStringLiteral("actionToggleTheme"));
  connect(themeToggleAction_, &QAction::triggered, this, &MainWindow::toggleTheme);

  followSystemAction_ = themeMenu_->addAction(sc::i18n::t("menu.theme.followSystem"));
  followSystemAction_->setObjectName(QStringLiteral("actionFollowSystemTheme"));
  followSystemAction_->setCheckable(true);
  followSystemAction_->setChecked(sc::ui::themePreference().followSystem);
  followSystemAction_->setToolTip(sc::i18n::t("menu.theme.followSystem.tooltip"));
  connect(followSystemAction_, &QAction::toggled, this, &MainWindow::setFollowSystemTheme);
  updateThemeActions();

  helpMenu_ = menuBar()->addMenu(sc::i18n::t("menu.help"));

  shortcutsAction_ = helpMenu_->addAction(sc::i18n::t("menu.help.shortcuts"));
  shortcutsAction_->setObjectName(QStringLiteral("actionShowShortcuts"));
  shortcutsAction_->setShortcut(sc::shortcuts::key(sc::shortcuts::Id::ShowShortcuts));
  shortcutsAction_->setToolTip(
      sc::i18n::t("menu.help.shortcuts.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::ShowShortcuts)));
  connect(shortcutsAction_, &QAction::triggered, this, &MainWindow::showShortcuts);

  updateAction_ = helpMenu_->addAction(sc::i18n::t("menu.help.update"));
  updateAction_->setObjectName(QStringLiteral("actionCheckUpdate"));
  updateAction_->setToolTip(sc::i18n::t("menu.help.update.tooltip"));
  connect(updateAction_, &QAction::triggered, this, [this]() { sc::ui::showUpdateDialog(this); });

  // 帮助 › 语言: the language pack picker. The submenu rebuilds itself every time
  // it opens, so a pack dropped into the user folder appears without a restart.
  languageMenu_ = sc::ui::createLanguageMenu(helpMenu_, QStringLiteral("menuLanguage"));
  helpMenu_->addMenu(languageMenu_);

  aboutAction_ = helpMenu_->addAction(sc::i18n::t("menu.help.about"));
  aboutAction_->setObjectName(QStringLiteral("actionAbout"));
  aboutAction_->setToolTip(sc::i18n::t("menu.help.about.tooltip"));
  connect(aboutAction_, &QAction::triggered, this, &MainWindow::showAbout);
}

// --- language --------------------------------------------------------------

void MainWindow::changeEvent(QEvent* event) {
  QMainWindow::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslate();
  }
}

void MainWindow::retranslate() {
  // Menus first: QMenu::setTitle() also updates the action that owns the
  // submenu, so 文件 / 主题 / 帮助 follow without touching the menu bar.
  if (fileMenu_ != nullptr) fileMenu_->setTitle(sc::i18n::t("menu.file"));
  if (themeMenu_ != nullptr) themeMenu_->setTitle(sc::i18n::t("menu.theme"));
  if (helpMenu_ != nullptr) helpMenu_->setTitle(sc::i18n::t("menu.help"));
  if (languageMenu_ != nullptr) sc::ui::refreshLanguageMenu(languageMenu_);

  if (newComparisonAction_ != nullptr) {
    newComparisonAction_->setText(sc::i18n::t("menu.file.new"));
    newComparisonAction_->setToolTip(
        sc::i18n::t("menu.file.new.tooltip")
            .arg(sc::shortcuts::keysText(sc::shortcuts::Id::NewComparison)));
  }
  if (startPageAction_ != nullptr) {
    startPageAction_->setText(sc::i18n::t("menu.file.startPage"));
    startPageAction_->setToolTip(sc::i18n::t("menu.file.startPage.tooltip"));
  }
  if (historyAction_ != nullptr) {
    historyAction_->setText(sc::i18n::t("menu.file.history"));
    historyAction_->setToolTip(
        sc::i18n::t("menu.file.history.tooltip")
            .arg(sc::shortcuts::keysText(sc::shortcuts::Id::History)));
  }
  if (themeToggleAction_ != nullptr) themeToggleAction_->setText(sc::i18n::t("menu.theme.toggle"));
  if (followSystemAction_ != nullptr) {
    followSystemAction_->setText(sc::i18n::t("menu.theme.followSystem"));
    followSystemAction_->setToolTip(sc::i18n::t("menu.theme.followSystem.tooltip"));
  }
  if (shortcutsAction_ != nullptr) {
    shortcutsAction_->setText(sc::i18n::t("menu.help.shortcuts"));
    shortcutsAction_->setToolTip(
        sc::i18n::t("menu.help.shortcuts.tooltip")
            .arg(sc::shortcuts::keysText(sc::shortcuts::Id::ShowShortcuts)));
  }
  if (updateAction_ != nullptr) {
    updateAction_->setText(sc::i18n::t("menu.help.update"));
    updateAction_->setToolTip(sc::i18n::t("menu.help.update.tooltip"));
  }
  if (aboutAction_ != nullptr) {
    aboutAction_->setText(sc::i18n::t("menu.help.about"));
    aboutAction_->setToolTip(sc::i18n::t("menu.help.about.tooltip"));
  }

  // Toolbar.
  if (leftLabel_ != nullptr) leftLabel_->setText(sc::i18n::t("main.side.left"));
  if (rightLabel_ != nullptr) rightLabel_->setText(sc::i18n::t("main.side.right"));
  if (ignoreLabel_ != nullptr) ignoreLabel_->setText(sc::i18n::t("main.ignore"));
  if (leftPathEdit_ != nullptr) {
    leftPathEdit_->setPlaceholderText(sc::i18n::t("main.left.placeholder"));
  }
  if (rightPathEdit_ != nullptr) {
    rightPathEdit_->setPlaceholderText(sc::i18n::t("main.right.placeholder"));
  }
  if (browseLeftButton_ != nullptr) {
    browseLeftButton_->setText(sc::i18n::t("common.browse"));
    browseLeftButton_->setToolTip(sc::i18n::t("main.left.title"));
  }
  if (browseRightButton_ != nullptr) {
    browseRightButton_->setText(sc::i18n::t("common.browse"));
    browseRightButton_->setToolTip(sc::i18n::t("main.right.title"));
  }
  if (swapButton_ != nullptr) {
    swapButton_->setToolTip(sc::i18n::t("main.swap.tooltip")
                                .arg(sc::shortcuts::keysText(sc::shortcuts::Id::SwapPaths)));
  }
  if (compareButton_ != nullptr) {
    compareButton_->setText(sc::i18n::t("main.compare"));
    compareButton_->setToolTip(sc::i18n::t("main.compare.tooltip"));
  }
  if (refreshButton_ != nullptr) {
    refreshButton_->setText(sc::i18n::t("main.refresh"));
    refreshButton_->setToolTip(sc::i18n::t("main.refresh.tooltip")
                                   .arg(sc::shortcuts::keysText(sc::shortcuts::Id::Refresh)));
  }
  if (modeCombo_ != nullptr) {
    // Labels are tied to their compare mode data, not to their position, so the
    // current selection survives the rewrite.
    const auto setLabel = [this](sc::fs::CompareMode mode, const char* key) {
      const int index = modeCombo_->findData(static_cast<int>(mode));
      if (index >= 0) modeCombo_->setItemText(index, sc::i18n::t(key));
    };
    setLabel(sc::fs::CompareMode::Fast, "main.mode.fast");
    setLabel(sc::fs::CompareMode::TimeOnly, "main.mode.time");
    setLabel(sc::fs::CompareMode::Content, "main.mode.content");
    modeCombo_->setToolTip(sc::i18n::t("main.mode.tooltip"));
  }
  if (differencesOnlyCheck_ != nullptr) {
    differencesOnlyCheck_->setText(sc::i18n::t("main.onlyDifferences"));
    differencesOnlyCheck_->setToolTip(sc::i18n::t("main.onlyDifferences.tooltip"));
  }
  if (ignoreEdit_ != nullptr) {
    ignoreEdit_->setPlaceholderText(sc::i18n::t("main.ignore.placeholder"));
    ignoreEdit_->setToolTip(
        sc::i18n::t("main.ignore.tooltip")
            .arg(sc::shortcuts::keysText(sc::shortcuts::Id::FocusIgnoreRules)));
  }
  if (syncButton_ != nullptr) {
    syncButton_->setText(sc::i18n::t("main.sync.button"));
    syncButton_->setToolTip(sc::i18n::t("main.sync.button.tooltip"));
  }
  if (cancelSyncButton_ != nullptr) {
    cancelSyncButton_->setText(sc::i18n::t("main.cancelSync"));
    cancelSyncButton_->setToolTip(sc::i18n::t("main.cancelSync.tooltip"));
  }
  if (tabs_ != nullptr && tabs_->count() > 0) {
    tabs_->setTabText(0, sc::i18n::t("main.tab.folders"));
  }

  // Actions whose text lives in the shared shortcut table.
  updateThemeActions();
  updateSyncUi();
  updateCountsText();
  updateMarkActions();
  // The model's column titles and sync tooltips are data, not widget texts.
  if (model_ != nullptr) model_->refreshLanguage();

  // An untouched status bar still shows the "pick two folders" hint; a running
  // or finished comparison owns its message and must not be reset to it.
  if (!scanning_ && !syncing_ && compareLeftRoot_.empty()) {
    statusBar()->showMessage(sc::i18n::t("main.status.ready"));
  }
}

void MainWindow::setSession(const QString& mode, const QStringList& excludes) {
  sc::fs::CompareMode restored = sc::fs::CompareMode::Fast;
  if (modeFromToken(mode, restored)) {
    const int index = modeCombo_->findData(static_cast<int>(restored));
    if (index >= 0) modeCombo_->setCurrentIndex(index);
  }
  // Restoring a session restores its rules exactly, including "no rules".
  ignoreEdit_->setText(excludes.join(QStringLiteral("; ")));
}

void MainWindow::setRecentComparisons(const QVector<sc::ui::RecentEntry>& entries) {
  if (historyPanel_ != nullptr) historyPanel_->setEntries(entries);
}

void MainWindow::setHistoryPanelVisible(bool visible) {
  if (historyPanel_ == nullptr || bodySplitter_ == nullptr) return;

  // The menu action and the panel's close button both funnel through here; the
  // guard keeps the action's check state and the panel's visibility in sync
  // without recursing. isHidden() rather than isVisible() so a toggle before
  // the window is shown still records the requested state.
  if (visible == !historyPanel_->isHidden()) {
    if (historyAction_ != nullptr) historyAction_->setChecked(visible);
    return;
  }

  if (visible) {
    // The pane lives in the folder page; showing it while a detail tab is
    // active would appear to do nothing, so bring that page forward first.
    if (tabs_ != nullptr && tabs_->currentWidget() != folderPage_ && folderPage_ != nullptr) {
      tabs_->setCurrentWidget(folderPage_);
    }
    // HistoryPanel::showEvent() rebuilds the rows, so the day headings and
    // clocks are current even after the panel was closed for a long time.
    historyPanel_->show();
    const int total = bodySplitter_->width();
    const int maximum = std::max(260, total - 480);
    const int width = std::clamp(historyPanelWidth_, 260, maximum);
    bodySplitter_->setSizes({std::max(0, total - width), width});
  } else {
    const QList<int> sizes = bodySplitter_->sizes();
    if (sizes.size() == 2 && sizes.at(1) >= 260) historyPanelWidth_ = sizes.at(1);
    historyPanel_->hide();
  }
  if (historyAction_ != nullptr) historyAction_->setChecked(visible);
}

void MainWindow::toggleTheme() {
  sc::ui::ThemePreference preference = sc::ui::themePreference();
  // Switching by hand is an explicit choice, so it stops following the OS.
  preference.followSystem = false;
  preference.mode = sc::ui::currentThemeMode() == sc::ui::ThemeMode::Light
                        ? sc::ui::ThemeMode::Dark
                        : sc::ui::ThemeMode::Light;
  sc::ui::setThemePreference(preference);
  sc::ui::applyTheme(*qApp, preference.mode);
}

void MainWindow::setFollowSystemTheme(bool enabled) {
  sc::ui::ThemePreference preference = sc::ui::themePreference();
  preference.followSystem = enabled;
  sc::ui::setThemePreference(preference);
  sc::ui::applyTheme(*qApp, enabled ? sc::ui::systemThemeMode() : preference.mode);
}

void MainWindow::updateThemeActions() {
  if (themeToggleAction_ == nullptr) return;
  const bool light = sc::ui::currentThemeMode() == sc::ui::ThemeMode::Light;
  themeToggleAction_->setText(light ? sc::i18n::t("menu.theme.toggle.currentLight")
                                    : sc::i18n::t("menu.theme.toggle.currentDark"));
  themeToggleAction_->setToolTip(light ? sc::i18n::t("menu.theme.toggle.dark")
                                       : sc::i18n::t("menu.theme.toggle.light"));
  if (followSystemAction_ != nullptr) {
    // setChecked() would re-enter the handler that updated us; the blocker
    // keeps the menu in step with the stored preference.
    const QSignalBlocker blocker(followSystemAction_);
    followSystemAction_->setChecked(sc::ui::themePreference().followSystem);
  }
}

void MainWindow::handleThemeChanged() {
  // Colours and icons cached at construction time follow the new tokens here;
  // everything else is repainted by the style-sheet application.
  if (model_ != nullptr) model_->refreshThemeColors();
  if (tabs_ != nullptr) {
    for (int index = 0; index < tabs_->count(); ++index) {
      auto* button = qobject_cast<QToolButton*>(
          tabs_->tabBar()->tabButton(index, QTabBar::RightSide));
      if (button != nullptr) button->setIcon(tabCloseIcon());
    }
  }
  updateThemeActions();
  update();
}

void MainWindow::connectSignals() {
  createShortcutActions();
  createMarkActions();

  connect(&sc::ui::ThemeNotifier::instance(), &sc::ui::ThemeNotifier::themeChanged, this,
          &MainWindow::handleThemeChanged);

  connect(historyPanel_, &sc::ui::HistoryPanel::entryActivated, this,
          &MainWindow::historyComparisonRequested);
  connect(historyPanel_, &sc::ui::HistoryPanel::closeRequested, this,
          [this]() { setHistoryPanelVisible(false); });

  connect(compareButton_, &QPushButton::clicked, this, &MainWindow::startCompare);
  connect(refreshButton_, &QPushButton::clicked, this, &MainWindow::startCompare);
  connect(swapButton_, &QPushButton::clicked, this, &MainWindow::swapPaths);
  connect(syncButton_, &QPushButton::clicked, this, &MainWindow::openSyncPreview);
  connect(cancelSyncButton_, &QPushButton::clicked, this, &MainWindow::cancelSync);

  connect(browseLeftButton_, &QPushButton::clicked, this,
          [this]() { browseInto(leftPathEdit_, sc::i18n::t("main.left.title")); });
  connect(browseRightButton_, &QPushButton::clicked, this,
          [this]() { browseInto(rightPathEdit_, sc::i18n::t("main.right.title")); });

  connect(leftPathEdit_, &QLineEdit::returnPressed, this, &MainWindow::startCompare);
  connect(rightPathEdit_, &QLineEdit::returnPressed, this, &MainWindow::startCompare);
  connect(ignoreEdit_, &QLineEdit::returnPressed, this, &MainWindow::startCompare);

  connect(differencesOnlyCheck_, &QCheckBox::toggled, this,
          &MainWindow::applyDifferenceFilter);

  connect(model_, &FolderCompareModel::marksChanged, this, &MainWindow::updateSyncUi);
  connect(model_, &FolderCompareModel::modelReset, this, [this]() {
    updateMarkActions();
  });

  // Mark actions follow the selection of whichever pane has the focus.
  connect(leftView_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
          [this](const QItemSelection&, const QItemSelection&) { updateMarkActions(); });
  connect(rightView_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
          [this](const QItemSelection&, const QItemSelection&) { updateMarkActions(); });

  // Context menu with the same actions, on either tree.
  const auto installMarkMenu = [this](QTreeView* view) {
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view, &QWidget::customContextMenuRequested, this,
            [this, view](const QPoint& position) { showMarkMenu(view, position); });
  };
  installMarkMenu(leftView_);
  installMarkMenu(rightView_);

  // Double-clicking a file row opens its text detail window. Directories keep
  // the view's built-in double-click expansion; openDetailWindow() ignores them.
  const auto installDetailOpen = [this](QTreeView* view) {
    connect(view, &QTreeView::doubleClicked, this, &MainWindow::openDetailWindow);
  };
  installDetailOpen(leftView_);
  installDetailOpen(rightView_);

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

/// Creates the window-level actions that have no menu page of their own. Every
/// key sequence is taken from the shared table in ShortcutsDialog.h, so the
/// help window and the live bindings cannot drift apart.
void MainWindow::createShortcutActions() {
  const auto makeAction = [this](sc::shortcuts::Id id, const char* objectName) -> QAction* {
    auto* action = new QAction(sc::shortcuts::actionText(id), this);
    action->setObjectName(QString::fromLatin1(objectName));
    action->setShortcut(sc::shortcuts::key(id));
    action->setToolTip(QStringLiteral("%1 (%2)")
                           .arg(sc::shortcuts::actionText(id),
                                sc::shortcuts::keysText(id)));
    addAction(action);  // window-level shortcut
    return action;
  };

  refreshAction_ = makeAction(sc::shortcuts::Id::Refresh, "actionRefresh");
  connect(refreshAction_, &QAction::triggered, this, &MainWindow::startCompare);

  swapAction_ = makeAction(sc::shortcuts::Id::SwapPaths, "actionSwapPaths");
  connect(swapAction_, &QAction::triggered, this, &MainWindow::swapPaths);

  nextDifferenceAction_ = makeAction(sc::shortcuts::Id::NextDifference, "actionNextDifference");
  connect(nextDifferenceAction_, &QAction::triggered, this, &MainWindow::selectNextDifference);

  focusIgnoreAction_ = makeAction(sc::shortcuts::Id::FocusIgnoreRules, "actionFocusIgnoreRules");
  connect(focusIgnoreAction_, &QAction::triggered, this, &MainWindow::focusIgnoreRules);

  closeWindowAction_ = makeAction(sc::shortcuts::Id::CloseWindow, "actionCloseWindow");
  connect(closeWindowAction_, &QAction::triggered, this, &MainWindow::closeActivePageOrWindow);

  nextTabAction_ = makeAction(sc::shortcuts::Id::NextTab, "actionNextTab");
  connect(nextTabAction_, &QAction::triggered, this, &MainWindow::activateNextTab);

  previousTabAction_ = makeAction(sc::shortcuts::Id::PreviousTab, "actionPreviousTab");
  connect(previousTabAction_, &QAction::triggered, this, &MainWindow::activatePreviousTab);

  // A dismissal rather than an operation: it stays enabled and the handler
  // refuses to interrupt a scan or a sync.
  clearStatusAction_ = makeAction(sc::shortcuts::Id::ClearStatus, "actionClearStatus");
  connect(clearStatusAction_, &QAction::triggered, this, &MainWindow::clearStatusText);

  // Space is scoped to the trees instead of the window: a Space typed into a
  // path or ignore-rules field must reach the editor and nothing else.
  const auto installMarkToggle = [this](QTreeView* view) {
    auto* shortcut = new QShortcut(sc::shortcuts::key(sc::shortcuts::Id::ToggleMark), view);
    shortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(shortcut, &QShortcut::activated, this, &MainWindow::toggleMarkInSelection);
  };
  installMarkToggle(leftView_);
  installMarkToggle(rightView_);
}

void MainWindow::createMarkActions() {
  const auto makeMarkAction = [this](const char* objectName, sc::shortcuts::Id id,
                                     sc::fs::SyncAction action) -> QAction* {
    auto* markAction = new QAction(sc::shortcuts::actionText(id), this);
    markAction->setObjectName(QString::fromLatin1(objectName));
    markAction->setShortcut(sc::shortcuts::key(id));
    markAction->setToolTip(QStringLiteral("%1 (%2)")
                               .arg(sc::shortcuts::actionText(id),
                                    sc::shortcuts::keysText(id)));
    connect(markAction, &QAction::triggered, this,
            [this, action]() { applyMarkAction(action); });
    addAction(markAction);  // window-level shortcut
    return markAction;
  };

  copyToRightAction_ =
      makeMarkAction("actionMarkCopyRight", sc::shortcuts::Id::CopyToRight,
                     sc::fs::SyncAction::CopyToRight);
  copyToLeftAction_ = makeMarkAction("actionMarkCopyLeft", sc::shortcuts::Id::CopyToLeft,
                                     sc::fs::SyncAction::CopyToLeft);

  // The deletions have no key of their own: a destructive action belongs in the
  // context menu, not on a keystroke that is easy to hit by accident.
  deleteLeftAction_ = new QAction(sc::i18n::t("tree.mark.deleteLeft"), this);
  deleteLeftAction_->setObjectName(QStringLiteral("actionMarkDeleteLeft"));
  deleteLeftAction_->setToolTip(sc::i18n::t("tree.mark.deleteLeft.tooltip"));
  connect(deleteLeftAction_, &QAction::triggered, this,
          [this]() { applyMarkAction(sc::fs::SyncAction::DeleteLeft); });
  addAction(deleteLeftAction_);

  deleteRightAction_ = new QAction(sc::i18n::t("tree.mark.deleteRight"), this);
  deleteRightAction_->setObjectName(QStringLiteral("actionMarkDeleteRight"));
  deleteRightAction_->setToolTip(sc::i18n::t("tree.mark.deleteRight.tooltip"));
  connect(deleteRightAction_, &QAction::triggered, this,
          [this]() { applyMarkAction(sc::fs::SyncAction::DeleteRight); });
  addAction(deleteRightAction_);

  clearMarksAction_ = new QAction(sc::shortcuts::actionText(sc::shortcuts::Id::ClearMarks), this);
  clearMarksAction_->setObjectName(QStringLiteral("actionClearMarks"));
  clearMarksAction_->setShortcut(sc::shortcuts::key(sc::shortcuts::Id::ClearMarks));
  clearMarksAction_->setToolTip(
      sc::i18n::t("tree.mark.clear.tooltip")
          .arg(sc::shortcuts::keysText(sc::shortcuts::Id::ClearMarks)));
  connect(clearMarksAction_, &QAction::triggered, this, [this]() { clearMarksInSelection(); });
  addAction(clearMarksAction_);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::ShortcutOverride) {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    const int key = keyEvent->key();
    const bool altHeld = (keyEvent->modifiers() & Qt::AltModifier) != 0;
    // Del, Space and the plain/Ctrl arrows belong to the text editor. Alt+Left
    // and Alt+Right are deliberately not accepted, so the mark shortcuts stay
    // usable while a path or rules field has the focus.
    if (key == Qt::Key_Delete || key == Qt::Key_Space ||
        ((key == Qt::Key_Left || key == Qt::Key_Right) && !altHeld)) {
      // Accepting the override suppresses the window shortcut so the editor
      // keeps its normal editing behaviour.
      event->accept();
      return true;
    }
  }
  return QMainWindow::eventFilter(watched, event);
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

void MainWindow::openDetailWindow(const QModelIndex& index) {
  if (!index.isValid() || model_ == nullptr || !model_->hasResult()) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  const auto entryIndex = static_cast<std::uint32_t>(index.internalId());
  if (entryIndex >= result->size()) return;
  const sc::fs::Entry& entry = result->at(entryIndex);
  if (entry.kind == sc::fs::EntryKind::Directory) {
    // The tree view already toggles expansion on double-click; opening a window
    // for a directory would swallow that behaviour.
    return;
  }
  const QString relativePath = model_->pathOf(index);
  if (relativePath.isEmpty()) return;
  if (compareLeftRoot_.empty() || compareRightRoot_.empty()) return;

  const QString leftRoot = QString::fromStdWString(compareLeftRoot_.wstring());
  const QString rightRoot = QString::fromStdWString(compareRightRoot_.wstring());
  const QString leftFile = entry.hasL
                               ? QDir::toNativeSeparators(QDir(leftRoot).filePath(relativePath))
                               : QString();
  const QString rightFile = entry.hasR
                                ? QDir::toNativeSeparators(QDir(rightRoot).filePath(relativePath))
                                : QString();

  // One tab per double-click; the tab host owns the page from then on.
  openDetailTab(leftFile, rightFile, relativePath);
}

void MainWindow::openDetailForPath(const QString& relativePath) {
  if (model_ == nullptr || !model_->hasResult()) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  // Walk the tree looking for the entry whose full path matches. The number of
  // entries is bounded by the scan, and this only runs once per --open.
  std::vector<std::uint32_t> stack{result->root()};
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();
    const sc::fs::Entry& entry = result->at(index);
    if (index != result->root() && entry.kind != sc::fs::EntryKind::Directory) {
      QString built;
      std::uint32_t cursor = index;
      while (cursor != result->root() && cursor != sc::fs::kInvalidIndex) {
        const sc::fs::Entry& node = result->at(cursor);
        const std::string_view raw = result->name_of(node);
        const QString name = QString::fromUtf8(raw.data(), static_cast<int>(raw.size()));
        built = built.isEmpty() ? name : name + QLatin1Char('/') + built;
        cursor = node.parent;
      }
      if (built.compare(relativePath, Qt::CaseInsensitive) == 0) {
        const QString leftRoot = QString::fromStdWString(compareLeftRoot_.wstring());
        const QString rightRoot = QString::fromStdWString(compareRightRoot_.wstring());
        const QString leftFile =
            entry.hasL ? QDir::toNativeSeparators(QDir(leftRoot).filePath(built)) : QString();
        const QString rightFile =
            entry.hasR ? QDir::toNativeSeparators(QDir(rightRoot).filePath(built)) : QString();
        openDetailTab(leftFile, rightFile, built);
        return;
      }
    }
    for (std::size_t i = 0; i < result->children_count(entry); ++i) {
      stack.push_back(result->children_begin(entry)[i]);
    }
  }
}

void MainWindow::openDetailTab(const QString& leftFile, const QString& rightFile,
                               const QString& relativePath) {
  if (tabs_ == nullptr) return;

  // A second double-click on the same row focuses the page instead of loading
  // the same bytes again.
  const int existing = findDetailTab(leftFile, rightFile);
  if (existing >= 0) {
    tabs_->setCurrentIndex(existing);
    return;
  }

  auto* detail = new DetailWindow(leftFile, rightFile, relativePath, tabs_);
  detail->setProperty("detailLeft", leftFile);
  detail->setProperty("detailRight", rightFile);

  QString title = QFileInfo(relativePath).fileName();
  if (title.isEmpty()) title = relativePath;
  const int index = tabs_->addTab(detail, title);
  tabs_->setTabToolTip(index,
                       sc::i18n::t("main.tab.detail.tooltip")
                           .arg(leftFile.isEmpty() ? sc::i18n::t("main.missing.left") : leftFile,
                                rightFile.isEmpty() ? sc::i18n::t("main.missing.right")
                                                    : rightFile));

  // Qt's built-in close button is a style pixmap that the dark theme cannot
  // recolour; a small tool button with the drawn glyph matches the rest.
  auto* closeButton = new QToolButton(tabs_->tabBar());
  closeButton->setObjectName(QStringLiteral("tabCloseButton"));
  closeButton->setIcon(tabCloseIcon());
  closeButton->setIconSize(QSize(12, 12));
  closeButton->setFixedSize(18, 18);
  closeButton->setAutoRaise(true);
  closeButton->setCursor(Qt::ArrowCursor);
  closeButton->setToolTip(sc::i18n::t("main.tab.close.tooltip"));
  connect(closeButton, &QToolButton::clicked, this, [this, detail]() {
    if (tabs_ == nullptr) return;
    const int pageIndex = tabs_->indexOf(detail);
    if (pageIndex >= 0) closeDetailTab(pageIndex);
  });
  tabs_->tabBar()->setTabButton(index, QTabBar::RightSide, closeButton);

  // Opening a page makes it the active one, like a browser.
  tabs_->setCurrentIndex(index);
}

int MainWindow::findDetailTab(const QString& leftFile, const QString& rightFile) const {
  if (tabs_ == nullptr) return -1;
  for (int index = 0; index < tabs_->count(); ++index) {
    QWidget* page = tabs_->widget(index);
    if (page == nullptr || page == folderPage_) continue;
    const QString left = page->property("detailLeft").toString();
    const QString right = page->property("detailRight").toString();
    if (left.compare(leftFile, Qt::CaseInsensitive) == 0 &&
        right.compare(rightFile, Qt::CaseInsensitive) == 0) {
      return index;
    }
  }
  return -1;
}

void MainWindow::closeDetailTab(int index) {
  if (tabs_ == nullptr || index < 0 || index >= tabs_->count()) return;
  QWidget* page = tabs_->widget(index);
  if (page == nullptr || page == folderPage_) return;
  tabs_->removeTab(index);
  // The page owns a loader thread; deleteLater() lets the removal settle before
  // the destructor joins that thread.
  page->deleteLater();
}

void MainWindow::closeActivePageOrWindow() {
  if (tabs_ == nullptr) {
    close();
    return;
  }
  // Edge behaviour: Ctrl+W closes the page, and only the folder comparison
  // (which cannot be closed) makes it close the window instead. The page is
  // identified by pointer, not by index, because tabs can be dragged around.
  const int index = tabs_->currentIndex();
  if (index >= 0 && tabs_->widget(index) != folderPage_) {
    closeDetailTab(index);
    return;
  }
  close();
}

void MainWindow::activateNextTab() {
  if (tabs_ == nullptr || tabs_->count() < 2) return;
  tabs_->setCurrentIndex((tabs_->currentIndex() + 1) % tabs_->count());
}

void MainWindow::activatePreviousTab() {
  if (tabs_ == nullptr || tabs_->count() < 2) return;
  const int previous = (tabs_->currentIndex() - 1 + tabs_->count()) % tabs_->count();
  tabs_->setCurrentIndex(previous);
}

void MainWindow::selectNextDifference() {
  if (scanning_ || syncing_ || !model_->hasResult()) return;
  QTreeView* view = activeView();
  if (view == nullptr) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  // Pre-order walk of the rows the model exposes. The "only differences" filter
  // is already baked into rowCount(), so hidden rows are skipped for free.
  std::vector<QModelIndex> order;
  std::vector<QModelIndex> stack;
  for (int row = model_->rowCount() - 1; row >= 0; --row) {
    stack.push_back(model_->index(row, 0));  // reversed, so popping yields view order
  }
  while (!stack.empty()) {
    const QModelIndex index = stack.back();
    stack.pop_back();
    order.push_back(index);
    for (int row = model_->rowCount(index) - 1; row >= 0; --row) {
      stack.push_back(model_->index(row, 0, index));
    }
  }
  if (order.empty()) return;

  // The current index may sit in any column, so rows are matched by their entry
  // id instead of by QModelIndex equality.
  const QModelIndex current = view->currentIndex();
  std::size_t start = 0;
  if (current.isValid()) {
    for (std::size_t i = 0; i < order.size(); ++i) {
      if (order[i].internalId() == current.internalId()) {
        start = i + 1;  // the row after the current one; wraps below
        break;
      }
    }
  }

  for (std::size_t step = 0; step < order.size(); ++step) {
    const QModelIndex& candidate = order[(start + step) % order.size()];
    const auto entryIndex = static_cast<std::uint32_t>(candidate.internalId());
    if (entryIndex >= result->size()) continue;
    if (result->at(entryIndex).status == sc::fs::EntryStatus::Same) continue;

    // Expand the ancestors so the row is really on screen, then select it: the
    // mark actions work on the selection, not on the current index.
    for (QModelIndex parent = candidate.parent(); parent.isValid(); parent = parent.parent()) {
      view->expand(parent);
    }
    view->selectionModel()->setCurrentIndex(
        candidate, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    view->scrollTo(candidate, QAbstractItemView::PositionAtCenter);
    view->setFocus(Qt::ShortcutFocusReason);
    return;
  }
}

void MainWindow::toggleMarkInSelection() {
  if (scanning_ || syncing_ || !model_->hasResult()) return;
  QTreeView* view = activeView();
  if (view == nullptr) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  // One Space press: every selected row that already carries a mark is cleared,
  // every unmarked row gets the direction its status suggests. Rows without a
  // suggestion (Same, Error) stay unmarked.
  for (const std::uint32_t entryIndex : selectedEntries(view)) {
    if (entryIndex >= result->size()) continue;
    const sc::fs::Entry& entry = result->at(entryIndex);

    if (entry.kind == sc::fs::EntryKind::Directory) {
      // A directory stands for its whole subtree: one Space either clears every
      // mark below it, or marks each file the way that file's status wants.
      std::vector<std::uint32_t> stack{entryIndex};
      std::vector<std::uint32_t> files;
      bool hasMark = false;
      while (!stack.empty()) {
        const std::uint32_t index = stack.back();
        stack.pop_back();
        if (index >= result->size()) continue;
        if (model_->markOf(index) != sc::fs::SyncAction::None) hasMark = true;
        const sc::fs::Entry& node = result->at(index);
        if (node.kind != sc::fs::EntryKind::Directory) {
          files.push_back(index);
          continue;
        }
        const std::size_t children = result->children_count(node);
        const std::uint32_t* childIndices = result->children_begin(node);
        for (std::size_t i = 0; i < children; ++i) stack.push_back(childIndices[i]);
      }
      for (const std::uint32_t file : files) {
        if (hasMark) {
          model_->setMark(file, sc::fs::SyncAction::None);
          continue;
        }
        const sc::fs::SyncAction direction = suggestedMark(result->at(file));
        if (direction != sc::fs::SyncAction::None &&
            entrySupportsAction(file, direction)) {
          model_->setMark(file, direction);
        }
      }
      continue;
    }

    if (model_->markOf(entryIndex) != sc::fs::SyncAction::None) {
      model_->setMark(entryIndex, sc::fs::SyncAction::None);
      continue;
    }
    const sc::fs::SyncAction direction = suggestedMark(entry);
    if (direction != sc::fs::SyncAction::None && entrySupportsAction(entryIndex, direction)) {
      model_->setMark(entryIndex, direction);
    }
  }
  updateMarkActions();
}

void MainWindow::focusIgnoreRules() {
  if (ignoreEdit_ == nullptr) return;
  ignoreEdit_->setFocus(Qt::ShortcutFocusReason);
  ignoreEdit_->selectAll();
}

void MainWindow::clearStatusText() {
  // Esc dismisses the transient hint in the status bar. It never aborts a scan
  // or a sync; those have their own cancel button and their own progress text.
  if (scanning_ || syncing_) return;
  statusBar()->clearMessage();
}

void MainWindow::showShortcuts() {
  ShortcutsDialog dialog(this);
  dialog.exec();
}

void MainWindow::showAbout() {
  AboutDialog dialog(this);
  dialog.exec();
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

std::vector<std::string> MainWindow::ignoreRules() const {
  const QStringList texts = ignoreRuleTexts();
  std::vector<std::string> rules;
  rules.reserve(static_cast<std::size_t>(texts.size()));
  for (const QString& rule : texts) {
    rules.push_back(rule.toStdString());  // UTF-8
  }
  return rules;
}

QStringList MainWindow::ignoreRuleTexts() const {
  QStringList rules;
  if (ignoreEdit_ == nullptr) return rules;
  const QStringList parts = ignoreEdit_->text().split(QLatin1Char(';'), Qt::SkipEmptyParts);
  for (const QString& raw : parts) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) continue;
    rules.append(trimmed);
  }
  return rules;
}

void MainWindow::startCompare() {
  if (scanning_ || syncing_) return;

  const QString leftText = leftPathEdit_->text().trimmed();
  const QString rightText = rightPathEdit_->text().trimmed();
  if (leftText.isEmpty() || rightText.isEmpty()) {
    QMessageBox::information(this, QStringLiteral("SuperCompare"),
                             sc::i18n::t("main.needBothFolders"));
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
  options.rules.exclude = ignoreRules();

  const std::filesystem::path leftPath(leftText.toStdWString());
  const std::filesystem::path rightPath(rightText.toStdWString());
  job->leftRoot = leftPath;
  job->rightRoot = rightPath;
  job->mode = modeToken(options.mode);
  job->excludes = ignoreRuleTexts();

  scanning_ = true;
  cancelRequested_.store(false, std::memory_order_relaxed);
  compareButton_->setEnabled(false);
  refreshButton_->setEnabled(false);
  updateSyncUi();
  updateMarkActions();
  progressBar_->setVisible(true);
  progressBar_->setRange(0, 0);
  setCountsText(QString());
  setStatsText(sc::i18n::t("main.status.scanning"));
  statusBar()->showMessage(sc::i18n::t("main.status.comparing"));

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
  if (closing_) return;
  updateSyncUi();
  updateMarkActions();

  if (!job) {
    setStatsText(sc::i18n::t("main.status.compareFailed"));
    updateCountsText();
    return;
  }
  if (!job->error.empty()) {
    setStatsText(sc::i18n::t("main.status.compareFailed"));
    updateCountsText();
    QMessageBox::warning(this, sc::i18n::t("main.status.compareFailed"), QString::fromStdString(job->error));
    return;
  }
  if (!job->result) {
    setStatsText(sc::i18n::t("main.status.compareFailed"));
    updateCountsText();
    return;
  }

  const sc::fs::Summary summary = job->result->summary();
  const qint64 wallMs = QDateTime::currentMSecsSinceEpoch() - job->startedMs;
  const double elapsedSeconds =
      (summary.elapsedMs > 0.0 ? summary.elapsedMs : static_cast<double>(wallMs)) / 1000.0;
  const std::uint64_t scannedFiles =
      summary.total > 0 ? summary.total : static_cast<std::uint64_t>(job->result->size());

  // Remember the roots of the result actually on screen; sync works on those,
  // never on whatever the edits contain later.
  compareLeftRoot_ = job->leftRoot;
  compareRightRoot_ = job->rightRoot;

  model_->setResult(std::move(job->result));
  leftView_->expandToDepth(0);
  rightView_->expandToDepth(0);
  updateCountsText();
  setStatsText(sc::i18n::t("main.status.scanDone")
                   .arg(grouped(scannedFiles), QString::number(elapsedSeconds, 'f', 2)));

  // Only now is the comparison real: the controller records it with the mode
  // and ignore rules this scan actually used.
  emit sessionStarted(QString::fromStdWString(job->leftRoot.wstring()),
                      QString::fromStdWString(job->rightRoot.wstring()), job->mode,
                      job->excludes);

  // --open <path>: used by the shell integration and by smoke tests.
  if (!pendingDetailPath_.isEmpty()) {
    const QString path = pendingDetailPath_;
    pendingDetailPath_.clear();
    openDetailForPath(path);
  }
}

void MainWindow::updateProgress(std::uint64_t scanned) {
  if (!scanning_) return;
  progressBar_->setVisible(true);
  setStatsText(sc::i18n::t("main.status.scanningCount").arg(grouped(scanned)));
}

void MainWindow::applyDifferenceFilter(bool enabled) {
  model_->setShowOnlyDifferences(enabled);
  if (!model_->hasResult()) return;
  leftView_->expandToDepth(0);
  rightView_->expandToDepth(0);
  updateCountsText();
  updateMarkActions();
}

void MainWindow::updateCountsText() {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) {
    setCountsText(QString());
    return;
  }
  const sc::fs::Summary& summary = result->summary();
  QString text =
      sc::i18n::t("main.counts.all")
          .arg(grouped(summary.total), grouped(summary.same), grouped(summary.different));
  if (summary.newer > 0) text += sc::i18n::t("main.counts.newer").arg(grouped(summary.newer));
  if (summary.older > 0) text += sc::i18n::t("main.counts.older").arg(grouped(summary.older));
  text += sc::i18n::t("main.counts.only")
              .arg(grouped(summary.leftOnly), grouped(summary.rightOnly));
  if (summary.error > 0) text += sc::i18n::t("main.counts.error").arg(grouped(summary.error));
  setCountsText(text);
}

void MainWindow::setStatsText(const QString& text) { statsLabel_->setText(text); }

void MainWindow::setCountsText(const QString& text) { countsLabel_->setText(text); }

// --- marking ---------------------------------------------------------------

QTreeView* MainWindow::activeView() const {
  for (QWidget* widget = QApplication::focusWidget(); widget != nullptr;
       widget = widget->parentWidget()) {
    if (widget == leftView_) return leftView_;
    if (widget == rightView_) return rightView_;
  }
  // Neither pane has the focus (a toolbar button does, for instance): the left
  // pane is the one the sync column is visible in.
  return leftView_;
}

std::vector<std::uint32_t> MainWindow::selectedEntries(QTreeView* view) const {
  std::vector<std::uint32_t> entries;
  if (view == nullptr || view->selectionModel() == nullptr) return entries;
  const QModelIndexList rows = view->selectionModel()->selectedRows(0);
  entries.reserve(static_cast<std::size_t>(rows.size()));
  for (const QModelIndex& row : rows) {
    if (!row.isValid()) continue;
    entries.push_back(static_cast<std::uint32_t>(row.internalId()));
  }
  return entries;
}

bool MainWindow::entrySupportsAction(std::uint32_t entryIndex,
                                     sc::fs::SyncAction action) const {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr || entryIndex >= result->size()) return false;
  const sc::fs::Entry& entry = result->at(entryIndex);
  switch (action) {
    case sc::fs::SyncAction::CopyToRight:
    case sc::fs::SyncAction::DeleteLeft:
      return entry.hasL;
    case sc::fs::SyncAction::CopyToLeft:
    case sc::fs::SyncAction::DeleteRight:
      return entry.hasR;
    case sc::fs::SyncAction::None:
      return false;
  }
  return false;
}

void MainWindow::showMarkMenu(QTreeView* view, const QPoint& position) {
  if (view == nullptr || !model_->hasResult()) return;

  // Right-clicking a row outside the selection makes that row the selection,
  // which matches what every file manager does.
  const QModelIndex index = view->indexAt(position);
  if (index.isValid()) {
    const QModelIndex row = index.siblingAtColumn(0);
    if (!view->selectionModel()->isSelected(row)) {
      view->selectionModel()->setCurrentIndex(
          row, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    }
  }
  view->setFocus(Qt::PopupFocusReason);

  markContextView_ = view;
  updateMarkActions(view);

  QMenu menu(this);
  menu.addAction(copyToRightAction_);
  menu.addAction(copyToLeftAction_);
  menu.addSeparator();
  menu.addAction(deleteLeftAction_);
  menu.addAction(deleteRightAction_);
  menu.addSeparator();
  menu.addAction(clearMarksAction_);
  menu.exec(view->viewport()->mapToGlobal(position));

  markContextView_ = nullptr;
  updateMarkActions();
}

void MainWindow::applyMarkAction(sc::fs::SyncAction action) {
  if (scanning_ || syncing_ || !model_->hasResult()) return;
  QTreeView* view = markContextView_ != nullptr ? markContextView_ : activeView();
  if (view == nullptr) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  for (const std::uint32_t entryIndex : selectedEntries(view)) {
    if (entryIndex >= result->size()) continue;
    if (result->at(entryIndex).kind == sc::fs::EntryKind::Directory) {
      // A directory selection stands for its whole subtree: every file below it
      // inherits the action, the nested directories themselves are not marked.
      markSubtreeFiles(entryIndex, action);
    } else if (entrySupportsAction(entryIndex, action)) {
      model_->setMark(entryIndex, action);
    }
  }
  updateMarkActions();
}

void MainWindow::clearMarksInSelection() {
  if (scanning_ || syncing_ || !model_->hasResult()) return;
  QTreeView* view = markContextView_ != nullptr ? markContextView_ : activeView();
  if (view == nullptr) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  for (const std::uint32_t entryIndex : selectedEntries(view)) {
    if (entryIndex >= result->size()) continue;
    if (result->at(entryIndex).kind == sc::fs::EntryKind::Directory) {
      clearSubtreeMarks(entryIndex);
    } else {
      model_->setMark(entryIndex, sc::fs::SyncAction::None);
    }
  }
  updateMarkActions();
}

bool MainWindow::markSubtreeFiles(std::uint32_t entryIndex, sc::fs::SyncAction action) {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr || entryIndex >= result->size()) return false;

  bool changed = false;
  std::vector<std::uint32_t> stack;
  stack.push_back(entryIndex);
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();
    if (index >= result->size()) continue;
    const sc::fs::Entry& entry = result->at(index);

    if (index != entryIndex && entry.kind != sc::fs::EntryKind::Directory) {
      if (entrySupportsAction(index, action)) {
        model_->setMark(index, action);
        changed = true;
      }
      continue;
    }
    // Directories (including the originally selected one) are traversed but not
    // marked: plan_sync() only accepts file marks.
    const std::size_t children = result->children_count(entry);
    const std::uint32_t* childIndices = result->children_begin(entry);
    for (std::size_t i = 0; i < children; ++i) {
      if (childIndices[i] < result->size()) stack.push_back(childIndices[i]);
    }
  }
  return changed;
}

void MainWindow::clearSubtreeMarks(std::uint32_t entryIndex) {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr || entryIndex >= result->size()) return;

  std::vector<std::uint32_t> stack;
  stack.push_back(entryIndex);
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();
    if (index >= result->size()) continue;
    model_->setMark(index, sc::fs::SyncAction::None);  // no-op when not marked
    const sc::fs::Entry& entry = result->at(index);
    if (entry.kind != sc::fs::EntryKind::Directory) continue;
    const std::size_t children = result->children_count(entry);
    const std::uint32_t* childIndices = result->children_begin(entry);
    for (std::size_t i = 0; i < children; ++i) {
      if (childIndices[i] < result->size()) stack.push_back(childIndices[i]);
    }
  }
}

bool MainWindow::canClearAnySelected(QTreeView* view) const {
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return false;
  std::vector<std::uint32_t> stack;
  for (const std::uint32_t entryIndex : selectedEntries(view)) {
    if (entryIndex >= result->size()) continue;
    stack.push_back(entryIndex);
  }
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();
    if (index >= result->size()) continue;
    if (model_->markOf(index) != sc::fs::SyncAction::None) return true;
    const sc::fs::Entry& entry = result->at(index);
    if (entry.kind != sc::fs::EntryKind::Directory) continue;
    const std::size_t children = result->children_count(entry);
    const std::uint32_t* childIndices = result->children_begin(entry);
    for (std::size_t i = 0; i < children; ++i) {
      if (childIndices[i] < result->size()) stack.push_back(childIndices[i]);
    }
  }
  return false;
}

void MainWindow::updateMarkActions(QTreeView* view) {
  // The shortcut-only actions follow the same readiness rules as the buttons
  // that do the same thing: an action that would do nothing is disabled, so
  // its key is dead rather than surprising.
  const bool idle = !scanning_ && !syncing_;
  if (refreshAction_ != nullptr) refreshAction_->setEnabled(idle);
  if (swapAction_ != nullptr) swapAction_->setEnabled(idle);
  const bool ready = idle && model_->hasResult();
  if (nextDifferenceAction_ != nullptr) nextDifferenceAction_->setEnabled(ready);

  QAction* const actions[] = {copyToRightAction_, copyToLeftAction_, deleteLeftAction_,
                              deleteRightAction_, clearMarksAction_};
  if (!ready) {
    for (QAction* action : actions) {
      if (action != nullptr) action->setEnabled(false);
    }
    return;
  }

  QTreeView* target = view != nullptr ? view : activeView();
  const std::vector<std::uint32_t> entries = selectedEntries(target);
  const auto supportsAll = [this, &entries](sc::fs::SyncAction action) {
    if (entries.empty()) return false;
    for (const std::uint32_t entryIndex : entries) {
      if (!entrySupportsAction(entryIndex, action)) return false;
    }
    return true;
  };

  copyToRightAction_->setEnabled(supportsAll(sc::fs::SyncAction::CopyToRight));
  copyToLeftAction_->setEnabled(supportsAll(sc::fs::SyncAction::CopyToLeft));
  deleteLeftAction_->setEnabled(supportsAll(sc::fs::SyncAction::DeleteLeft));
  deleteRightAction_->setEnabled(supportsAll(sc::fs::SyncAction::DeleteRight));
  clearMarksAction_->setEnabled(!entries.empty() && canClearAnySelected(target));
}

void MainWindow::updateSyncUi() {
  const std::size_t count = model_ != nullptr ? model_->markedCount() : 0;
  if (syncCountLabel_ != nullptr) {
    syncCountLabel_->setText(sc::i18n::t("main.sync.pending").arg(grouped(count)));
  }
  if (syncButton_ != nullptr) {
    syncButton_->setEnabled(count > 0 && !scanning_ && !syncing_);
  }
}

// --- sync ------------------------------------------------------------------

void MainWindow::openSyncPreview() {
  if (scanning_ || syncing_ || !model_->hasResult()) return;
  const sc::fs::ScanResult* result = model_->result();
  if (result == nullptr) return;

  const sc::fs::SyncPlan plan = sc::fs::plan_sync(*result, model_->marks());
  if (plan.ops.empty() && plan.issues.empty()) {
    QMessageBox::information(this, sc::i18n::t("main.sync.dialogTitle"),
                             sc::i18n::t("main.sync.nothingMarked"));
    return;
  }
  if (!confirmSyncPlan(this, plan)) return;
  runSync(plan.ops);
}

void MainWindow::runSync(std::vector<sc::fs::SyncOp> ops) {
  if (syncing_ || scanning_ || ops.empty()) return;
  if (compareLeftRoot_.empty() || compareRightRoot_.empty()) {
    QMessageBox::warning(this, sc::i18n::t("main.sync.dialogTitle"),
                         sc::i18n::t("main.sync.notCompared"));
    return;
  }

  auto job = std::make_shared<SyncJob>();
  job->ops = std::move(ops);
  job->leftRoot = compareLeftRoot_;
  job->rightRoot = compareRightRoot_;

  syncCancelRequested_.store(false, std::memory_order_relaxed);
  syncing_ = true;
  toolbar_->setEnabled(false);
  updateSyncUi();
  updateMarkActions();
  progressBar_->setVisible(true);
  progressBar_->setRange(0, 0);
  cancelSyncButton_->setVisible(true);
  cancelSyncButton_->setEnabled(true);
  setStatsText(sc::i18n::t("main.status.syncing").arg(grouped(job->ops.size())));
  statusBar()->showMessage(
      sc::i18n::t("main.status.syncingItems").arg(grouped(job->ops.size())));

  try {
    syncWorker_ = std::thread([this, job]() {
      SyncProgressSinkImpl sink(this);
      sc::fs::SyncOptions options;
      options.useRecycleBin = true;
      options.preserveTimestamps = true;
      try {
        job->report = sc::fs::execute_sync(job->leftRoot, job->rightRoot, job->ops, options, sink);
      } catch (const std::exception& error) {
        job->error = error.what() != nullptr ? error.what() : "unknown error";
      } catch (...) {
        job->error = "unknown error";
      }
      QMetaObject::invokeMethod(
          this, [this, job]() { finishSync(job); }, Qt::QueuedConnection);
    });
  } catch (const std::exception& error) {
    syncing_ = false;
    toolbar_->setEnabled(true);
    progressBar_->setVisible(false);
    progressBar_->setRange(0, 0);
    cancelSyncButton_->setVisible(false);
    statusBar()->clearMessage();
    updateSyncUi();
    updateMarkActions();
    QMessageBox::warning(this, sc::i18n::t("main.status.syncFailed"),
                         sc::i18n::t("main.sync.threadFailed")
                             .arg(QString::fromUtf8(error.what())));
  }
}

void MainWindow::updateSyncProgress(std::uint32_t done, std::uint32_t total) {
  if (!syncing_) return;
  setStatsText(sc::i18n::t("main.status.syncingProgress").arg(grouped(done), grouped(total)));
}

void MainWindow::cancelSync() {
  if (!syncing_) return;
  syncCancelRequested_.store(true, std::memory_order_relaxed);
  cancelSyncButton_->setEnabled(false);
  statusBar()->showMessage(sc::i18n::t("main.status.cancelling"));
}

void MainWindow::finishSync(const std::shared_ptr<SyncJob>& job) {
  if (syncWorker_.joinable()) syncWorker_.join();
  syncing_ = false;
  syncCancelRequested_.store(false, std::memory_order_relaxed);
  progressBar_->setVisible(false);
  progressBar_->setRange(0, 0);
  cancelSyncButton_->setVisible(false);
  cancelSyncButton_->setEnabled(true);
  statusBar()->clearMessage();
  if (closing_) return;

  toolbar_->setEnabled(true);
  updateSyncUi();
  updateMarkActions();

  if (!job) {
    setStatsText(sc::i18n::t("main.status.syncFailed"));
    return;
  }
  if (!job->error.empty()) {
    setStatsText(sc::i18n::t("main.status.syncFailed"));
    QMessageBox::warning(this, sc::i18n::t("main.status.syncFailed"), QString::fromStdString(job->error));
    startCompare();
    return;
  }

  showSyncResultDialog(this, job->report);
  model_->clearMarks();
  // The tree still shows the pre-sync state; compare again so the result
  // reflects what just happened on disk.
  startCompare();
}

// --- window ----------------------------------------------------------------

void MainWindow::closeEvent(QCloseEvent* event) {
  closing_ = true;
  cancelRequested_.store(true, std::memory_order_relaxed);
  syncCancelRequested_.store(true, std::memory_order_relaxed);
  if (worker_.joinable()) worker_.join();
  if (syncWorker_.joinable()) syncWorker_.join();
  QMainWindow::closeEvent(event);
}
