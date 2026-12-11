// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/updater/install.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>

#include "miniz.h"

namespace sc::updater {
namespace {

namespace fs = std::filesystem;

fs::path toPath(const QString& text) {
#if defined(_WIN32)
  return fs::path(text.toStdWString());
#else
  return fs::path(text.toUtf8().constData());
#endif
}

QString fromPath(const fs::path& path) {
#if defined(_WIN32)
  return QString::fromStdWString(path.wstring());
#else
  return QString::fromStdString(path.string());
#endif
}

bool fail(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
  return false;
}

QString sha256OfFile(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return QString();
  }
  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!hash.addData(&file)) {
    return QString();
  }
  return QString::fromLatin1(hash.result().toHex());
}

struct CurrentState {
  Version version;
  bool started = false;
};

std::optional<CurrentState> readCurrent(const QString& root, QString* error = nullptr) {
  QFile file(currentPath(root));
  if (!file.exists()) {
    return std::nullopt;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    fail(error, QStringLiteral("cannot read ui/current.json: %1").arg(file.errorString()));
    return std::nullopt;
  }
  const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
  const auto version = parseVersion(object.value(QStringLiteral("version")).toString().toStdString());
  if (!version) {
    fail(error, QStringLiteral("ui/current.json has no usable version"));
    return std::nullopt;
  }
  CurrentState state;
  state.version = *version;
  state.started = object.value(QStringLiteral("started")).toBool(false);
  return state;
}

void writeCurrent(const QString& root, const Version& version, bool started) {
  QJsonObject object;
  object.insert(QStringLiteral("version"), QString::fromStdString(version.str()));
  object.insert(QStringLiteral("started"), started);
  QDir().mkpath(root + QStringLiteral("/ui"));
  QFile file(currentPath(root));
  if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  }
}

/// Rejects an entry name that could escape `dest` once joined.
bool safeEntryName(const QString& name) {
  if (name.isEmpty() || name.contains(QLatin1Char('\\')) || name.contains(QStringLiteral(".."))) {
    return false;
  }
  if (name.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char(':'))) {
    return false;
  }
  return true;
}

bool extractZip(const QString& zipFilePath, const QString& destination, QString* error) {
  QFile file(zipFilePath);
  if (!file.open(QIODevice::ReadOnly)) {
    return fail(error, QStringLiteral("cannot read %1: %2").arg(zipFilePath, file.errorString()));
  }
  const QByteArray archive = file.readAll();

  mz_zip_archive zip{};
  if (!mz_zip_reader_init_mem(&zip, archive.constData(), static_cast<size_t>(archive.size()), 0)) {
    return fail(error, QStringLiteral("%1 is not a readable zip").arg(zipFilePath));
  }

  const mz_uint entries = mz_zip_reader_get_num_files(&zip);
  bool ok = true;
  for (mz_uint index = 0; index < entries && ok; ++index) {
    mz_zip_archive_file_stat stat{};
    if (!mz_zip_reader_file_stat(&zip, index, &stat)) {
      ok = fail(error, QStringLiteral("cannot read zip entry %1").arg(index));
      break;
    }
    if (mz_zip_reader_is_file_a_directory(&zip, index)) {
      continue;
    }
    const QString name = QString::fromUtf8(stat.m_filename);
    if (!safeEntryName(name)) {
      ok = fail(error, QStringLiteral("zip entry escapes the install directory: %1").arg(name));
      break;
    }
    const QString target = destination + QLatin1Char('/') + name;
    QDir().mkpath(QFileInfo(target).absolutePath());
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      ok = fail(error, QStringLiteral("cannot write %1: %2").arg(target, out.errorString()));
      break;
    }
    if (stat.m_uncomp_size > 0) {
      QByteArray buffer(static_cast<int>(stat.m_uncomp_size), Qt::Uninitialized);
      if (!mz_zip_reader_extract_to_mem(&zip, index, buffer.data(),
                                        static_cast<size_t>(buffer.size()), 0)) {
        ok = fail(error, QStringLiteral("cannot extract %1").arg(name));
        break;
      }
      if (out.write(buffer) != buffer.size()) {
        ok = fail(error, QStringLiteral("short write for %1").arg(name));
        break;
      }
    }
  }
  mz_zip_reader_end(&zip);
  return ok;
}

/// Moves `from` to `to`, replacing an older `to`.
bool moveInto(const fs::path& from, const fs::path& to, QString* error) {
  std::error_code code;
  fs::remove_all(to, code);
  fs::rename(from, to, code);
  if (code) {
    return fail(error, QStringLiteral("cannot move %1 to %2: %3")
                           .arg(fromPath(from), fromPath(to),
                                QString::fromStdString(code.message())));
  }
  return true;
}

void removeIfExists(const QString& path) {
  std::error_code code;
  fs::remove_all(toPath(path), code);
}

}  // namespace

void logUpdate(const QString& installRoot, const QString& line) {
  const QString directory = installRoot + QStringLiteral("/logs");
  if (!QDir().mkpath(directory)) {
    return;
  }
  const QString path = directory + QStringLiteral("/update.log");
  const QFileInfo info(path);
  if (info.exists() && info.size() > 1024 * 1024) {
    QFile::remove(path + QStringLiteral(".1"));
    QFile::rename(path, path + QStringLiteral(".1"));
  }
  QFile file(path);
  if (!file.open(QIODevice::Append | QIODevice::Text)) {
    return;
  }
  const QString stamp = QDateTime::currentDateTime().toString(Qt::ISODate);
  file.write(QStringLiteral("[%1] %2\n").arg(stamp, line).toUtf8());
}

QString pendingPath(const QString& installRoot) {
  return installRoot + QStringLiteral("/updates/pending.json");
}

QString currentPath(const QString& installRoot) {
  return installRoot + QStringLiteral("/ui/current.json");
}

bool writePending(const QString& installRoot, const PendingUpdate& pending, QString* error) {
  QJsonObject object;
  object.insert(QStringLiteral("version"), QString::fromStdString(pending.version.str()));
  object.insert(QStringLiteral("file"), pending.file);
  object.insert(QStringLiteral("sha256"), pending.sha256);
  object.insert(QStringLiteral("size"), static_cast<double>(pending.size));
  object.insert(QStringLiteral("notes"), pending.notes);
  if (!QDir().mkpath(installRoot + QStringLiteral("/updates"))) {
    return fail(error, QStringLiteral("cannot create updates directory"));
  }
  QFile file(pendingPath(installRoot));
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return fail(error, QStringLiteral("cannot write pending.json: %1").arg(file.errorString()));
  }
  file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
  return true;
}

std::optional<PendingUpdate> readPending(const QString& installRoot, QString* error) {
  QFile file(pendingPath(installRoot));
  if (!file.exists()) {
    return std::nullopt;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    fail(error, QStringLiteral("cannot read pending.json: %1").arg(file.errorString()));
    return std::nullopt;
  }
  const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
  PendingUpdate pending;
  const auto version = parseVersion(object.value(QStringLiteral("version")).toString().toStdString());
  if (!version) {
    fail(error, QStringLiteral("pending.json has no usable version"));
    return std::nullopt;
  }
  pending.version = *version;
  pending.file = object.value(QStringLiteral("file")).toString();
  pending.sha256 = object.value(QStringLiteral("sha256")).toString();
  pending.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
  pending.notes = object.value(QStringLiteral("notes")).toString();
  return pending;
}

std::optional<Version> installedVersion(const QString& installRoot) {
  const auto current = readCurrent(installRoot);
  return current ? std::optional<Version>(current->version) : std::nullopt;
}

std::optional<Version> newestInstalledVersion(const QString& installRoot) {
  std::optional<Version> newest;
  const QDir dir(installRoot + QStringLiteral("/ui"));
  for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    const auto version = parseVersion(name.toStdString());
    if (version && (!newest || *newest < *version)) {
      newest = version;
    }
  }
  return newest;
}

void confirmRunning(const QString& installRoot) {
  const auto current = readCurrent(installRoot);
  if (current) {
    writeCurrent(installRoot, current->version, true);
  }
  removeIfExists(installRoot + QStringLiteral("/ui-pack.rollback"));
  const QDir dir(installRoot + QStringLiteral("/ui"));
  for (const QString& name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    if (name.endsWith(QStringLiteral(".rollback"))) {
      removeIfExists(installRoot + QStringLiteral("/ui/") + name);
    }
  }
}

namespace {

/// Puts the rollback copies back and forgets the failed version.
///
/// The backups are named after the version they contain (`0.20.0.rollback`), not
/// after the one that replaced it, so every backup is restored and the version
/// named by current.json is removed.
void undoInstall(const QString& installRoot, const Version& failed) {
  const QString failedDir = installRoot + QStringLiteral("/ui/") +
                            QString::fromStdString(failed.str());
  removeIfExists(failedDir);

  const QDir uiDir(installRoot + QStringLiteral("/ui"));
  for (const QString& name : uiDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    if (!name.endsWith(QStringLiteral(".rollback"))) {
      continue;
    }
    const QString backup = installRoot + QStringLiteral("/ui/") + name;
    const QString restored = installRoot + QStringLiteral("/ui/") +
                             name.chopped(static_cast<int>(QStringLiteral(".rollback").size()));
    removeIfExists(restored);
    std::error_code code;
    fs::rename(toPath(backup), toPath(restored), code);
  }

  const QString pack = installRoot + QStringLiteral("/ui-pack");
  const QString packBackup = pack + QStringLiteral(".rollback");
  if (fs::exists(toPath(packBackup))) {
    removeIfExists(pack);
    std::error_code code;
    fs::rename(toPath(packBackup), toPath(pack), code);
  }
  removeIfExists(pendingPath(installRoot));
}

}  // namespace

StartupReport prepareStartup(const QString& installRoot) {
  StartupReport report;
  QString error;

  // A launch that never confirmed itself means the module it installed did not
  // come up; put the previous one back before anything else.
  const auto current = readCurrent(installRoot, &error);
  if (!error.isEmpty()) {
    report.error = error;
    return report;
  }
  if (current && !current->started) {
    undoInstall(installRoot, current->version);
    report.rolledBack = true;
    const auto restored = newestInstalledVersion(installRoot);
    if (restored) {
      writeCurrent(installRoot, *restored, true);
    }
    return report;
  }

  const auto pending = readPending(installRoot, &error);
  if (!error.isEmpty()) {
    report.error = error;
    return report;
  }
  if (!pending) {
    return report;
  }

  const QString versionText = QString::fromStdString(pending->version.str());
  const QString updateDir = installRoot + QStringLiteral("/updates/") + versionText;
  const QString zipPath = updateDir + QLatin1Char('/') + pending->file;

  const QFileInfo info(zipPath);
  if (!info.exists() || info.size() != pending->size) {
    report.error = QStringLiteral("staged update is missing or truncated");
    removeIfExists(pendingPath(installRoot));
    return report;
  }
  if (sha256OfFile(zipPath).compare(pending->sha256, Qt::CaseInsensitive) != 0) {
    report.error = QStringLiteral("staged update does not match its SHA-256");
    removeIfExists(pendingPath(installRoot));
    return report;
  }

  const QString unpacked = updateDir + QStringLiteral("/unpacked");
  removeIfExists(unpacked);
  if (!extractZip(zipPath, unpacked, &error)) {
    report.error = error;
    removeIfExists(pendingPath(installRoot));
    return report;
  }

  const QString moduleDir = installRoot + QStringLiteral("/ui/") + versionText;
  const QString moduleBackup = moduleDir + QStringLiteral(".rollback");
  const QString pack = installRoot + QStringLiteral("/ui-pack");
  const QString packBackup = pack + QStringLiteral(".rollback");

  // Keep the old copies until the new module has confirmed that it started.
  removeIfExists(moduleBackup);
  removeIfExists(packBackup);
  if (fs::exists(toPath(moduleDir))) {
    if (!moveInto(toPath(moduleDir), toPath(moduleBackup), &error)) {
      report.error = error;
      return report;
    }
  }
  if (fs::exists(toPath(pack))) {
    if (!moveInto(toPath(pack), toPath(packBackup), &error)) {
      report.error = error;
      return report;
    }
  }

  bool ok = true;
  if (fs::exists(toPath(unpacked + QStringLiteral("/ui-pack")))) {
    ok = moveInto(toPath(unpacked + QStringLiteral("/ui-pack")), toPath(pack), &error);
  }
  if (ok) {
    QDir().mkpath(moduleDir);
    ok = moveInto(toPath(unpacked + QStringLiteral("/supercompare_ui.dll")),
                  toPath(moduleDir + QStringLiteral("/supercompare_ui.dll")), &error);
  }
  if (!ok) {
    // Leave the previous state in place and report; the next start retries the
    // rollback because current.json still names the old version as started.
    undoInstall(installRoot, pending->version);
    report.error = error;
    return report;
  }

  removeIfExists(unpacked);
  writeCurrent(installRoot, pending->version, false);
  removeIfExists(pendingPath(installRoot));
  report.applied = pending->version;
  return report;
}

}  // namespace sc::updater
