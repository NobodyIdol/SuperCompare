// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <filesystem>

#include "supercompare/updater/install.hpp"

using sc::updater::installedVersion;
using sc::updater::newestInstalledVersion;
using sc::updater::parseVersion;
using sc::updater::PendingUpdate;
using sc::updater::prepareStartup;
using sc::updater::readPending;
using sc::updater::writePending;

namespace {

void writeFile(const QString& path, const QByteArray& content) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  file.write(content);
}

QByteArray readFile(const QString& path) {
  QFile file(path);
  REQUIRE(file.open(QIODevice::ReadOnly));
  return file.readAll();
}

}  // namespace

TEST_CASE("a pending update survives a round trip", "[updater][install]") {
  QTemporaryDir root;
  REQUIRE(root.isValid());

  PendingUpdate pending;
  pending.version = *parseVersion("0.21.0");
  pending.file = QStringLiteral("ui-0.21.0.zip");
  pending.sha256 = QString(64, QLatin1Char('a'));
  pending.size = 1234;
  pending.notes = QStringLiteral("a note");

  QString error;
  REQUIRE(writePending(root.path(), pending, &error));
  const auto read = readPending(root.path(), &error);
  REQUIRE(read.has_value());
  REQUIRE(read->version == pending.version);
  REQUIRE(read->file == pending.file);
  REQUIRE(read->size == pending.size);
  REQUIRE(read->notes == pending.notes);
}

TEST_CASE("an unconfirmed install is rolled back on the next start", "[updater][install]") {
  QTemporaryDir root;
  REQUIRE(root.isValid());
  const QString base = root.path();

  // 0.20.0 was replaced by a 0.21.0 that never confirmed itself.
  writeFile(base + "/ui/0.20.0.rollback/supercompare_ui.dll", "old");
  writeFile(base + "/ui/0.21.0/supercompare_ui.dll", "new");
  writeFile(base + "/ui-pack.rollback/theme/base.qss", "old");
  writeFile(base + "/ui-pack/theme/base.qss", "new");
  writeFile(base + "/ui/current.json", R"({"version":"0.21.0","started":false})");

  const auto report = prepareStartup(base);
  REQUIRE(report.rolledBack);
  REQUIRE_FALSE(report.applied.has_value());

  // The old module and pack are back, the failed one is gone.
  REQUIRE(QFile::exists(base + "/ui/0.20.0/supercompare_ui.dll"));
  REQUIRE_FALSE(QFile::exists(base + "/ui/0.21.0"));
  REQUIRE(readFile(base + "/ui-pack/theme/base.qss") == QByteArray("old"));

  // And the restored version is the one now considered running.
  const auto version = installedVersion(base);
  REQUIRE(version.has_value());
  REQUIRE(*version == *parseVersion("0.20.0"));
}

TEST_CASE("the newest installed version is found without current.json", "[updater][install]") {
  QTemporaryDir root;
  REQUIRE(root.isValid());
  writeFile(root.path() + "/ui/0.9.0/supercompare_ui.dll", "x");
  writeFile(root.path() + "/ui/0.10.0/supercompare_ui.dll", "x");
  writeFile(root.path() + "/ui/0.21.0/supercompare_ui.dll", "x");
  writeFile(root.path() + "/ui/not-a-version/supercompare_ui.dll", "x");

  const auto newest = newestInstalledVersion(root.path());
  REQUIRE(newest.has_value());
  REQUIRE(*newest == *parseVersion("0.21.0"));
  REQUIRE_FALSE(installedVersion(root.path()).has_value());
}
