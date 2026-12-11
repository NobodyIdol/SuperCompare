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

namespace sc::table {
struct Sheet;
struct TableDiff;
struct Workbook;
}  // namespace sc::table

class QAbstractScrollArea;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSplitter;
class QStackedWidget;

class DiffTextView;
class TableView;

/// Non-modal detail window showing one file pair as a side-by-side diff.
///
/// The two files are loaded on a worker thread (a 100 MB log must not freeze
/// the GUI while it is decoded), the diff is computed there as well, and the
/// result is handed back through a queued invocation. The window owns both
/// documents and the diff: the views only hold raw pointers.
///
/// Two representations exist:
///  * a text diff, for every file that decodes as text;
///  * a table diff, for CSV/TSV/TXT/XLSX files.
/// The table is the default when it is available; the toolbar switches between
/// them. The loaded workbooks are kept, so changing the key column re-runs
/// `diff_tables()` without touching the disk again.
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

  /// Re-applies the toolbar texts, the key-column combo and the summaries in the
  /// current language. Called from changeEvent() on QEvent::LanguageChange.
  void retranslate();

 protected:
  void changeEvent(QEvent* event) override;

 private:
  enum class ViewMode { Text, Table };

  struct LoadResult;

  void buildUi();
  void connectSignals();
  void startLoading();
  void finishLoading(const std::shared_ptr<LoadResult>& result);

  void showStatusMessage(const QString& text, bool error);
  void updateBanner();
  void updateDifferenceLabel();
  void updateNavigationButtons();
  void updateModeButtons();

  /// Switches the visible representation. Ignored when that representation is
  /// not available.
  void setViewMode(ViewMode mode);
  /// Rebuilds `differenceRows_` from the diff of the active representation.
  void rebuildDifferenceRows();

  /// Recomputes the table diff for `keyColumn` from the already loaded sheets.
  void applyTableDiff(int keyColumn);
  void populateKeyColumnCombo();
  void updateTableSummary();

  /// Steps to the next (delta = 1) or previous (delta = -1) difference, wrapping
  /// at both ends.
  void goToDifference(int delta);
  void jumpToDifference(int index);
  int indexOfDifferenceRow(int row) const;
  void handleCurrentRowChanged(DiffTextView* source, int row);
  void handleTableCurrentRowChanged(TableView* source, int row);
  void syncScrollAreas(const QAbstractScrollArea* from, QAbstractScrollArea* to);

  QString leftPath_;
  QString rightPath_;
  QString displayName_;

  std::unique_ptr<sc::text::TextDocument> leftDocument_;
  std::unique_ptr<sc::text::TextDocument> rightDocument_;
  std::unique_ptr<sc::text::TextDiff> diff_;

  /// The whole workbook is kept so that a key-column change can re-diff the
  /// sheets in memory; the views point at its first sheet, which is stable.
  std::unique_ptr<sc::table::Workbook> leftWorkbook_;
  std::unique_ptr<sc::table::Workbook> rightWorkbook_;
  std::unique_ptr<sc::table::TableDiff> tableDiff_;
  const sc::table::Sheet* leftSheet_ = nullptr;
  const sc::table::Sheet* rightSheet_ = nullptr;

  /// Row indices in the active diff whose kind is not `Same`, ascending.
  std::vector<int> differenceRows_;
  int currentDifference_ = -1;

  ViewMode viewMode_ = ViewMode::Text;
  bool textAvailable_ = false;
  bool tableAvailable_ = false;
  bool tableEligible_ = false;
  /// Set when the file pair looks like a table but the table representation
  /// could not be produced; shown in the banner while the text view is usable.
  QString tableUnavailableNote_;
  /// Guards the combo box / mode buttons while they are updated in code.
  bool updatingModeButtons_ = false;
  bool updatingKeyCombo_ = false;

  QStackedWidget* stack_ = nullptr;
  QWidget* statusPage_ = nullptr;
  QLabel* statusLabel_ = nullptr;
  QWidget* contentPage_ = nullptr;
  QLabel* bannerLabel_ = nullptr;
  QStackedWidget* viewStack_ = nullptr;
  QWidget* textPage_ = nullptr;
  QWidget* tablePage_ = nullptr;
  QSplitter* splitter_ = nullptr;
  DiffTextView* leftView_ = nullptr;
  DiffTextView* rightView_ = nullptr;
  QSplitter* tableSplitter_ = nullptr;
  TableView* leftTableView_ = nullptr;
  TableView* rightTableView_ = nullptr;
  QLabel* differenceLabel_ = nullptr;
  QPushButton* previousButton_ = nullptr;
  QPushButton* nextButton_ = nullptr;
  QCheckBox* syncScrollCheck_ = nullptr;
  QPushButton* textModeButton_ = nullptr;
  QPushButton* tableModeButton_ = nullptr;
  QButtonGroup* modeGroup_ = nullptr;
  QWidget* tableBar_ = nullptr;
  QComboBox* keyColumnCombo_ = nullptr;
  QLabel* tableSummaryLabel_ = nullptr;
  /// Static labels retranslate() rewrites. The two path labels are ElidedLabel,
  /// a type local to DetailWindow.cpp; they are stored as QLabel and cast back
  /// where the full type is visible.
  QLabel* leftPathLabel_ = nullptr;
  QLabel* rightPathLabel_ = nullptr;
  QLabel* dividerLabel_ = nullptr;
  QPushButton* settingsButton_ = nullptr;
  QLabel* keyLabel_ = nullptr;

  std::thread loadThread_;
  bool closing_ = false;
  bool syncingScroll_ = false;
  bool syncingCurrent_ = false;
};
