// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/i18n/language_manager.hpp"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>

#include "language_resolve.hpp"
#include "supercompare/version.hpp"

namespace sc::i18n {
namespace {

using detail::Catalogue;

constexpr char kSettingsGroup[] = "i18n";
constexpr char kSettingsKey[] = "language";
constexpr char kSystem[] = "system";

/// The order the official languages appear in the menu. Everything else follows
/// alphabetically by its native name. Chinese comes first because the project's
/// own strings are Chinese.
const QStringList& officialOrder() {
  static const QStringList order{QStringLiteral("zh-Hans"), QStringLiteral("zh-Hant"),
                                 QStringLiteral("en")};
  return order;
}

struct State {
  bool initialized = false;
  QString preference;  ///< "system" or a pack id, exactly as stored.
  QString activeId;
  QHash<QString, LanguagePack> packs;
  QHash<QString, PackSource> sources;
  QHash<QString, QString> paths;
  QVector<LanguageInfo> infos;
  QStringList problems;
  QStringList chain;
};

State& state() {
  static State instance;
  return instance;
}

QString storedPreference() {
  QSettings settings;
  settings.beginGroup(QLatin1String(kSettingsGroup));
  const QString value = settings.value(QLatin1String(kSettingsKey), QLatin1String(kSystem))
                            .toString()
                            .trimmed();
  settings.endGroup();
  return value.isEmpty() ? QString::fromLatin1(kSystem) : value;
}

void storePreference(const QString& preference) {
  QSettings settings;
  settings.beginGroup(QLatin1String(kSettingsGroup));
  settings.setValue(QLatin1String(kSettingsKey), preference);
  settings.endGroup();
}

/// The locale tags to try, most specific first: the system language, its other
/// Chinese variant, then English — the language we fall back to when the system
/// speaks something we do not ship.
QStringList preferredIds(const QLocale& locale) {
  QStringList preferred;
  if (locale.language() == QLocale::Chinese) {
    const bool traditional = locale.script() == QLocale::TraditionalChineseScript ||
                             locale.territory() == QLocale::Taiwan ||
                             locale.territory() == QLocale::HongKong ||
                             locale.territory() == QLocale::Macao;
    preferred.append(traditional ? QStringLiteral("zh-Hant") : QStringLiteral("zh-Hans"));
    preferred.append(traditional ? QStringLiteral("zh-Hans") : QStringLiteral("zh-Hant"));
  } else {
    const QString code = QLocale::languageToCode(locale.language());
    if (!code.isEmpty()) {
      preferred.append(code);
    }
  }
  preferred.append(QLatin1String(detail::kDefaultPack));
  return preferred;
}

QString resolveActiveId(const QString& preference, const QHash<QString, LanguagePack>& packs) {
  if (preference != QLatin1String(kSystem) && packs.contains(preference)) {
    return preference;
  }
  return matchSystemLanguage(packs.keys());
}

/// The pack a translation should be compared against: its declared `base`, else
/// the Chinese reference pack.
const LanguagePack* basePackFor(const QHash<QString, LanguagePack>& packs,
                                const LanguagePack& pack) {
  if (!pack.base.isEmpty()) {
    const auto declared = packs.constFind(pack.base);
    if (declared != packs.constEnd()) {
      return &declared.value();
    }
  }
  const auto reference = packs.constFind(QLatin1String(detail::kReferencePack));
  if (reference != packs.constEnd() && pack.id != QLatin1String(detail::kReferencePack)) {
    return &reference.value();
  }
  return nullptr;
}

QVector<LanguageInfo> buildInfos(const Catalogue& catalogue) {  QVector<LanguageInfo> infos;
  const auto append = [&infos, &catalogue](const QString& id) {
    const auto pack = catalogue.packs.constFind(id);
    if (pack == catalogue.packs.constEnd()) {
      return;
    }
    LanguageInfo info;
    info.id = id;
    info.name = pack->name;
    info.nameEn = pack->nameEn;
    info.source = catalogue.sources.value(id, PackSource::Embedded);
    info.path = catalogue.paths.value(id);
    info.keyCount = pack->strings.size();
    if (const LanguagePack* base = basePackFor(catalogue.packs, *pack); base != nullptr) {
      info.missingFromBase = keysMissingFrom(*pack, *base).size();
    }
    infos.append(info);
  };

  for (const QString& id : officialOrder()) {
    append(id);
  }

  // User-added packs follow the official ones, ordered by the name their author
  // wrote — that is the only name the menu shows, so it is the one to sort by.
  QStringList extra;
  for (auto it = catalogue.packs.constBegin(); it != catalogue.packs.constEnd(); ++it) {
    if (!officialOrder().contains(it.key())) {
      extra.append(it.key());
    }
  }
  std::sort(extra.begin(), extra.end(), [&catalogue](const QString& left, const QString& right) {
    return catalogue.packs.value(left).name.localeAwareCompare(catalogue.packs.value(right).name) < 0;
  });
  for (const QString& id : extra) {
    append(id);
  }
  return infos;
}

/// Scans the three pack directories in increasing priority: embedded, then the
/// replaceable ui-pack, then the user's own folder (see DESIGN_I18N.md §4.1).
Catalogue discoverPacks() {
  return detail::scanCatalogue({
      {QStringLiteral(":/ui-pack/i18n"), PackSource::Embedded},
      {packagedPackDirectory(), PackSource::Packaged},
      {userPackDirectory(), PackSource::User},
  });
}

void applyState(const Catalogue& catalogue, const QString& preference) {
  State& current = state();
  current.packs = catalogue.packs;
  current.sources = catalogue.sources;
  current.paths = catalogue.paths;
  current.problems = catalogue.problems;
  current.infos = buildInfos(catalogue);
  current.preference = preference;
  current.activeId = resolveActiveId(preference, catalogue.packs);
  current.chain = detail::buildFallbackChain(catalogue.packs, current.activeId);
  current.initialized = true;
}

}  // namespace

void initialize() {
  applyState(discoverPacks(), storedPreference());
}

bool isInitialized() { return state().initialized; }

void refresh() {
  State& current = state();
  if (!current.initialized) {
    initialize();
    return;
  }
  // Re-discover the packs and keep the language that is in use. Re-reading the
  // stored preference here would override a session-level choice (`--language`)
  // and, worse, reset the chain in the middle of a retranslate() — the menu that
  // triggers this refresh is rebuilt from retranslate().
  applyState(discoverPacks(), current.preference);
}

QVector<LanguageInfo> availableLanguages() {
  if (!state().initialized) {
    initialize();
  }
  return state().infos;
}

QString currentLanguageId() { return state().activeId; }

QString languagePreference() {
  if (!state().initialized) {
    initialize();
  }
  return state().preference;
}

void applyLanguagePreference(const QString& preference) {
  State& current = state();
  if (!current.initialized) {
    initialize();
  }
  const QString normalized = preference.trimmed();
  if (normalized.isEmpty()) {
    return;
  }
  // An id that is not installed is refused instead of applied: a leftover
  // setting from a removed pack must not lock the application into "no pack".
  if (normalized != QLatin1String(kSystem) && !current.packs.contains(normalized)) {
    return;
  }

  current.preference = normalized;
  current.activeId = resolveActiveId(normalized, current.packs);
  current.chain = detail::buildFallbackChain(current.packs, current.activeId);

  // Fired even when only the preference changed (system → the language the
  // system already resolved to): the menu check marks and the "follow system"
  // hint both have to follow that, and retranslating is idempotent.
  Notifier::instance().notifyChanged();
}

void setLanguagePreference(const QString& preference) {
  if (!isInitialized()) {
    initialize();
  }
  const QString normalized = preference.trimmed();
  if (normalized.isEmpty()) {
    return;
  }
  if (normalized != QLatin1String(kSystem) && !state().packs.contains(normalized)) {
    return;
  }
  storePreference(normalized);
  applyLanguagePreference(normalized);
}

QString t(const QString& key) {
  State& current = state();
  if (!current.initialized) {
    initialize();
  }
  return detail::lookupKey(current.packs, current.chain, key);
}

QString t(const char* key) { return key == nullptr ? QString() : t(QString::fromUtf8(key)); }

QString matchSystemLanguage(const QStringList& ids) {
  if (ids.isEmpty()) {
    return QLatin1String(detail::kDefaultPack);
  }
  for (const QString& id : preferredIds(QLocale::system())) {
    if (ids.contains(id)) {
      return id;
    }
  }
  // Only reachable when even the English pack is missing (a damaged install):
  // pick something deterministic rather than the first hash slot.
  QStringList sorted = ids;
  std::sort(sorted.begin(), sorted.end());
  return sorted.first();
}

QString userPackDirectory() {
  QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (base.isEmpty()) {
    base = QCoreApplication::applicationDirPath();
  }
  return base + QLatin1Char('/') + QString::fromLatin1(sc::kProjectName) + QStringLiteral("/i18n");
}

QString packagedPackDirectory() {
  return QCoreApplication::applicationDirPath() + QStringLiteral("/ui-pack/i18n");
}

QString qtTranslationPath() {
  State& current = state();
  const auto pack = current.packs.constFind(current.activeId);
  if (pack == current.packs.constEnd() || pack->qtTranslation.isEmpty()) {
    return QString();
  }
  const QString file = pack->qtTranslation + QStringLiteral(".qm");
  const QStringList candidates{
      packagedPackDirectory() + QStringLiteral("/qt/") + file,
      QStringLiteral(":/ui-pack/i18n/qt/") + file,
      QCoreApplication::applicationDirPath() + QStringLiteral("/translations/") + file,
  };
  for (const QString& path : candidates) {
    if (QFileInfo::exists(path)) {
      return path;
    }
  }
  return QString();
}

QString diagnosticReport() {
  State& current = state();
  if (!current.initialized) {
    initialize();
  }

  QString text;
  const auto active = current.packs.constFind(current.activeId);
  if (active == current.packs.constEnd()) {
    text += QStringLiteral("language: (none - no usable language pack)\n");
  } else {
    const LanguageInfo* info = nullptr;
    for (const LanguageInfo& candidate : current.infos) {
      if (candidate.id == current.activeId) {
        info = &candidate;
        break;
      }
    }
    text += QStringLiteral("language: %1 (%2, %3 keys, %4 missing)%5\n")
                .arg(current.activeId,
                     packSourceName(current.sources.value(current.activeId, PackSource::Embedded)))
                .arg(info == nullptr ? active->strings.size() : info->keyCount)
                .arg(info == nullptr ? 0 : info->missingFromBase)
                .arg(current.preference == QLatin1String(kSystem) ? QStringLiteral(" [system]")
                                                                 : QString());
  }

  QStringList entries;
  for (const LanguageInfo& info : current.infos) {
    entries.append(QStringLiteral("%1 (%2, %3 keys)")
                       .arg(info.id, packSourceName(info.source))
                       .arg(info.keyCount));
  }
  text += QStringLiteral("language-packs: %1\n")
              .arg(entries.isEmpty() ? QStringLiteral("(none)") : entries.join(QStringLiteral(" | ")));
  // The search path, in priority order: which folder a custom pack belongs in is
  // the first question a "my language does not show up" report needs answered.
  text += QStringLiteral("language-dirs: %1 | %2 | :/ui-pack/i18n\n")
              .arg(userPackDirectory(), packagedPackDirectory());
  if (!current.problems.isEmpty()) {
    text += QStringLiteral("language-problems: %1\n").arg(current.problems.join(QStringLiteral(" | ")));
  }
  const QString qt = qtTranslationPath();
  text += QStringLiteral("qt-translation: %1\n").arg(qt.isEmpty() ? QStringLiteral("(none)") : qt);
  return text;
}

Notifier& Notifier::instance() {
  static Notifier notifier;
  return notifier;
}

void Notifier::notifyChanged() { emit languageChanged(); }

}  // namespace sc::i18n
