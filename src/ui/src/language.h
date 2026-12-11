// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>

class QMenu;
class QWidget;

/// The interface half of the language feature: the 帮助 › 语言 menu, the Qt
/// catalogue that localizes Qt's own widgets, and the broadcast that makes open
/// windows retranslate in place.
///
/// Everything else (packs, keys, fallback) is in `supercompare/i18n/`.
namespace sc::ui {

/// Loads the Qt catalogue the active pack asks for and tells every widget to
/// retranslate. Called once at startup and again after every switch.
void applyLanguage();

/// Hooks the language switch up and applies the saved language. Idempotent, so
/// a module debugged on its own can call it as often as it likes.
void installLanguageSupport();

/// Builds a fresh 帮助 › 语言 submenu owned by `parent`. The menu rebuilds its
/// actions every time it opens, so a pack the user just dropped into the folder
/// shows up without a restart.
QMenu* createLanguageMenu(QWidget* parent, const QString& objectName);

/// Rebuilds an existing menu created by createLanguageMenu() with the current
/// language. Called by retranslate() so the submenu title and its check marks
/// are right before the menu is opened for the first time after a switch.
void refreshLanguageMenu(QMenu* menu);

/// Opens the user pack directory, creating it and a bilingual README on first
/// use. This is the "add your own language" entry point, so it has to work
/// without the user knowing where the folder is.
void openLanguageFolder(QWidget* parent);

}  // namespace sc::ui
