#include "theme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStringList>
#include <QStyleFactory>
#include <QtGlobal>

namespace sc::ui {
namespace {

/// Replaces every `@name@` placeholder in the style sheet with its token value.
QString substituteTokens(QString qss) {
  struct Pair {
    const char* placeholder;
    const char* value;
  };
  const Pair pairs[] = {
      {"@bg@", tokens::kBackground},
      {"@surface@", tokens::kSurface},
      {"@surfaceHover@", tokens::kSurfaceHover},
      {"@surfaceSunken@", tokens::kSurfaceSunken},
      {"@border@", tokens::kBorder},
      {"@borderStrong@", tokens::kBorderStrong},
      {"@text@", tokens::kText},
      {"@textDim@", tokens::kTextDim},
      {"@textDisabled@", tokens::kTextDisabled},
      {"@accent@", tokens::kAccent},
      {"@accentHover@", tokens::kAccentHover},
      {"@accentPressed@", tokens::kAccentPressed},
      {"@selection@", tokens::kSelection},
  };
  for (const auto& pair : pairs) {
    qss.replace(QLatin1String(pair.placeholder), QLatin1String(pair.value));
  }
  return qss;
}

/// Single source of truth for the style sheet, before token substitution.
QString styleSheetTemplate() {
  return QString::fromLatin1(R"QSS(
/* ---- base ------------------------------------------------------------ */
QWidget {
  background: @bg@;
  color: @text@;
}
QMainWindow, QDialog, QMessageBox {
  background: @bg@;
}
QWidget:disabled {
  color: @textDisabled@;
}
QLabel {
  background: transparent;
  color: @text@;
}
QLabel[dim="true"] {
  color: @textDim@;
}
QToolTip {
  background: @surface@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 4px;
  padding: 3px 6px;
}

/* ---- inputs ---------------------------------------------------------- */
QLineEdit {
  background: @surface@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 6px;
  padding: 4px 8px;
  min-height: 18px;
  selection-background-color: @accent@;
  selection-color: #FFFFFF;
}
#toolbarDivider {
  background: @border@;
  margin: 6px 2px;
}

QLineEdit:hover {
  border-color: @borderStrong@;
}
QLineEdit:focus {
  border-color: @accent@;
}
QLineEdit:disabled {
  color: @textDisabled@;
  background: @surfaceSunken@;
}

/* ---- buttons --------------------------------------------------------- */
QPushButton {
  background: @surface@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 6px;
  padding: 5px 14px;
  min-height: 18px;
}
QPushButton:hover {
  background: @surfaceHover@;
  border-color: @borderStrong@;
}
QPushButton:pressed {
  background: @surfaceSunken@;
}
QPushButton:checked {
  background: @selection@;
  border-color: @accent@;
}
QPushButton:disabled {
  color: @textDisabled@;
  background: @surfaceSunken@;
  border-color: @surface@;
}
QPushButton[accent="true"] {
  background: @accent@;
  color: #FFFFFF;
  border: 1px solid @accent@;
  font-weight: 600;
}
QPushButton[accent="true"]:hover {
  background: @accentHover@;
  border-color: @accentHover@;
}
QPushButton[accent="true"]:pressed {
  background: @accentPressed@;
  border-color: @accentPressed@;
}
QPushButton[accent="true"]:disabled {
  background: #2F3A4A;
  border-color: #2F3A4A;
  color: #8A9BB5;
}
QPushButton#swapButton {
  padding: 4px 6px;
  font-size: 16px;
}

/* ---- combo box ------------------------------------------------------- */
QComboBox {
  background: @surface@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 6px;
  padding: 4px 8px;
  min-height: 18px;
}
QComboBox:hover {
  border-color: @borderStrong@;
}
QComboBox:focus {
  border-color: @accent@;
}
QComboBox:disabled {
  color: @textDisabled@;
  background: @surfaceSunken@;
}
QComboBox QAbstractItemView {
  background: @surface@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 4px;
  padding: 4px;
  outline: none;
  selection-background-color: @selection@;
  selection-color: @text@;
}
QComboBox QAbstractItemView::item {
  min-height: 22px;
  padding: 2px 6px;
  border-radius: 4px;
}

/* ---- check box ------------------------------------------------------- */
QCheckBox {
  background: transparent;
  color: @text@;
  spacing: 6px;
}
QCheckBox::indicator {
  width: 14px;
  height: 14px;
  border: 1px solid @borderStrong@;
  border-radius: 4px;
  background: @surface@;
}
QCheckBox::indicator:hover {
  border-color: @accent@;
}
QCheckBox::indicator:checked {
  background: @accent@;
  border-color: @accent@;
}
QCheckBox::indicator:disabled {
  border-color: @border@;
  background: @surfaceSunken@;
}

/* ---- tree views ------------------------------------------------------ */
QTreeView {
  background: @bg@;
  alternate-background-color: @bg@;
  color: @text@;
  border: 1px solid @border@;
  border-radius: 6px;
  outline: none;
  show-decoration-selected: 1;
  selection-background-color: @selection@;
  selection-color: #FFFFFF;
}
QHeaderView {
  background: @surface@;
  border: none;
}
QHeaderView::section {
  background: @surface@;
  color: @textDim@;
  border: none;
  border-right: 1px solid @surfaceSunken@;
  border-bottom: 1px solid @border@;
  padding: 4px 6px;
  font-weight: 600;
}
QHeaderView::section:hover {
  background: @surfaceHover@;
  color: @text@;
}
QHeaderView::section:last {
  border-right: none;
}

/* ---- tabs ------------------------------------------------------------ */
/* Browser-style page tabs: rounded tops, the active page merging into the
   content below, and no frame around the pane. */
QTabWidget::pane {
  border: none;
  background: @bg@;
}
QTabWidget::tab-bar {
  left: 4px;
}
QTabBar {
  background: transparent;
  qproperty-drawBase: 0;
}
QTabBar::tab {
  background: @surfaceSunken@;
  color: @textDim@;
  border: 1px solid @border@;
  border-bottom: none;
  border-top-left-radius: 9px;
  border-top-right-radius: 9px;
  padding: 6px 8px;
  margin: 4px 2px 0px 0px;
  min-width: 88px;
  max-width: 220px;
}
QTabBar::tab:hover:!selected {
  background: @surfaceHover@;
  color: @text@;
}
QTabBar::tab:selected {
  background: @bg@;
  color: @text@;
  margin-top: 2px;
  padding-top: 8px;
}
QToolButton#tabCloseButton {
  background: transparent;
  border: none;
  padding: 0px;
}
QToolButton#tabCloseButton:hover {
  background: @selection@;
  border-radius: 4px;
}

/* ---- splitter -------------------------------------------------------- */
QSplitter {
  background: transparent;
}
QSplitter::handle {
  background: @surfaceSunken@;
}
QSplitter::handle:horizontal {
  width: 6px;
  margin: 0;
  border-left: 1px solid @bg@;
  border-right: 1px solid @bg@;
}
QSplitter::handle:horizontal:hover {
  background: @borderStrong@;
}

/* ---- status bar ------------------------------------------------------ */
QStatusBar {
  background: @surface@;
  color: @textDim@;
  border-top: 1px solid @border@;
}
QStatusBar::item {
  border: none;
}
QStatusBar QLabel {
  background: transparent;
  color: @textDim@;
  padding: 0 4px;
}

/* ---- progress bar ---------------------------------------------------- */
QProgressBar {
  background: @surfaceSunken@;
  border: 1px solid @border@;
  border-radius: 3px;
  min-height: 6px;
  max-height: 6px;
  text-align: center;
  color: transparent;
}
QProgressBar::chunk {
  background: @accent@;
  border-radius: 3px;
}

/* ---- scroll bars ----------------------------------------------------- */
QScrollBar:vertical {
  background: transparent;
  width: 10px;
  margin: 0;
  border: none;
}
QScrollBar::handle:vertical {
  background: @borderStrong@;
  min-height: 24px;
  border-radius: 5px;
}
QScrollBar::handle:vertical:hover {
  background: #5C6067;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
  height: 0;
  background: none;
  border: none;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
  background: none;
}
QScrollBar:horizontal {
  background: transparent;
  height: 10px;
  margin: 0;
  border: none;
}
QScrollBar::handle:horizontal {
  background: @borderStrong@;
  min-width: 24px;
  border-radius: 5px;
}
QScrollBar::handle:horizontal:hover {
  background: #5C6067;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
  width: 0;
  background: none;
  border: none;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
  background: none;
}
)QSS");
}

}  // namespace

QString styleSheet() { return substituteTokens(styleSheetTemplate()); }

void applyDarkPalette(QApplication& app) {
  // Fusion honours the palette and the style sheet consistently; the native
  // Windows style hard-codes light colours for several controls.
  if (QStyle* fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
    app.setStyle(fusion);
  }

  const QColor background = QColor::fromString(QLatin1String(tokens::kBackground));
  const QColor surface = QColor::fromString(QLatin1String(tokens::kSurface));
  const QColor surfaceSunken = QColor::fromString(QLatin1String(tokens::kSurfaceSunken));
  const QColor border = QColor::fromString(QLatin1String(tokens::kBorder));
  const QColor text = QColor::fromString(QLatin1String(tokens::kText));
  const QColor textDim = QColor::fromString(QLatin1String(tokens::kTextDim));
  const QColor textDisabled = QColor::fromString(QLatin1String(tokens::kTextDisabled));
  const QColor accent = QColor::fromString(QLatin1String(tokens::kAccent));
  const QColor accentPressed = QColor::fromString(QLatin1String(tokens::kAccentPressed));
  const QColor selection = QColor::fromString(QLatin1String(tokens::kSelection));

  QPalette palette;
  palette.setColor(QPalette::Window, background);
  palette.setColor(QPalette::WindowText, text);
  palette.setColor(QPalette::Base, background);
  palette.setColor(QPalette::AlternateBase, surface);
  palette.setColor(QPalette::ToolTipBase, surface);
  palette.setColor(QPalette::ToolTipText, text);
  palette.setColor(QPalette::Text, text);
  palette.setColor(QPalette::PlaceholderText, textDisabled);
  palette.setColor(QPalette::Button, surface);
  palette.setColor(QPalette::ButtonText, text);
  palette.setColor(QPalette::BrightText, QColor(Qt::white));
  palette.setColor(QPalette::Light, border);
  palette.setColor(QPalette::Midlight, surface);
  palette.setColor(QPalette::Dark, background);
  palette.setColor(QPalette::Mid, border);
  palette.setColor(QPalette::Shadow, QColor(0x11, 0x12, 0x14));
  palette.setColor(QPalette::Highlight, selection);
  palette.setColor(QPalette::HighlightedText, QColor(Qt::white));
  palette.setColor(QPalette::Link, accent);
  palette.setColor(QPalette::LinkVisited, accentPressed);

  palette.setColor(QPalette::Disabled, QPalette::WindowText, textDim);
  palette.setColor(QPalette::Disabled, QPalette::Text, textDisabled);
  palette.setColor(QPalette::Disabled, QPalette::ButtonText, textDisabled);
  palette.setColor(QPalette::Disabled, QPalette::Highlight, surfaceSunken);
  palette.setColor(QPalette::Disabled, QPalette::HighlightedText, textDisabled);

  app.setPalette(palette);

  QFont font = app.font();
  font.setFamilies(QStringList{QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI"),
                               QStringLiteral("Microsoft YaHei"),
                               QStringLiteral("Noto Sans CJK SC")});
  font.setPixelSize(tokens::kUiFontPx);
  app.setFont(font);
}

}  // namespace sc::ui
