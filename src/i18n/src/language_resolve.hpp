// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

// Discovery and lookup, split out of language_manager.cpp so the unit tests can
// exercise them against temporary directories instead of the real, installed
// pack folders. Not installed: only the library and its tests include this.

#include <QHash>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVector>

#include "supercompare/i18n/language_pack.hpp"

namespace sc::i18n::detail {

/// Everything the three pack directories produced.
struct Catalogue {
  QHash<QString, LanguagePack> packs;  ///< Usable packs only, by id.
  QHash<QString, PackSource> sources;
  QHash<QString, QString> paths;       ///< Empty for the embedded copy.
  QStringList problems;                ///< "id (source): reason", for --diagnose.
};

/// Scans `directories` from **lowest to highest** priority. A pack in a later
/// directory replaces the same id from an earlier one; a broken later copy does
/// not, so a bad user edit falls back to the official pack instead of removing
/// the language from the menu.
Catalogue scanCatalogue(const QVector<QPair<QString, PackSource>>& directories);

/// Ids in scan order: the filter graph, i.e. one directory.
QVector<PackLoadResult> scanDirectory(const QString& directory, PackSource source);

/// Active pack, then its `base` chain (at most three hops), then the Chinese
/// reference pack. Duplicates are dropped so a `base` cycle cannot loop.
QStringList buildFallbackChain(const QHash<QString, LanguagePack>& packs, const QString& activeId);

/// Translates one key through a chain built by buildFallbackChain(); returns the
/// key itself when no pack has a non-empty value for it.
QString lookupKey(const QHash<QString, LanguagePack>& packs, const QStringList& chain,
                  const QString& key);

/// Id of the Chinese reference pack, and of the default language used when the
/// system language is not one we ship.
inline constexpr char kReferencePack[] = "zh-Hans";
inline constexpr char kDefaultPack[] = "en";

}  // namespace sc::i18n::detail
