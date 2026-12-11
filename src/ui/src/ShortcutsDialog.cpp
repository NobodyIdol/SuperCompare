#include "ShortcutsDialog.h"

#include <QColor>
#include <QDialog>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "supercompare/i18n/language_manager.hpp"
#include "theme.h"


namespace sc::shortcuts {
namespace {

/// Arrow keys are spelled with glyphs because QKeySequence::toString() gives
/// the word ("Alt+Right") while every hint in the UI uses the arrow.
QString arrowGlyphText(Id id) {
  switch (id) {
    case Id::CopyToRight:
      return QStringLiteral("Alt+\u2192");  // Alt+→
    case Id::CopyToLeft:
      return QStringLiteral("Alt+\u2190");  // Alt+←
    case Id::NextDifference:
      return QStringLiteral("Alt+\u2193");  // Alt+↓
    default:
      return QString();
  }
}

}  // namespace

QKeySequence key(Id id) {
  switch (id) {
    case Id::NewComparison:
      return QKeySequence(Qt::CTRL | Qt::Key_N);
    case Id::History:
      return QKeySequence(Qt::CTRL | Qt::Key_H);
    case Id::CloseWindow:
      return QKeySequence(Qt::CTRL | Qt::Key_W);
    case Id::NextTab:
      return QKeySequence(Qt::CTRL | Qt::Key_Tab);
    case Id::PreviousTab:
      return QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab);
    case Id::Refresh:
      return QKeySequence(Qt::Key_F5);
    case Id::SwapPaths:
      return QKeySequence(Qt::Key_F6);
    case Id::NextDifference:
      return QKeySequence(Qt::ALT | Qt::Key_Down);
    case Id::FocusIgnoreRules:
      return QKeySequence(Qt::CTRL | Qt::Key_F);
    case Id::ClearStatus:
      return QKeySequence(Qt::Key_Escape);
    case Id::CopyToRight:
      return QKeySequence(Qt::ALT | Qt::Key_Right);
    case Id::CopyToLeft:
      return QKeySequence(Qt::ALT | Qt::Key_Left);
    case Id::ToggleMark:
      return QKeySequence(Qt::Key_Space);
    case Id::ClearMarks:
      return QKeySequence(Qt::Key_Delete);
    case Id::ShowShortcuts:
      return QKeySequence(Qt::Key_F1);
    case Id::DetailNext:
      return QKeySequence(Qt::Key_F7);
    case Id::DetailPrevious:
      return QKeySequence(Qt::SHIFT | Qt::Key_F7);
  }
  return QKeySequence();
}

QString keysText(Id id) {
  const QString glyph = arrowGlyphText(id);
  if (!glyph.isEmpty()) return glyph;
  return key(id).toString(QKeySequence::NativeText);
}

QString actionText(Id id) {
  for (const Row& row : rows()) {
    if (row.id == id) return sc::i18n::t(row.key);
  }
  return QString();
}

const QVector<Row>& rows() {
  static const QVector<Row> table = {
      {Id::NewComparison, Group::File, "shortcuts.action.new"},
      {Id::History, Group::File, "shortcuts.action.history"},
      {Id::CloseWindow, Group::File, "shortcuts.action.close"},
      {Id::NextTab, Group::File, "shortcuts.action.nextTab"},
      {Id::PreviousTab, Group::File, "shortcuts.action.previousTab"},

      {Id::Refresh, Group::Compare, "shortcuts.action.refresh"},
      {Id::SwapPaths, Group::Compare, "shortcuts.action.swap"},
      {Id::NextDifference, Group::Compare, "shortcuts.action.nextDifference"},
      {Id::FocusIgnoreRules, Group::Compare, "shortcuts.action.focusIgnore"},
      {Id::ClearStatus, Group::Compare, "shortcuts.action.clearStatus"},

      {Id::CopyToRight, Group::Sync, "shortcuts.action.copyRight"},
      {Id::CopyToLeft, Group::Sync, "shortcuts.action.copyLeft"},
      {Id::ToggleMark, Group::Sync, "shortcuts.action.toggleMark"},
      {Id::ClearMarks, Group::Sync, "shortcuts.action.clearMarks"},

      {Id::DetailNext, Group::Detail, "shortcuts.action.detailNext"},
      {Id::DetailPrevious, Group::Detail, "shortcuts.action.detailPrevious"},
  };
  return table;
}

QVector<QPair<Group, QString>> groups() {
  return {
      {Group::File, sc::i18n::t("shortcuts.group.file")},
      {Group::Compare, sc::i18n::t("shortcuts.group.compare")},
      {Group::Sync, sc::i18n::t("shortcuts.group.sync")},
      {Group::Detail, sc::i18n::t("shortcuts.group.detail")},
  };
}

}  // namespace sc::shortcuts

ShortcutsDialog::ShortcutsDialog(QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("shortcutsDialog"));
  setWindowTitle(sc::i18n::t("shortcuts.title"));
  setMinimumSize(560, 620);
  resize(660, 720);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(18, 16, 18, 14);
  layout->setSpacing(10);

  auto* table = new QTableWidget(this);
  table->setObjectName(QStringLiteral("shortcutsTable"));
  table->setColumnCount(2);
  table->setHorizontalHeaderLabels(
      {sc::i18n::t("shortcuts.column.key"), sc::i18n::t("shortcuts.column.action")});
  table->verticalHeader()->setVisible(false);
  table->setShowGrid(false);
  table->setWordWrap(false);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionMode(QAbstractItemView::NoSelection);
  table->setFocusPolicy(Qt::NoFocus);
  table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  table->horizontalHeader()->setHighlightSections(false);
  // Same surface as the trees and the recent list: one table, one frame.
  table->setStyleSheet(
      QStringLiteral("QTableWidget { background: %1; border: 1px solid %2;"
                     " border-radius: 6px; }")
          .arg(sc::ui::tokens::kBackground,
               sc::ui::tokens::kBorder));

  const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  const QColor dim = QColor::fromString(sc::ui::tokens::kTextDim);

  int rowCount = 0;
  for (const auto& group : sc::shortcuts::groups()) {
    // Group heading occupies a full-width merged row.
    table->insertRow(rowCount);
    auto* heading = new QTableWidgetItem(group.second);
    QFont headingFont = table->font();
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    heading->setForeground(dim);
    heading->setFlags(Qt::ItemIsEnabled);
    table->setItem(rowCount, 0, heading);
    table->setSpan(rowCount, 0, 1, 2);
    table->setRowHeight(rowCount, 30);
    ++rowCount;

    for (const sc::shortcuts::Row& entry : sc::shortcuts::rows()) {
      if (entry.group != group.first) continue;
      table->insertRow(rowCount);
      auto* keys = new QTableWidgetItem(sc::shortcuts::keysText(entry.id));
      QFont keysFont = mono;
      keysFont.setPixelSize(sc::ui::tokens::kMonoFontPx);
      keys->setFont(keysFont);
      keys->setFlags(Qt::ItemIsEnabled);
      auto* action = new QTableWidgetItem(sc::shortcuts::actionText(entry.id));
      action->setFlags(Qt::ItemIsEnabled);
      table->setItem(rowCount, 0, keys);
      table->setItem(rowCount, 1, action);
      ++rowCount;
    }
  }
  layout->addWidget(table, 1);

  // The F1 binding has no row of its own (the table has no help section); it is
  // worth mentioning because this window is otherwise hard to find again.
  auto* hint = new QLabel(
      sc::i18n::t("shortcuts.hint").arg(sc::shortcuts::keysText(
          sc::shortcuts::Id::ShowShortcuts)),
      this);
  hint->setProperty("dim", true);
  layout->addWidget(hint);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 0, 0, 0);
  buttons->addStretch(1);
  auto* closeButton = new QPushButton(sc::i18n::t("common.close"), this);
  closeButton->setObjectName(QStringLiteral("shortcutsCloseButton"));
  closeButton->setProperty("accent", true);
  closeButton->setDefault(true);
  buttons->addWidget(closeButton);
  layout->addLayout(buttons);

  connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
}
