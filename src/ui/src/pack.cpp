// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "pack.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

namespace sc::ui {
namespace {

/// Where CMake embeds the pack for the fallback path; see src/ui/CMakeLists.txt.
QString embeddedPath(const QString& relative) {
  return QStringLiteral(":/ui-pack/") + relative;
}

}  // namespace

QString packDirectory() {
  return QCoreApplication::applicationDirPath() + QStringLiteral("/ui-pack");
}

QString packExternalPath(const QString& relative) {
  return packDirectory() + QLatin1Char('/') + relative;
}

QStringList packCandidates(const QString& relative) {
  QStringList candidates;
  const QString external = packExternalPath(relative);
  if (QFileInfo::exists(external)) {
    candidates.append(external);
  }
  const QString embedded = embeddedPath(relative);
  if (QFileInfo::exists(embedded)) {
    candidates.append(embedded);
  }
  return candidates;
}

QString packPath(const QString& relative) {
  const QStringList candidates = packCandidates(relative);
  return candidates.isEmpty() ? QString() : candidates.first();
}

QByteArray packFile(const QString& relative) {
  for (const QString& path : packCandidates(relative)) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
      continue;
    }
    const QByteArray data = file.readAll();
    // An empty file is treated as missing: a truncated copy must fall through to
    // the embedded original instead of blanking the UI.
    if (!data.isEmpty()) {
      return data;
    }
  }
  return QByteArray();
}

}  // namespace sc::ui
