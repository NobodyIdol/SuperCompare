#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QEvent;
class QLabel;
class QLineEdit;
class QModelIndex;
class QPushButton;
class QSplitter;
class QToolButton;
class QTreeView;
class QTreeWidget;

namespace sc::ui {

/// What one picker step accepts.
enum class PathKind {
  Any,        ///< A folder or a file: the start page's first step.
  Directory,  ///< Only folders: the second step after a folder was picked.
  File,       ///< Only files: the second step after a file was picked.
};

/// A file-manager dialog that picks a folder or a file, laid out like Windows
/// File Explorer: a history/address toolbar, a command strip, a navigation pane
/// with Quick Access and drives, a details list, and a status bar.
///
/// QFileDialog cannot offer both kinds in one dialog on Windows: a native open
/// dialog is either files-only or folders-only. This one lists the entries of
/// the current folder and lets the user confirm the selected entry, or the open
/// folder itself when the step only accepts folders. That is what lets 新建对比
/// decide the comparison type from the first pick.
class PathPickerDialog final : public QDialog {
  Q_OBJECT

 public:
  /// `title` is the window title and `hint` the dim line at the right of the
  /// command bar. `startPath` may be a folder (shown), a file (its folder is
  /// shown) or a missing path (the home folder is shown).
  PathPickerDialog(const QString& title, const QString& hint, const QString& startPath,
                   PathKind kind, QWidget* parent = nullptr);

  /// The confirmed path. Only meaningful after exec() returned Accepted.
  QString selectedPath() const { return resultPath_; }

  /// Selects `path` when the current listing contains it. The folder step uses
  /// this to start on the folder picked for the left side.
  void selectPath(const QString& path);

 protected:
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  class EntryModel;
  class EntryTreeView;
  class BreadcrumbBar;
  class ElidedLabel;

  void buildUi(const QString& hint);
  QWidget* buildHeader(const QString& hint);
  QWidget* buildNavigationPane();
  QWidget* buildDetailsView();
  QWidget* buildStatusBar();
  void populateNavigationPane();

  /// Shows `directory`. `recordHistory` is false when going back or forward, so
  /// those moves do not append a new entry. Returns false when the path is not
  /// an existing folder.
  bool navigateTo(const QString& directory, bool recordHistory);
  void goBack();
  void goForward();
  void goUp();
  void refresh();
  void createFolder();
  /// Applies a typed address-bar path: folders are opened, files are picked.
  bool commitTypedPath(const QString& text);

  void handleModelReset();
  void updateSelection();
  void updateStatus();
  void updateNavigationSelection();
  void updateHistoryButtons();
  void applySearchFilter(const QString& text);
  void activateIndex(const QModelIndex& index);
  int indexOf(const QString& path) const;
  void selectRow(int row);
  void setErrorText(const QString& text);
  void clearErrorText();

  /// Confirms `confirmedPath_`, which is what the OK button enables.
  void accept() override;

  PathKind kind_;
  EntryModel* model_ = nullptr;
  EntryTreeView* tree_ = nullptr;
  QTreeWidget* navTree_ = nullptr;
  BreadcrumbBar* breadcrumb_ = nullptr;
  QSplitter* splitter_ = nullptr;
  QToolButton* backButton_ = nullptr;
  QToolButton* forwardButton_ = nullptr;
  QToolButton* upButton_ = nullptr;
  QLineEdit* searchEdit_ = nullptr;
  QLabel* countLabel_ = nullptr;
  ElidedLabel* infoLabel_ = nullptr;
  ElidedLabel* hintLabel_ = nullptr;
  QPushButton* okButton_ = nullptr;

  QStringList history_;
  int historyIndex_ = -1;
  QString currentDirectory_;
  /// The selected row, which may be a folder or a file.
  QString selectionPath_;
  /// The path accept() returns; empty while the step has no valid pick.
  QString confirmedPath_;
  QString resultPath_;
  /// Selection to restore after a model reset (sort, refresh, filter change).
  QString pendingSelection_;
  QString errorText_;
  bool updatingNavigation_ = false;
};

}  // namespace sc::ui
