// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "language_resolve.hpp"

#include <QDir>
#include <QFileInfo>

namespace sc::i18n::detail {
namespace {

/// How many `base` hops the fallback chain follows before giving up. Three is
/// enough for "a user pack on top of an official pack on top of Chinese" and
/// cheap to detect a cycle against.
constexpr int kMaxBaseHops = 3;

}  // namespace

QVector<PackLoadResult> scanDirectory(const QString& directory, PackSource source) {
  QVector<PackLoadResult> results;

  QDir dir(directory);
  if (directory.isEmpty() || !dir.exists()) {
    return results;
  }

  const QStringList names =
      dir.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::Readable, QDir::Name);
  for (const QString& name : names) {
    // The id is the file stem, and parsePack() rejects a mismatch; that is what
    // keeps "copy en.json to ja.json" from silently pretending to be English.
    const QString id = QFileInfo(name).completeBaseName();
    if (id.isEmpty() || id.startsWith(QLatin1Char('.'))) {
      continue;
    }
    results.append(loadPackFile(dir.filePath(name), id, source));
  }
  return results;
}

Catalogue scanCatalogue(const QVector<QPair<QString, PackSource>>& directories) {
  Catalogue catalogue;
  for (const auto& [directory, source] : directories) {
    for (const PackLoadResult& result : scanDirectory(directory, source)) {
      if (!result.usable) {
        catalogue.problems.append(
            QStringLiteral("%1 (%2): %3").arg(result.pack.id, packSourceName(source), result.problem));
        // A broken higher-priority copy must not hide a working lower-priority
        // one: the language stays usable, --diagnose says why the newer file was
        // ignored.
        continue;
      }
      catalogue.packs.insert(result.pack.id, result.pack);
      catalogue.sources.insert(result.pack.id, source);
      catalogue.paths.insert(result.pack.id, result.path);
    }
  }
  return catalogue;
}

QStringList buildFallbackChain(const QHash<QString, LanguagePack>& packs, const QString& activeId) {
  QStringList chain;
  QString id = activeId;
  for (int hop = 0; hop < kMaxBaseHops && !id.isEmpty() && !chain.contains(id); ++hop) {
    chain.append(id);
    const auto it = packs.constFind(id);
    id = it == packs.constEnd() ? QString() : it->base;
  }
  const QString reference = QLatin1String(kReferencePack);
  if (packs.contains(reference) && !chain.contains(reference)) {
    chain.append(reference);
  }
  return chain;
}

QString lookupKey(const QHash<QString, LanguagePack>& packs, const QStringList& chain,
                  const QString& key) {
  if (key.isEmpty()) {
    return key;
  }
  for (const QString& id : chain) {
    const auto pack = packs.constFind(id);
    if (pack == packs.constEnd()) {
      continue;
    }
    const auto text = pack->strings.constFind(key);
    if (text != pack->strings.constEnd() && !text->isEmpty()) {
      return *text;
    }
  }
  // Visible on purpose: a key that no pack has shows up in a screenshot as
  // `menu.file`, which is a bug report; an empty label is a mystery.
  return key;
}

}  // namespace sc::i18n::detail
