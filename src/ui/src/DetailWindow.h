#pragma once

#include <QWidget>
#include <QString>

#include <memory>
#include <thread>
#include <vector>

namespace sc::text {
class TextDocument;
struct TextDiff;
}  // namespace sc::text

class QCheckBox;
class QLabel;
class QPushButton;
class QSplitter;
class QStackedWidget;

class DiffTextView;

/// Non-modal detail window showing one file pair as a side-by-side text diff.
///
/// The two files are loaded on a worker thread (a 100 MB log must not freeze
/// the GUI while it is decoded), the diff is computed there as well, and the
/// result is handed back through a queued invocation. The window owns both
/// documents and the diff: the views only hold raw pointers.
///
/// Failures are shown inline in the content area rather than in a modal dialog,
/// so several detail windows can be open at once without one error box blocking
/// all of them.
class DetailWindow final : public QWidget {
  Q_OBJECT

 public:
  /// `leftPath` / `rightPath` are empty when that side does not exist. The file
  /// is opened for display only; nothing is written back.
  DetailWindow(const QString& leftPath, const QString& rightPath, const QString& displayName,
               QWidget* parent = nullptr);
  ~DetailWindow() override;

 private:
  struct LoadResult;

  void buildUi();
  void connectSignals();
  void startLoading();
  void finishLoading(const std::shared_ptr<LoadResult>& result);

  void showStatusMessage(const QString& text, bool error);
  void updateBanner();
  void updateDifferenceLabel();
  void updateNavigationButtons();

  /// Steps to the next (delta = 1) or previous (delta = -1) difference, wrapping
  /// at both ends.
  void goToDifference(int delta);
  void jumpToDifference(int index);
  int indexOfDifferenceRow(int row) const;
  void handleCurrentRowChanged(DiffTextView* source, int row);
  void syncScroll(DiffTextView* from, DiffTextView* to);

  QString leftPath_;
  QString rightPath_;
  QString displayName_;

  std::unique_ptr<sc::text::TextDocument> leftDocument_;
  std::unique_ptr<sc::text::TextDocument> rightDocument_;
  std::unique_ptr<sc::text::TextDiff> diff_;
  /// Row indices in `diff_->rows` whose kind is not `Same`, ascending.
  std::vector<int> differenceRows_;
  int currentDifference_ = -1;

  QStackedWidget* stack_ = nullptr;
  QWidget* statusPage_ = nullptr;
  QLabel* statusLabel_ = nullptr;
  QWidget* contentPage_ = nullptr;
  QLabel* bannerLabel_ = nullptr;
  QSplitter* splitter_ = nullptr;
  DiffTextView* leftView_ = nullptr;
  DiffTextView* rightView_ = nullptr;
  QLabel* differenceLabel_ = nullptr;
  QPushButton* previousButton_ = nullptr;
  QPushButton* nextButton_ = nullptr;
  QCheckBox* syncScrollCheck_ = nullptr;

  std::thread loadThread_;
  bool closing_ = false;
  bool syncingScroll_ = false;
  bool syncingCurrent_ = false;
};
