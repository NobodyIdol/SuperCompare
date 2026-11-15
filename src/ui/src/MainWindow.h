#pragma once

#include <QMainWindow>
#include <QString>

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>

#include "supercompare/fs/types.hpp"

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSplitter;
class QTreeView;

class FolderCompareModel;

/// Main window: two side-by-side tree views backed by one shared model.
///
/// A comparison runs on a std::thread; the worker never touches widgets. It
/// hands the move-only `ScanResult` back through a queued invocation, and the
/// window takes ownership of it.
class MainWindow final : public QMainWindow {
  Q_OBJECT

 public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  /// Fills both path edits and starts a comparison immediately.
  /// Used by the `--left/--right` command line options.
  void startComparison(const QString& left, const QString& right);

 protected:
  void closeEvent(QCloseEvent* event) override;

 private:
  struct ScanJob;
  struct ProgressSinkImpl;

  void buildUi();
  void connectSignals();

  void browseInto(QLineEdit* edit, const QString& title);
  void swapPaths();
  void startCompare();
  void finishScan(const std::shared_ptr<ScanJob>& job);
  void updateProgress(std::uint64_t scanned);
  void applyDifferenceFilter(bool enabled);
  void updateCountsText();

  sc::fs::CompareMode currentMode() const;
  void setStatsText(const QString& text);
  void setCountsText(const QString& text);

  QLineEdit* leftPathEdit_ = nullptr;
  QLineEdit* rightPathEdit_ = nullptr;
  QPushButton* browseLeftButton_ = nullptr;
  QPushButton* browseRightButton_ = nullptr;
  QPushButton* swapButton_ = nullptr;
  QPushButton* compareButton_ = nullptr;
  QPushButton* refreshButton_ = nullptr;
  QComboBox* modeCombo_ = nullptr;
  QCheckBox* differencesOnlyCheck_ = nullptr;
  QTreeView* leftView_ = nullptr;
  QTreeView* rightView_ = nullptr;
  QSplitter* splitter_ = nullptr;
  FolderCompareModel* model_ = nullptr;
  QLabel* countsLabel_ = nullptr;
  QLabel* statsLabel_ = nullptr;
  QProgressBar* progressBar_ = nullptr;

  std::thread worker_;
  std::atomic<bool> cancelRequested_{false};
  bool scanning_ = false;
  bool syncingScroll_ = false;
  bool syncingExpansion_ = false;
};
