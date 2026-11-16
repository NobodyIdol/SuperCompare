#pragma once

#include <QWidget>

#include "SessionStore.h"

class QCloseEvent;
class QLabel;
class QListWidget;
class QPushButton;
class QShowEvent;
class QStackedWidget;

namespace sc::ui {

/// The entry window: 新建对比 plus the list of remembered comparisons.
///
/// The widget never decides the application lifetime: a new or remembered
/// comparison is requested through a signal and the controller opens the main
/// window. Closing this window only emits closed(); the controller decides
/// whether that closes the window or quits the process.
class StartPage final : public QWidget {
  Q_OBJECT

 public:
  explicit StartPage(SessionStore& store, QWidget* parent = nullptr);

  /// Opens the two folder dialogs (left, then right) and requests the pair.
  /// Cancelling either dialog aborts silently.
  void beginNewComparison();

  /// Rebuilds the list from the store. Needed after the store changed outside
  /// this widget and when relative timestamps must be refreshed.
  void reload();

 signals:
  void newComparisonRequested(const QString& left, const QString& right);
  void openRequested(const RecentEntry& entry);
  void closed();

 protected:
  void closeEvent(QCloseEvent* event) override;
  void showEvent(QShowEvent* event) override;

 private:
  void buildUi();
  void rebuildList();
  void updateCountLabel();

  void openItem(int row);
  void removeItem(int row);
  void clearAll();
  void showContextMenu(const QPoint& position);
  void showMissingPathPrompt(int row);

  SessionStore& store_;
  QListWidget* list_ = nullptr;
  QStackedWidget* stack_ = nullptr;
  QWidget* emptyPage_ = nullptr;
  QLabel* countLabel_ = nullptr;
  QPushButton* clearButton_ = nullptr;
};

}  // namespace sc::ui
