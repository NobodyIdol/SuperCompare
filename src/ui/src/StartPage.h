#pragma once

#include <QPoint>
#include <QVector>
#include <QWidget>

#include "SessionStore.h"

class QCloseEvent;
class QDragEnterEvent;
class QDragLeaveEvent;
class QDragMoveEvent;
class QDropEvent;
class QEvent;
class QKeyEvent;
class QLabel;
class QListWidget;
class QMimeData;
class QPushButton;
class QShowEvent;
class QStackedWidget;

namespace sc::ui {

/// The entry window: 新建对比, the recent comparisons, and a drop target for
/// folder/file pairs.
///
/// The widget never decides the application lifetime: a new, remembered or
/// dropped comparison is requested through a signal and the controller opens
/// the window. Closing this window only emits closed(); the controller decides
/// whether that closes the window or quits the process.
class StartPage final : public QWidget {
  Q_OBJECT

 public:
  explicit StartPage(SessionStore& store, QWidget* parent = nullptr);

  /// Opens the unified picker: the first step accepts a folder or a file, and
  /// the second step only accepts the same kind as the left side. Cancelling
  /// either step aborts silently.
  void beginNewComparison();

  /// Rebuilds the list from the store. Needed after the store changed outside
  /// this widget and when relative timestamps must be refreshed.
  void reload();

  /// Re-applies every static text in the current language and rebuilds the list
  /// (the relative times are translated too).
  void retranslate();

 signals:
  /// A folder pair was picked: open a folder comparison.
  void newComparisonRequested(const QString& left, const QString& right);
  /// Two folders were dropped: open a folder comparison.
  void comparisonRequested(const QString& left, const QString& right);
  /// Two files were picked or dropped: open a detail window comparing their
  /// contents.
  void fileComparisonRequested(const QString& left, const QString& right);
  void openRequested(const RecentEntry& entry);
  void closed();

 protected:
  void closeEvent(QCloseEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dragLeaveEvent(QDragLeaveEvent* event) override;
  void dropEvent(QDropEvent* event) override;
  bool eventFilter(QObject* watched, QEvent* event) override;
  void changeEvent(QEvent* event) override;

 private:
  /// One local path of a drop. `areaPosition` is where that item was dropped,
  /// relative to the list area; it decides the left/right side of a pair.
  struct DroppedItem {
    QString path;
    bool directory = false;
    bool valid = false;
    QPoint areaPosition;
  };

  enum class DropOutcome {
    Ignore,           // not a local-file drag, or no URLs at all
    Pending,          // a single item, remembered until a second one arrives
    PairDirectories,  // two folders: folder comparison
    PairFiles,        // two files: detail window
    TooMany,          // three or more items: hint, open nothing
    Mixed,            // one file + one folder: hint, open nothing
    Invalid,          // a path that is neither a file nor a folder
  };

  struct DropPlan {
    DropOutcome outcome = DropOutcome::Ignore;
    DroppedItem first;
    DroppedItem second;
  };

  void buildUi();
  void rebuildList();
  void updateCountLabel();

  void openItem(int row);
  void removeItem(int row);
  void clearAll();
  void showContextMenu(const QPoint& position);
  void showMissingPathPrompt(int row);

  // --- drag and drop -------------------------------------------------------
  void installDropTargets();
  bool previewDrop(const QPoint& areaPosition, const QMimeData* mime);
  void handleDragLeave();
  void handleDrop(const QPoint& areaPosition, const QMimeData* mime);
  QVector<DroppedItem> collectDropItems(const QMimeData* mime,
                                       const QPoint& areaPosition) const;
  DropPlan planDrop(const QVector<DroppedItem>& items) const;
  QPoint dropAreaPosition(const QWidget* source, const QPointF& position) const;

  void showDropOverlay();
  void hideDropOverlay();
  void setPendingItem(const DroppedItem& item);
  void clearPendingItem();
  void setStatusText(const QString& text, bool error);
  void clearStatusText();

  SessionStore& store_;
  /// Last folder the user picked into, so the next 新建对比 opens there even
  /// for file pairs (which SessionStore does not record).
  QString lastPickDir_;
  QListWidget* list_ = nullptr;
  QStackedWidget* stack_ = nullptr;
  QWidget* emptyPage_ = nullptr;
  QLabel* countLabel_ = nullptr;
  QPushButton* clearButton_ = nullptr;
  QLabel* statusLabel_ = nullptr;
  QWidget* dropOverlay_ = nullptr;
  /// Static texts rewritten by retranslate(); the product name itself is a
  /// brand and stays "SuperCompare" in every language.
  QLabel* subtitleLabel_ = nullptr;
  QPushButton* newButton_ = nullptr;
  QLabel* recentTitle_ = nullptr;
  QLabel* emptyTitle_ = nullptr;
  QLabel* emptyHint_ = nullptr;
  bool hasPendingItem_ = false;
  DroppedItem pendingItem_;
  /// True between dragEnter and the matching dragLeave/drop. A drag leave also
  /// fires when the cursor crosses from one child widget to another; the flag
  /// lets the deferred hide be cancelled by the next enter.
  bool dragActive_ = false;
};

}  // namespace sc::ui
