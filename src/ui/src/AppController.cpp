#include "AppController.h"

#include <QApplication>
#include <QDateTime>
#include <QString>
#include <QStringList>

#include "MainWindow.h"
#include "StartPage.h"

namespace sc::ui {

AppController::AppController(QObject* parent)
    : QObject(parent), startPage_(new StartPage(store_)) {
  connect(startPage_, &StartPage::newComparisonRequested, this,
          [this](const QString& left, const QString& right) { openComparison(left, right); });
  connect(startPage_, &StartPage::openRequested, this, [this](const RecentEntry& entry) {
    openComparison(entry.left, entry.right, entry.mode, entry.excludes);
  });
  connect(startPage_, &StartPage::closed, this, &AppController::handleStartPageClosed);
}

AppController::~AppController() {
  // Tears the comparison windows down before the start page so their worker
  // threads are joined while the application object still exists.
  shuttingDown_ = true;
  const QVector<MainWindow*> windows = windows_;
  windows_.clear();
  for (MainWindow* window : windows) delete window;
  delete startPage_;
  startPage_ = nullptr;
}

void AppController::start(const QString& left, const QString& right, const QString& openPath) {
  if (!left.isEmpty() && !right.isEmpty()) {
    // Scripted launch: skip the start page entirely, as before the start page
    // existed. The comparison is still recorded once its scan succeeds.
    openComparison(left, right, QString(), QStringList(), openPath);
    return;
  }
  showStartPage();
}

MainWindow* AppController::openComparison(const QString& left, const QString& right,
                                          const QString& mode, const QStringList& excludes,
                                          const QString& openPath) {
  if (left.isEmpty() || right.isEmpty()) return nullptr;

  auto* window = new MainWindow;
  // The controller tracks open comparisons by destruction, so a closed window
  // must be destroyed instead of merely hidden.
  window->setAttribute(Qt::WA_DeleteOnClose, true);
  window->setWindowTitle(QStringLiteral("SuperCompare 0.5"));
  window->resize(1280, 800);
  windows_.append(window);

  connect(window, &MainWindow::sessionStarted, this, &AppController::handleSessionStarted);
  connect(window, &MainWindow::newComparisonRequested, this,
          &AppController::handleNewComparisonRequested);
  connect(window, &MainWindow::showStartPageRequested, this, &AppController::showStartPage);
  connect(window, &QObject::destroyed, this, [this, window]() { handleWindowDestroyed(window); });

  // Restore the remembered mode/rules before the first scan; a new comparison
  // keeps the window defaults.
  if (!mode.isEmpty() || !excludes.isEmpty()) window->setSession(mode, excludes);
  if (!openPath.isEmpty()) window->setPendingDetailPath(openPath);
  window->startComparison(left, right);
  window->show();
  return window;
}

void AppController::showStartPage() {
  if (startPage_ == nullptr) return;
  if (startPage_->isMinimized()) {
    startPage_->showNormal();
  } else {
    startPage_->show();
  }
  startPage_->raise();
  startPage_->activateWindow();
}

void AppController::handleStartPageClosed() {
  // With no comparison window left the start page was the last entry point;
  // otherwise closing it only closes the page itself.
  if (windows_.isEmpty()) QApplication::quit();
}

void AppController::handleWindowDestroyed(MainWindow* window) {
  windows_.removeAll(window);
  if (shuttingDown_ || !windows_.isEmpty()) return;
  // The start page is the permanent entry point: it may have been hidden or
  // closed while comparisons were open.
  showStartPage();
}

void AppController::handleNewComparisonRequested() {
  // Ctrl+N in a comparison window runs the same flow as the start page's
  // 新建对比 button, so both paths behave identically.
  showStartPage();
  if (startPage_ != nullptr) startPage_->beginNewComparison();
}

void AppController::handleSessionStarted(const QString& left, const QString& right,
                                         const QString& mode, const QStringList& excludes) {
  RecentEntry entry;
  entry.left = left;
  entry.right = right;
  entry.mode = mode;
  entry.excludes = excludes;
  entry.lastUsedMs = QDateTime::currentMSecsSinceEpoch();
  store_.record(entry);
  // The start page stays visible while comparisons open; keep it current.
  if (startPage_ != nullptr && startPage_->isVisible()) startPage_->reload();
}

}  // namespace sc::ui
