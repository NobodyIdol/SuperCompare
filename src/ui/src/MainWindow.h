#pragma once

#include <QMainWindow>
#include <QPoint>
#include <QString>
#include <QStringList>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "supercompare/fs/sync.hpp"
#include "supercompare/fs/types.hpp"
#include "SessionStore.h"

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QEvent;
class QLabel;
class QLineEdit;
class QMenu;
class QModelIndex;
class QProgressBar;
class QPushButton;
class QSplitter;
class QTabWidget;
class QTreeView;
class QWidget;

class FolderCompareModel;

namespace sc::ui {
class HistoryPanel;
}

/// Main window: two side-by-side tree views backed by one shared model.
///
/// A comparison runs on a std::thread; the worker never touches widgets. It
/// hands the move-only `ScanResult` back through a queued invocation, and the
/// window takes ownership of it. Sync works the same way: the plan is built on
/// the GUI thread, the execution runs on its own thread and progress is posted
/// back in batches.
class MainWindow final : public QMainWindow {
  Q_OBJECT

 public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  /// Fills both path edits and starts a comparison immediately.
  /// Used by the `--left/--right` command line options.
  void startComparison(const QString& left, const QString& right);

  /// Opens the detail window for a path once the next scan finishes.
  void setPendingDetailPath(const QString& relativePath) { pendingDetailPath_ = relativePath; }

  /// Restores the comparison type and ignore rules of a remembered session.
  /// Must be called before startComparison() so they apply to the first scan.
  void setSession(const QString& mode, const QStringList& excludes);

  /// Replaces the comparisons shown in the 历史对比 side panel. AppController
  /// pushes the SessionStore entries here, before show and after each session.
  void setRecentComparisons(const QVector<sc::ui::RecentEntry>& entries);

  void openDetailForPath(const QString& relativePath);

 signals:
  /// Emitted after a scan succeeded, with the mode and ignore rules that were
  /// actually used, so the controller can remember the comparison.
  void sessionStarted(const QString& left, const QString& right, const QString& mode,
                      const QStringList& excludes);

  /// `文件 > 新建对比` (Ctrl+N): the controller runs the new-comparison flow.
  void newComparisonRequested();
  /// `文件 > 开始页面`: the controller re-shows the start page.
  void showStartPageRequested();
  /// A 历史对比 row was clicked: the controller opens it in another window.
  void historyComparisonRequested(const sc::ui::RecentEntry& entry);

 protected:
  void closeEvent(QCloseEvent* event) override;
  /// QEvent::LanguageChange arrives here after sc::ui::applyLanguage() broadcast
  /// the switch; a menu cannot be queried for its texts, so the window rebuilds
  /// its own.
  void changeEvent(QEvent* event) override;
  /// Gives Del, Space and the unmodified arrow keys back to the path/ignore
  /// editors: accepting ShortcutOverride suppresses the window-level shortcuts
  /// so the line edit keeps its normal editing behaviour. Alt+Left / Alt+Right
  /// are deliberately not accepted, so the mark shortcuts still fire while a
  /// path field has the focus.
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  struct ScanJob;
  struct SyncJob;
  struct ProgressSinkImpl;
  struct SyncProgressSinkImpl;

  void buildUi();
  void buildMenu();
  void connectSignals();
  void createShortcutActions();
  void createMarkActions();

  void browseInto(QLineEdit* edit, const QString& title);
  void swapPaths();
  void startCompare();
  void finishScan(const std::shared_ptr<ScanJob>& job);
  void updateProgress(std::uint64_t scanned);
  void applyDifferenceFilter(bool enabled);
  void updateCountsText();

  /// Shows or hides the 历史对比 pane on the right of the comparison.
  void setHistoryPanelVisible(bool visible);

  // --- theme ---------------------------------------------------------------
  /// 主题 › 主题切换: flips between the dark and the yellow day theme.
  void toggleTheme();
  /// 主题 › 跟随系统: follows the OS colour scheme while checked.
  void setFollowSystemTheme(bool enabled);
  void updateThemeActions();
  /// Re-applies colours that widgets cached at construction time.
  void handleThemeChanged();

  // --- language ------------------------------------------------------------
  /// Re-applies every static text from the active language pack. Dynamic texts
  /// (counts, progress, statistics) are refreshed by the functions that own
  /// them, which this calls too.
  void retranslate();

  /// Navigation and help that the shortcut system needs.
  void selectNextDifference();
  void toggleMarkInSelection();
  void focusIgnoreRules();
  void clearStatusText();
  void showShortcuts();
  void showAbout();

  /// Opens the non-modal text detail window for one row of either tree.
  void openDetailWindow(const QModelIndex& index);
  /// Adds (or focuses) the 页签 that compares one file pair. The 文件夹对比 page
  /// stays at the first position and is never closable.
  void openDetailTab(const QString& leftFile, const QString& rightFile,
                     const QString& relativePath);
  /// Closes tab `index` unless it is the 文件夹对比 page.
  void closeDetailTab(int index);
  /// Tab index of an open detail page for the same pair, or -1.
  int findDetailTab(const QString& leftFile, const QString& rightFile) const;
  /// Ctrl+W: closes the active detail tab, or the window when the folder page
  /// is active.
  void closeActivePageOrWindow();
  void activateNextTab();
  void activatePreviousTab();

  // --- marking -------------------------------------------------------------

  QTreeView* activeView() const;
  std::vector<std::uint32_t> selectedEntries(QTreeView* view) const;
  bool entrySupportsAction(std::uint32_t entryIndex, sc::fs::SyncAction action) const;
  void showMarkMenu(QTreeView* view, const QPoint& position);
  void applyMarkAction(sc::fs::SyncAction action);
  void clearMarksInSelection();
  void updateMarkActions(QTreeView* view = nullptr);
  bool markSubtreeFiles(std::uint32_t entryIndex, sc::fs::SyncAction action);
  void clearSubtreeMarks(std::uint32_t entryIndex);
  bool canClearAnySelected(QTreeView* view) const;

  // --- sync ----------------------------------------------------------------

  void updateSyncUi();
  std::vector<std::string> ignoreRules() const;
  QStringList ignoreRuleTexts() const;
  void openSyncPreview();
  void runSync(std::vector<sc::fs::SyncOp> ops);
  void finishSync(const std::shared_ptr<SyncJob>& job);
  void updateSyncProgress(std::uint32_t done, std::uint32_t total);
  void cancelSync();

  sc::fs::CompareMode currentMode() const;
  void setStatsText(const QString& text);
  void setCountsText(const QString& text);

  QWidget* toolbar_ = nullptr;
  QLineEdit* leftPathEdit_ = nullptr;
  QLineEdit* rightPathEdit_ = nullptr;
  QPushButton* browseLeftButton_ = nullptr;
  QPushButton* browseRightButton_ = nullptr;
  QPushButton* swapButton_ = nullptr;
  QPushButton* compareButton_ = nullptr;
  QPushButton* refreshButton_ = nullptr;
  QComboBox* modeCombo_ = nullptr;
  QCheckBox* differencesOnlyCheck_ = nullptr;
  QLineEdit* ignoreEdit_ = nullptr;
  QLabel* syncCountLabel_ = nullptr;
  QPushButton* syncButton_ = nullptr;
  QPushButton* cancelSyncButton_ = nullptr;
  QTreeView* leftView_ = nullptr;
  QTreeView* rightView_ = nullptr;
  QSplitter* splitter_ = nullptr;
  /// Holds the comparison splitter and the optional history pane, so the pane
  /// can appear on the right without restructuring the central widget.
  QSplitter* bodySplitter_ = nullptr;
  /// Tab host: page 0 is the folder comparison, detail comparisons follow.
  QTabWidget* tabs_ = nullptr;
  QWidget* folderPage_ = nullptr;
  sc::ui::HistoryPanel* historyPanel_ = nullptr;
  QAction* historyAction_ = nullptr;
  int historyPanelWidth_ = 320;
  FolderCompareModel* model_ = nullptr;
  QLabel* countsLabel_ = nullptr;
  QLabel* statsLabel_ = nullptr;
  QProgressBar* progressBar_ = nullptr;

  /// Static labels and menu entries that retranslate() rewrites; the actions
  /// whose text comes from the shared shortcut table are refreshed through
  /// updateMarkActions() instead.
  QLabel* leftLabel_ = nullptr;
  QLabel* rightLabel_ = nullptr;
  QLabel* ignoreLabel_ = nullptr;
  QMenu* fileMenu_ = nullptr;
  QMenu* themeMenu_ = nullptr;
  QMenu* helpMenu_ = nullptr;
  QMenu* languageMenu_ = nullptr;
  QAction* newComparisonAction_ = nullptr;
  QAction* startPageAction_ = nullptr;
  QAction* shortcutsAction_ = nullptr;
  QAction* updateAction_ = nullptr;
  QAction* aboutAction_ = nullptr;

  QAction* copyToRightAction_ = nullptr;
  QAction* copyToLeftAction_ = nullptr;
  QAction* deleteLeftAction_ = nullptr;
  QAction* deleteRightAction_ = nullptr;
  QAction* clearMarksAction_ = nullptr;
  /// Shortcut-only actions (no menu page of their own) built from the shared
  /// table in ShortcutsDialog.h: refresh, swap, next difference, ignore-rule
  /// focus, close and Esc. The 帮助 menu keeps its own actions local to
  /// buildMenu().
  QAction* refreshAction_ = nullptr;
  QAction* swapAction_ = nullptr;
  QAction* nextDifferenceAction_ = nullptr;
  QAction* focusIgnoreAction_ = nullptr;
  QAction* closeWindowAction_ = nullptr;
  QAction* nextTabAction_ = nullptr;
  QAction* previousTabAction_ = nullptr;
  QAction* themeToggleAction_ = nullptr;
  QAction* followSystemAction_ = nullptr;
  QAction* clearStatusAction_ = nullptr;
  /// Set while a context menu is open so the mark actions know which pane they
  /// belong to; the menu itself has the focus, not the tree.
  QTreeView* markContextView_ = nullptr;

  /// Roots of the comparison currently shown in the trees. Sync must use these
  /// (not the edits, which can be changed) so plan and execution agree.
  std::filesystem::path compareLeftRoot_;
  std::filesystem::path compareRightRoot_;

  /// Set by --open, consumed once the scan has produced a model.
  QString pendingDetailPath_;

  std::thread worker_;
  std::thread syncWorker_;
  std::atomic<bool> cancelRequested_{false};
  std::atomic<bool> syncCancelRequested_{false};
  bool scanning_ = false;
  bool syncing_ = false;
  bool closing_ = false;
  bool syncingScroll_ = false;
  bool syncingExpansion_ = false;
};
