#pragma once

#include <QDialog>
#include <QKeySequence>
#include <QPair>
#include <QString>
#include <QVector>

class QWidget;

/// Every keyboard binding of the application, in one table.
///
/// The table is the single source of truth: MainWindow builds its QActions from
/// `key()` and ShortcutsDialog renders `rows()`, so the list the user reads
/// cannot drift from the keys that are actually bound.
///
/// DetailWindow binds F7 / Shift+F7 itself (it can be opened without a
/// MainWindow), so those two rows are documentation only; the shared binding
/// table is what keeps the rest honest.
namespace sc::shortcuts {

/// One bindable action of the main window (plus the two detail-window rows).
enum class Id {
  NewComparison,
  History,
  CloseWindow,
  NextTab,
  PreviousTab,
  Refresh,
  SwapPaths,
  NextDifference,
  FocusIgnoreRules,
  ClearStatus,
  CopyToRight,
  CopyToLeft,
  ToggleMark,
  ClearMarks,
  ShowShortcuts,
  DetailNext,
  DetailPrevious,
};

/// Table sections, in display order.
enum class Group { File, Compare, Sync, Detail };

/// One row of the shortcuts table. `key` is the language pack key, so the text
/// follows a language switch instead of being frozen at table construction.
struct Row {
  Id id;
  Group group;
  const char* key;
};

/// The shortcut of one action. Empty for actions without a binding.
QKeySequence key(Id id);

/// The display text of one binding, using arrow glyphs where a native key name
/// would read poorly (Alt+→ instead of Alt+Right).
QString keysText(Id id);

/// The user-visible description of one action, in the current language.
QString actionText(Id id);

/// The complete table in display order.
const QVector<Row>& rows();

/// Display order of the groups, with their headings in the current language.
/// Returned by value because the headings are looked up on every call — the
/// shortcuts window is built once per open, not once per session.
QVector<QPair<Group, QString>> groups();

}  // namespace sc::shortcuts

/// Modal help window: every binding, grouped by area and rendered with the
/// application's dark theme.
class ShortcutsDialog final : public QDialog {
  Q_OBJECT

 public:
  explicit ShortcutsDialog(QWidget* parent = nullptr);
};
