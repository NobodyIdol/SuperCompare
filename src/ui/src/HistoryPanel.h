#pragma once

#include <QVector>
#include <QWidget>

#include "SessionStore.h"

class QLabel;
class QListWidget;
class QShowEvent;
class QStackedWidget;

namespace sc::ui {

/// The 历史对比 side panel of a comparison window.
///
/// It mirrors the start page's recent comparisons but stays inside the window:
/// entries are grouped by day (今天 / 昨天 / 本周 / 更早) like a timeline, and one
/// click opens that comparison in another window. The panel owns no session
/// state; AppController pushes the store's entries through MainWindow.
class HistoryPanel final : public QWidget {
  Q_OBJECT

 public:
  explicit HistoryPanel(QWidget* parent = nullptr);

  /// Replaces the remembered comparisons. Safe to call while hidden.
  void setEntries(const QVector<RecentEntry>& entries);

 signals:
  /// A row for an existing path pair was clicked.
  void entryActivated(const RecentEntry& entry);
  /// The panel's close button was clicked.
  void closeRequested();

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  class ItemDelegate;

  void rebuild();

  QVector<RecentEntry> entries_;
  /// entries_ sorted newest-first; a row's role is an index into this vector.
  QVector<RecentEntry> sorted_;
  QLabel* countLabel_ = nullptr;
  QListWidget* list_ = nullptr;
  QStackedWidget* stack_ = nullptr;
  QWidget* emptyPage_ = nullptr;
};

}  // namespace sc::ui
