#include "SessionStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtGlobal>

#include <utility>

namespace sc::ui {
namespace {

constexpr int kSchemaVersion = 1;

/// A mode string that makes it into the file must be one the UI understands;
/// unknown/empty values fall back to the default mode.
QString normalizedMode(const QString& mode) {
  if (mode == QStringLiteral("time") || mode == QStringLiteral("content")) return mode;
  return QStringLiteral("fast");
}

/// Same comparison, ignoring path case (Windows paths are case-insensitive).
bool sameComparison(const RecentEntry& a, const RecentEntry& b) {
  return a.left.compare(b.left, Qt::CaseInsensitive) == 0 &&
         a.right.compare(b.right, Qt::CaseInsensitive) == 0;
}

QJsonObject toJson(const RecentEntry& entry) {
  QJsonObject object;
  object.insert(QStringLiteral("left"), entry.left);
  object.insert(QStringLiteral("right"), entry.right);
  object.insert(QStringLiteral("mode"), entry.mode);
  QJsonArray excludes;
  for (const QString& rule : entry.excludes) excludes.append(rule);
  object.insert(QStringLiteral("excludes"), excludes);
  // Doubles hold millisecond timestamps exactly (2^53 > 1.8e12), so no custom
  // string encoding is needed.
  object.insert(QStringLiteral("lastUsedMs"), static_cast<double>(entry.lastUsedMs));
  return object;
}

/// Returns false when the object lacks a usable comparison; such entries are
/// skipped instead of failing the whole load.
bool fromJson(const QJsonObject& object, RecentEntry& entry) {
  entry.left = object.value(QStringLiteral("left")).toString();
  entry.right = object.value(QStringLiteral("right")).toString();
  if (entry.left.isEmpty() || entry.right.isEmpty()) return false;
  entry.mode = normalizedMode(object.value(QStringLiteral("mode")).toString());
  entry.excludes.clear();
  const QJsonArray excludes = object.value(QStringLiteral("excludes")).toArray();
  for (const QJsonValue& value : excludes) {
    const QString rule = value.toString().trimmed();
    if (!rule.isEmpty()) entry.excludes.append(rule);
  }
  entry.lastUsedMs =
      static_cast<qint64>(object.value(QStringLiteral("lastUsedMs")).toDouble());
  return true;
}

}  // namespace

QString defaultRecentFilePath() {
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  return dir + QStringLiteral("/recent.json");
}

SessionStore::SessionStore(QString filePath) : filePath_(std::move(filePath)) {
  if (filePath_.isEmpty()) filePath_ = defaultRecentFilePath();
  load();
}

void SessionStore::load() {
  entries_.clear();

  QFile file(filePath_);
  if (!file.exists()) return;
  if (!file.open(QIODevice::ReadOnly)) {
    qWarning().noquote() << "SessionStore: cannot read" << filePath_ << "-"
                         << file.errorString();
    return;
  }
  const QByteArray data = file.readAll();
  file.close();

  // An empty file is what a crashed first save leaves behind; treat it as an
  // empty list rather than as a corrupt one.
  if (data.trimmed().isEmpty()) return;

  QJsonParseError error{};
  const QJsonDocument document = QJsonDocument::fromJson(data, &error);
  if (error.error != QJsonParseError::NoError) {
    qWarning().noquote() << "SessionStore: ignoring malformed" << filePath_ << "-"
                         << QStringLiteral("parse error at offset %1:").arg(error.offset)
                         << error.errorString();
    return;
  }
  if (!document.isObject()) {
    qWarning().noquote() << "SessionStore: ignoring" << filePath_
                         << "- root is not a JSON object";
    return;
  }

  const QJsonArray items = document.object().value(QStringLiteral("recent")).toArray();
  for (const QJsonValue& value : items) {
    if (!value.isObject()) continue;
    if (entries_.size() >= kMaxEntries) break;
    RecentEntry entry;
    if (fromJson(value.toObject(), entry)) entries_.append(entry);
  }
}

void SessionStore::save() const {
  const QFileInfo info(filePath_);
  QDir directory = info.absoluteDir();
  if (!directory.exists()) {
    const QString path = directory.absolutePath();
    if (!QDir().mkpath(path)) {
      qWarning().noquote() << "SessionStore: cannot create directory" << path;
      return;
    }
  }

  QJsonArray items;
  for (const RecentEntry& entry : entries_) items.append(toJson(entry));

  QJsonObject root;
  root.insert(QStringLiteral("version"), kSchemaVersion);
  root.insert(QStringLiteral("recent"), items);

  // QSaveFile replaces the file atomically: a crash mid-save leaves the old
  // list intact instead of a truncated JSON document.
  QSaveFile file(filePath_);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
    qWarning().noquote() << "SessionStore: cannot write" << filePath_ << "-"
                         << file.errorString();
    return;
  }
  file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
  if (!file.commit()) {
    qWarning().noquote() << "SessionStore: cannot save" << filePath_ << "-"
                         << file.errorString();
  }
}

void SessionStore::record(const RecentEntry& entry) {
  RecentEntry stored = entry;
  stored.mode = normalizedMode(stored.mode);
  if (stored.lastUsedMs <= 0) stored.lastUsedMs = QDateTime::currentMSecsSinceEpoch();

  // Removing from the back keeps the oldest duplicate if a hand-edited file
  // somehow contains the same comparison twice; the new entry then goes to the
  // front regardless.
  for (int index = entries_.size() - 1; index >= 0; --index) {
    if (sameComparison(entries_.at(index), stored)) entries_.removeAt(index);
  }
  entries_.prepend(stored);
  if (entries_.size() > kMaxEntries) entries_.resize(kMaxEntries);
  save();
}

void SessionStore::removeAt(int index) {
  if (index < 0 || index >= entries_.size()) return;
  entries_.removeAt(index);
  save();
}

void SessionStore::clear() {
  entries_.clear();
  save();
}

}  // namespace sc::ui
