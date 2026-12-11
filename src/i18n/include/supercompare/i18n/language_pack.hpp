// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

/// Language packs: the translatable part of the interface.
///
/// A pack is one JSON file whose `strings` object maps a stable key to the text
/// that key shows. The format is deliberately plain text: a user can add a
/// language with a text editor, the repository can review a translation as a
/// normal diff, and a key that changes its Chinese wording does not invalidate
/// the existing translations (which is what a source-text-keyed catalogue
/// would do).
///
/// See docs/DESIGN_I18N.md §4 for the format rules.
namespace sc::i18n {

/// Where a pack was read from, highest priority first.
enum class PackSource {
  User,      ///< `%APPDATA%/SuperCompare/i18n` — survives interface updates.
  Packaged,  ///< `<exe>/ui-pack/i18n` — replaced by an interface update.
  Embedded,  ///< `:/ui-pack/i18n` — the copy compiled into the binaries.
};

/// Human-readable name of a source, used by --diagnose and the checker.
QString packSourceName(PackSource source);

/// One parsed pack. `strings` is flat on purpose: keys are dotted names such as
/// `menu.help.language`, never nested objects, so a translator edits one line
/// per string and the checker can compare two packs key by key.
struct LanguagePack {
  int format = 0;
  QString id;            ///< BCP-47-ish tag, must equal the file stem.
  QString name;          ///< Native name shown in the menu; never translated.
  QString nameEn;        ///< English name, for logs and --diagnose.
  QString base;          ///< Id of the pack to fall back to for missing keys.
  QStringList authors;
  /// Base name of the matching Qt catalogue (`qtbase_zh_TW`), empty when the
  /// language needs none (English is Qt's source language).
  QString qtTranslation;
  QHash<QString, QString> strings;
};

/// Outcome of reading one pack file.
struct PackLoadResult {
  LanguagePack pack;
  PackSource source = PackSource::Packaged;
  QString path;    ///< File it came from; empty for a missing file.
  bool usable = false;
  QString problem; ///< Why it is unusable, empty when it is.
};

/// Parses one pack. `expectedId` is the file stem and must match `id`, which is
/// how a renamed copy is caught instead of silently shadowing another language.
PackLoadResult parsePack(const QByteArray& data, const QString& expectedId, PackSource source,
                         const QString& path);

/// Reads and parses one file. A missing or unreadable file yields an unusable
/// result with `problem` set; it never throws and never asserts — a damaged pack
/// must leave the application running in another language.
PackLoadResult loadPackFile(const QString& path, const QString& expectedId, PackSource source);

/// Keys `pack` does not translate while `base` has them. Sorted, for
/// --diagnose and `scripts/check-i18n.ps1`.
QStringList keysMissingFrom(const LanguagePack& pack, const LanguagePack& base);

/// True when both texts carry the same set of `%1`..`%9` placeholders.
///
/// The check exists because a translation that drops `%2` is not a compile
/// error: the user just sees a sentence with a hole or, worse, the wrong number
/// in the wrong slot.
bool placeholdersMatch(const QString& base, const QString& text);

}  // namespace sc::i18n
