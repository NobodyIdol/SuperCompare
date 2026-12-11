// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/i18n/language_pack.hpp"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

#include <algorithm>

namespace sc::i18n {
namespace {

/// The format this build understands. A pack that claims a newer one is refused
/// instead of half-understood: a translator's typo in `format` must not turn into
/// missing strings at run time.
constexpr int kFormat = 1;

/// A real pack is under 40 KB. The cap keeps a mistaken file (a log, a video)
/// from being parsed as JSON on every start.
constexpr qint64 kMaxBytes = 1024 * 1024;

/// A UTF-8 BOM is legal in a file a translator edited on Windows; QJsonDocument
/// refuses it, so it is stripped before parsing.
QByteArray stripBom(const QByteArray& data) {
  if (data.size() >= 3 && static_cast<unsigned char>(data.at(0)) == 0xEF &&
      static_cast<unsigned char>(data.at(1)) == 0xBB &&
      static_cast<unsigned char>(data.at(2)) == 0xBF) {
    return data.mid(3);
  }
  return data;
}

PackLoadResult unusable(PackLoadResult result, const QString& problem) {
  result.usable = false;
  result.problem = problem;
  return result;
}

/// Every `%1`..`%99` placeholder, in the order it appears. `%` not followed by a
/// digit is ordinary text, which matches QString::arg()'s rules.
QStringList placeholderList(const QString& text) {
  static const QRegularExpression pattern(QStringLiteral("%([0-9]{1,2})"));
  QStringList found;
  auto it = pattern.globalMatch(text);
  while (it.hasNext()) found.append(it.next().captured(1));
  std::sort(found.begin(), found.end());
  return found;
}

}  // namespace

QString packSourceName(PackSource source) {
  switch (source) {
    case PackSource::User:
      return QStringLiteral("user");
    case PackSource::Packaged:
      return QStringLiteral("ui-pack");
    case PackSource::Embedded:
      return QStringLiteral("embedded");
  }
  return QStringLiteral("unknown");
}

PackLoadResult parsePack(const QByteArray& data, const QString& expectedId, PackSource source,
                         const QString& path) {
  PackLoadResult result;
  result.source = source;
  result.path = path;
  result.pack.id = expectedId;

  if (data.isEmpty()) {
    return unusable(result, QStringLiteral("empty file"));
  }
  if (data.size() > kMaxBytes) {
    return unusable(result, QStringLiteral("file is larger than %1 bytes").arg(kMaxBytes));
  }

  QJsonParseError error{};
  const QJsonDocument document = QJsonDocument::fromJson(stripBom(data), &error);
  if (error.error != QJsonParseError::NoError) {
    return unusable(result,
                    QStringLiteral("not valid JSON at offset %1: %2")
                        .arg(error.offset)
                        .arg(error.errorString()));
  }
  if (!document.isObject()) {
    return unusable(result, QStringLiteral("the top level is not a JSON object"));
  }

  const QJsonObject root = document.object();

  const QJsonValue format = root.value(QStringLiteral("format"));
  if (!format.isDouble()) {
    return unusable(result, QStringLiteral("`format` is missing or not a number"));
  }
  result.pack.format = format.toInt();
  if (result.pack.format < 1) {
    return unusable(result, QStringLiteral("`format` is %1").arg(result.pack.format));
  }
  if (result.pack.format > kFormat) {
    return unusable(result, QStringLiteral("`format` %1 is newer than %2")
                                .arg(result.pack.format)
                                .arg(kFormat));
  }

  const auto readText = [&root](const char* key) {
    return root.value(QLatin1String(key)).toString().trimmed();
  };

  const QString id = readText("id");
  if (id.isEmpty()) {
    return unusable(result, QStringLiteral("`id` is missing"));
  }
  if (id != expectedId) {
    // A copied file that still says "en" would otherwise shadow the real English
    // pack and silently show the wrong language in the menu.
    return unusable(result, QStringLiteral("`id` is \"%1\" but the file is \"%2.json\"")
                                .arg(id, expectedId));
  }
  result.pack.id = id;

  result.pack.name = readText("name");
  if (result.pack.name.isEmpty()) {
    return unusable(result, QStringLiteral("`name` is missing; the menu shows this field"));
  }
  result.pack.nameEn = readText("nameEn");
  result.pack.base = readText("base");
  result.pack.qtTranslation = readText("qtTranslation");
  for (const QJsonValue author : root.value(QStringLiteral("authors")).toArray()) {
    if (author.isString() && !author.toString().trimmed().isEmpty()) {
      result.pack.authors.append(author.toString().trimmed());
    }
  }

  const QJsonValue strings = root.value(QStringLiteral("strings"));
  if (!strings.isObject()) {
    return unusable(result, QStringLiteral("`strings` is missing or not an object"));
  }
  const QJsonObject entries = strings.toObject();
  for (auto it = entries.constBegin(); it != entries.constEnd(); ++it) {
    if (!it.value().isString()) {
      continue;  // Treated as missing: an untranslated key, not a broken pack.
    }
    const QString text = it.value().toString();
    if (text.isEmpty()) {
      continue;
    }
    result.pack.strings.insert(it.key(), text);
  }
  if (result.pack.strings.isEmpty()) {
    return unusable(result, QStringLiteral("`strings` holds no usable entries"));
  }

  result.usable = true;
  return result;
}

PackLoadResult loadPackFile(const QString& path, const QString& expectedId, PackSource source) {
  PackLoadResult result;
  result.source = source;
  result.path = path;
  result.pack.id = expectedId;

  const QFileInfo info(path);
  if (!info.exists() || !info.isFile()) {
    return unusable(result, QStringLiteral("file not found"));
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return unusable(result, QStringLiteral("cannot open: %1").arg(file.errorString()));
  }
  return parsePack(file.readAll(), expectedId, source, path);
}

QStringList keysMissingFrom(const LanguagePack& pack, const LanguagePack& base) {
  QStringList missing;
  for (auto it = base.strings.constBegin(); it != base.strings.constEnd(); ++it) {
    if (!pack.strings.contains(it.key())) {
      missing.append(it.key());
    }
  }
  std::sort(missing.begin(), missing.end());
  return missing;
}

bool placeholdersMatch(const QString& base, const QString& text) {
  return placeholderList(base) == placeholderList(text);
}

}  // namespace sc::i18n
