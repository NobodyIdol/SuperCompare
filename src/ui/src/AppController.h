#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "SessionStore.h"

/// MainWindow predates the sc::ui namespace and lives at global scope.
class MainWindow;

namespace sc::ui {

class StartPage;

/// Owns the window lifetime of the application.
///
/// The rules are the ones from DESIGN_UI.md 2.1: launch shows only the start
/// page; opening a comparison adds a main window while the start page stays as
/// the permanent entry point; closing the last main window brings the start
/// page back; closing the start page quits only when no main window is open.
///
/// It is also the one place that knows about SessionStore: the start page reads
/// entries, and successful scans reported by MainWindow::sessionStarted() are
/// recorded here with the mode and ignore rules that were actually used.
class AppController final : public QObject {
  Q_OBJECT

 public:
  explicit AppController(QObject* parent = nullptr);
  ~AppController() override;

  /// Shows the start page, unless `--left/--right` were passed: then the start
  /// page is skipped entirely and one main window opens straight away.
  void start(const QString& left = QString(), const QString& right = QString(),
             const QString& openPath = QString());

  /// Creates and shows one main window. The session is persisted once its scan
  /// succeeds (MainWindow::sessionStarted). Empty mode/excludes leave the
  /// window defaults in place. Returns the new window.
  MainWindow* openComparison(const QString& left, const QString& right,
                             const QString& mode = QString(),
                             const QStringList& excludes = QStringList(),
                             const QString& openPath = QString());

  SessionStore& store() { return store_; }
  StartPage* startPage() const { return startPage_; }
  int openComparisonCount() const { return static_cast<int>(windows_.size()); }

 private:
  void showStartPage();
  void handleStartPageClosed();
  void handleWindowDestroyed(::MainWindow* window);
  void handleNewComparisonRequested();
  void handleFileComparisonRequested(const QString& left, const QString& right);
  void handleSessionStarted(const QString& left, const QString& right, const QString& mode,
                            const QStringList& excludes);

  SessionStore store_;
  StartPage* startPage_ = nullptr;
  QVector<::MainWindow*> windows_;
  bool shuttingDown_ = false;
};

}  // namespace sc::ui
