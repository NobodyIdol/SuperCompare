// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include "language_pack.hpp"

/// The language currently in use, where its pack came from, and the lookup that
/// turns a key into a string.
///
/// One process-wide state; every call is on the GUI thread. The library is
/// linked into both binaries (the launcher and the interface module), so each of
/// them owns an independent copy — see docs/DESIGN_I18N.md §5.1 for why that is
/// safe: the language preference lives in QSettings, both copies read it at
/// startup, and interface text is only ever produced inside the module.
namespace sc::i18n {

/// One entry of the 帮助 › 语言 menu (and of --diagnose).
struct LanguageInfo {
  QString id;
  QString name;      ///< Native name, shown as-is in the menu.
  QString nameEn;
  PackSource source = PackSource::Embedded;
  QString path;      ///< File it was read from; empty for the embedded copy.
  int keyCount = 0;
  int missingFromBase = 0;  ///< Keys the base pack has and this one does not.
};

/// Reads the preference, discovers the packs and loads the active language.
/// Idempotent: calling it again re-reads everything, so a module loaded into a
/// running launcher also works when it initializes its own copy.
void initialize();

[[nodiscard]] bool isInitialized();

/// Every usable pack, ordered for the menu: the three official languages in
/// their fixed order first, then anything else by native name.
[[nodiscard]] QVector<LanguageInfo> availableLanguages();

/// Re-scans the three pack directories without changing the active language
/// (which is kept when it still exists). The menu calls this before opening so a
/// pack the user just dropped in shows up without a restart.
void refresh();

/// Pack id currently in use, e.g. "zh-Hant". Empty before initialize().
[[nodiscard]] QString currentLanguageId();

/// "system" or a pack id, exactly as stored.
[[nodiscard]] QString languagePreference();

/// Persists `preference` ("system" or an existing pack id) and applies it.
/// Unknown ids are ignored rather than persisted, so a boot with a removed pack
/// cannot leave the application pointing at nothing.
void setLanguagePreference(const QString& preference);

/// Applies `preference` for this session **without** touching the stored choice.
/// Used by `--language <id>`, which must not change what the user picked.
void applyLanguagePreference(const QString& preference);

/// Translates one key through the fallback chain (own pack → base packs →
/// Chinese reference pack). Returns the key itself when nothing has it, which is
/// visible in a screenshot instead of leaving an empty widget.
[[nodiscard]] QString t(const char* key);
[[nodiscard]] QString t(const QString& key);

/// Resolves a system locale to one of `ids`: Traditional Chinese for zh_TW /
/// zh_HK / zh_MO, Simplified Chinese for the rest of Chinese, English for every
/// other language, and the first available pack when English is missing.
[[nodiscard]] QString matchSystemLanguage(const QStringList& ids);

/// Where user packs live: `%APPDATA%/SuperCompare/i18n` — deliberately outside
/// the installation directory, because an interface update replaces `ui-pack/`
/// wholesale (updater/install.cpp) and would delete a user's translation.
[[nodiscard]] QString userPackDirectory();

/// `<exe>/ui-pack/i18n`, created on demand by the menu's "open folder" action.
[[nodiscard]] QString packagedPackDirectory();

/// Path of the Qt catalogue the active pack asks for, if it exists. Qt's own
/// strings (message-box buttons, line-edit menus) come from Qt's translation
/// files, not from our packs.
[[nodiscard]] QString qtTranslationPath();

/// Multi-line report for `--diagnose`: the active language, every discovered
/// pack with its source and key count, broken packs, and the Qt catalogue.
[[nodiscard]] QString diagnosticReport();

/// Emitted after the language actually changed. Widgets may use the standard
/// QEvent::LanguageChange instead; this signal is for non-widget caches such as
/// the folder-compare model's column titles.
class Notifier final : public QObject {
  Q_OBJECT

 public:
  static Notifier& instance();

  /// Announces a language change; called by the manager after applying one.
  /// A method rather than `emit instance().languageChanged()` so the signal can
  /// only be raised from inside this class.
  void notifyChanged();

 signals:
  void languageChanged();

 private:
  Notifier() = default;
};

}  // namespace sc::i18n
