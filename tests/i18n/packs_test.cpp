// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

// The shipped packs, checked as data. scripts/check-i18n.ps1 does the same in
// CI with better messages; this test also runs where PowerShell does not exist,
// and it fails the build the moment a pack stops parsing or loses a key.

#include <catch2/catch_test_macros.hpp>

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <algorithm>

#include "supercompare/i18n/language_pack.hpp"

using sc::i18n::keysMissingFrom;
using sc::i18n::LanguagePack;
using sc::i18n::loadPackFile;
using sc::i18n::PackSource;
using sc::i18n::placeholdersMatch;

#ifndef SUPERCOMPARE_I18N_DIR
#error "SUPERCOMPARE_I18N_DIR must point at src/ui-pack/i18n (see tests/CMakeLists.txt)"
#endif

namespace {

QString packDirectory() { return QStringLiteral(SUPERCOMPARE_I18N_DIR); }

QStringList packIds() {
  const QDir directory(packDirectory());
  QStringList ids;
  for (const QString& name :
       directory.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
    ids.append(QFileInfo(name).completeBaseName());
  }
  return ids;
}

LanguagePack requirePack(const QString& id) {
  const sc::i18n::PackLoadResult result =
      loadPackFile(QDir(packDirectory()).filePath(id + QStringLiteral(".json")), id,
                   PackSource::Packaged);
  INFO("pack " << id.toStdString() << " problem: " << result.problem.toStdString());
  REQUIRE(result.usable);
  return result.pack;
}

}  // namespace

TEST_CASE("every official pack parses", "[i18n][packs]") {
  const QStringList ids = packIds();
  REQUIRE(ids.contains(QStringLiteral("zh-Hans")));
  REQUIRE(ids.contains(QStringLiteral("zh-Hant")));
  REQUIRE(ids.contains(QStringLiteral("en")));
  for (const QString& id : ids) {
    const LanguagePack pack = requirePack(id);
    CHECK_FALSE(pack.name.isEmpty());
    CHECK(pack.format == 1);
  }
}

TEST_CASE("the reference pack is complete and the others match it", "[i18n][packs]") {
  const LanguagePack reference = requirePack(QStringLiteral("zh-Hans"));
  CHECK(reference.strings.size() >= 300);

  for (const QString& id : packIds()) {
    if (id == QStringLiteral("zh-Hans")) continue;
    const LanguagePack pack = requirePack(id);
    const QStringList missing = keysMissingFrom(pack, reference);
    INFO("pack " << id.toStdString() << " is missing " << missing.size() << " key(s)");
    CHECK(missing.isEmpty());

    for (auto it = reference.strings.constBegin(); it != reference.strings.constEnd(); ++it) {
      if (!pack.strings.contains(it.key())) continue;
      INFO("key " << it.key().toStdString() << " in pack " << id.toStdString());
      CHECK(placeholdersMatch(it.value(), pack.strings.value(it.key())));
    }
  }
}
