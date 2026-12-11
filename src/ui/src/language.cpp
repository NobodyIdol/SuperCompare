// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "language.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QTranslator>
#include <QUrl>

#include "supercompare/i18n/language_manager.hpp"

namespace sc::ui {
namespace {

QTranslator& qtTranslator() {
  static QTranslator translator;
  return translator;
}

/// Sends LanguageChange to every widget, not only the top-level ones.
///
/// QCoreApplication::installTranslator() only reaches top-level widgets; Qt's own
/// children (the line-edit context menu, message-box buttons, the file dialog)
/// retranslate in their own changeEvent(), so they need the event too. Our own
/// long-lived windows implement the same handler, which is why one broadcast
/// covers everything without a list of windows to maintain.
void broadcastLanguageChange() {
  QEvent event(QEvent::LanguageChange);
  const QList<QWidget*> widgets = QApplication::allWidgets();
  for (QWidget* widget : widgets) {
    QCoreApplication::sendEvent(widget, &event);
  }
}

/// The bilingual instructions dropped into the user pack folder. Deliberately
/// not translated: someone who opens this folder to translate the interface
/// needs to read it before any of their work can take effect.
QString readmeText() {
  return QStringLiteral(
      "SuperCompare 语言包 / language packs\n"
      "====================================\n"
      "\n"
      "把一个 <id>.json 放进这个文件夹，重新打开“帮助 › 语言”，列表里就会出现它。\n"
      "Drop a <id>.json file into this folder and reopen Help › Language; the new\n"
      "language appears in the list without restarting the application.\n"
      "\n"
      "步骤 / steps\n"
      "------------\n"
      "1. 从安装目录的 ui-pack\\i18n\\ 复制一份 en.json（或 zh-Hans.json），改名成你的语言，\n"
      "   Copy en.json (or zh-Hans.json) from ui-pack\\i18n\\ in the installation\n"
      "   directory and rename it, e.g. ja.json.\n"
      "2. 改 id（必须与文件名一致，例如 \"ja\"）、name（用你的语言写的语言名，例如 \"日本語\"）。\n"
      "   Change \"id\" to match the file name and \"name\" to the language's own name.\n"
      "3. 逐条改写 strings 里的值。键名不要改；没翻译的键留着或删掉都行，会回落中文。\n"
      "   Translate the values, never the keys. Leave a key out and it falls back\n"
      "   to the reference language instead of showing a blank.\n"
      "4. 保存为 UTF-8。格式写错的话这个语言不会出现在菜单里，原因可以在\n"
      "   SuperCompare.exe --diagnose 的输出里看到。\n"
      "   Save as UTF-8. A broken file is skipped; --diagnose explains why.\n"
      "\n"
      "示例 / example\n"
      "--------------\n"
      "{\n"
      "  \"format\": 1,\n"
      "  \"id\": \"ja\",\n"
      "  \"name\": \"日本語\",\n"
      "  \"base\": \"zh-Hans\",\n"
      "  \"qtTranslation\": \"qtbase_ja\",\n"
      "  \"strings\": {\n"
      "    \"menu.file\": \"ファイル\",\n"
      "    \"menu.help\": \"ヘルプ\"\n"
      "  }\n"
      "}\n"
      "\n"
      "说明 / notes\n"
      "------------\n"
      "- %1 到 %9 是占位符，数量和含义要与原文一致，不能漏。\n"
      "  %1..%9 are placeholders; keep every one of them.\n"
      "- Qt 自己的控件文字（消息框按钮等）来自 qtbase_<locale>.qm，不在这份文件里。\n"
      "  Qt's own widget strings come from qtbase_<locale>.qm, not from this file.\n"
      "- 这里的文件不会被界面更新覆盖；ui-pack\\i18n\\ 里的会被覆盖。\n"
      "  Files here survive interface updates; the ones in ui-pack\\i18n\\ do not.\n");
}

/// One 语言 menu build. Separated so aboutToShow can re-run it: the pack list is
/// the one thing in the interface that changes without the application knowing.
void rebuildMenu(QMenu* menu) {
  menu->clear();

  // A freshly dropped-in pack should be selectable immediately.
  sc::i18n::refresh();
  menu->setTitle(sc::i18n::t("menu.help.language"));

  const QString preference = sc::i18n::languagePreference();
  const QString active = sc::i18n::currentLanguageId();

  auto* group = new QActionGroup(menu);
  group->setExclusive(true);

  auto* system = menu->addAction(sc::i18n::t("menu.help.language.system"));
  system->setObjectName(QStringLiteral("actionLanguageSystem"));
  system->setCheckable(true);
  system->setChecked(preference == QLatin1String("system"));
  system->setToolTip(sc::i18n::t("menu.help.language.systemHint"));
  group->addAction(system);
  QObject::connect(system, &QAction::triggered, menu,
                   []() { sc::i18n::setLanguagePreference(QStringLiteral("system")); });

  menu->addSeparator();

  for (const sc::i18n::LanguageInfo& info : sc::i18n::availableLanguages()) {
    // The native name is the point: it has to be readable from inside an
    // interface the user cannot read yet.
    auto* action = menu->addAction(info.name);
    action->setObjectName(QStringLiteral("actionLanguage_") + info.id);
    action->setCheckable(true);
    action->setChecked(preference != QLatin1String("system") && info.id == active);
    group->addAction(action);
    if (info.missingFromBase > 0) {
      action->setToolTip(QStringLiteral("%1 / %2 (%3/%4)")
                             .arg(info.id, info.nameEn.isEmpty() ? info.name : info.nameEn)
                             .arg(info.keyCount)
                             .arg(info.missingFromBase + info.keyCount));
    }
    QObject::connect(action, &QAction::triggered, menu,
                     [id = info.id]() { sc::i18n::setLanguagePreference(id); });
  }

  menu->addSeparator();
  auto* folder = menu->addAction(sc::i18n::t("menu.help.language.openFolder"));
  folder->setObjectName(QStringLiteral("actionLanguageFolder"));
  QObject::connect(folder, &QAction::triggered, menu,
                   [menu]() { openLanguageFolder(menu->parentWidget()); });
}

}  // namespace

void applyLanguage() {
  QTranslator& translator = qtTranslator();
  QCoreApplication::removeTranslator(&translator);

  const QString catalogue = sc::i18n::qtTranslationPath();
  if (!catalogue.isEmpty() && translator.load(catalogue)) {
    QCoreApplication::installTranslator(&translator);
  }
  // Runs even when there is no Qt catalogue (a development build ships none):
  // our own strings come from the pack, and the widgets still have to hear that
  // the language changed.
  broadcastLanguageChange();
}

void installLanguageSupport() {
  static bool installed = false;
  if (installed) {
    return;
  }
  installed = true;
  QObject::connect(&sc::i18n::Notifier::instance(), &sc::i18n::Notifier::languageChanged,
                   QCoreApplication::instance(), []() { applyLanguage(); });
  applyLanguage();
}

QMenu* createLanguageMenu(QWidget* parent, const QString& objectName) {
  auto* menu = new QMenu(parent);
  menu->setObjectName(objectName);
  QObject::connect(menu, &QMenu::aboutToShow, menu, [menu]() { rebuildMenu(menu); });
  rebuildMenu(menu);
  return menu;
}

void refreshLanguageMenu(QMenu* menu) {
  if (menu != nullptr) {
    rebuildMenu(menu);
  }
}

void openLanguageFolder(QWidget* parent) {
  const QString directory = sc::i18n::userPackDirectory();
  if (!QDir().mkpath(directory)) {
    QMessageBox::warning(parent, QStringLiteral("SuperCompare"),
                         sc::i18n::t("menu.help.language.folderFailed").arg(directory));
    return;
  }

  // Never overwrite: a translator may have written their own notes here.
  const QString readme = directory + QStringLiteral("/README.txt");
  if (!QFileInfo::exists(readme)) {
    QFile file(readme);
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
      file.write(readmeText().toUtf8());
    }
  }

  if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) {
    QMessageBox::information(parent, sc::i18n::t("menu.help.language"),
                             QStringLiteral("%1\n\n%2").arg(directory,
                                                           sc::i18n::t("menu.help.language.openFolder")));
  }
}

}  // namespace sc::ui
