// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include "supercompare/i18n/language_pack.hpp"

using sc::i18n::keysMissingFrom;
using sc::i18n::LanguagePack;
using sc::i18n::loadPackFile;
using sc::i18n::PackLoadResult;
using sc::i18n::parsePack;
using sc::i18n::placeholdersMatch;
using sc::i18n::PackSource;

namespace {

QByteArray pack(const QByteArray& id, const QByteArray& extra = QByteArray(),
                const QByteArray& strings = R"({"menu.file":"文件","menu.help":"帮助"})") {
  return QByteArray(R"({"format":1,"id":")") + id + QByteArray(R"(","name":"Test","base":"zh-Hans")") +
         extra + QByteArray(R"(,"strings":)") + strings + QByteArray("}");
}

PackLoadResult parse(const QByteArray& data, const QString& id = QStringLiteral("xx")) {
  return parsePack(data, id, PackSource::User, QStringLiteral("<memory>"));
}

}  // namespace

TEST_CASE("a well formed pack is usable", "[i18n][pack]") {
  const PackLoadResult result = parse(pack("xx"));
  REQUIRE(result.usable);
  CHECK(result.pack.id == QStringLiteral("xx"));
  CHECK(result.pack.name == QStringLiteral("Test"));
  CHECK(result.pack.base == QStringLiteral("zh-Hans"));
  CHECK(result.pack.strings.size() == 2);
  CHECK(result.pack.strings.value(QStringLiteral("menu.file")) == QStringLiteral("文件"));
}

TEST_CASE("a pack without strings is refused with a reason", "[i18n][pack]") {
  const PackLoadResult result = parse(R"({"format":1,"id":"xx","name":"Test"})");
  CHECK_FALSE(result.usable);
  CHECK(result.problem.contains(QStringLiteral("strings")));
}

TEST_CASE("a newer format is refused instead of half understood", "[i18n][pack]") {
  const PackLoadResult result = parse(R"({"format":2,"id":"xx","name":"T","strings":{"a":"b"}})");
  CHECK_FALSE(result.usable);
  CHECK(result.problem.contains(QStringLiteral("newer")));
}

TEST_CASE("the file name and the id must agree", "[i18n][pack]") {
  const PackLoadResult result = parse(pack("en"), QStringLiteral("ja"));
  CHECK_FALSE(result.usable);
  CHECK(result.problem.contains(QStringLiteral("id")));
}

TEST_CASE("a UTF-8 BOM is tolerated", "[i18n][pack]") {
  const QByteArray withBom = QByteArray("\xEF\xBB\xBF") + pack("xx");
  CHECK(parse(withBom).usable);
}

TEST_CASE("empty values count as missing translations", "[i18n][pack]") {
  const PackLoadResult result =
      parse(pack("xx", QByteArray(), R"({"menu.file":"","menu.help":"帮助","menu.theme":""})"));
  REQUIRE(result.usable);
  CHECK(result.pack.strings.size() == 1);
  CHECK(result.pack.strings.contains(QStringLiteral("menu.help")));
}

TEST_CASE("broken JSON reports where it broke", "[i18n][pack]") {
  const PackLoadResult result = parse(R"({"format":1,"id":"xx","name":"T","strings":{"a":}})");
  CHECK_FALSE(result.usable);
  CHECK(result.problem.contains(QStringLiteral("JSON")));
}

TEST_CASE("a missing file is an unusable result, not a crash", "[i18n][pack]") {
  const PackLoadResult result =
      loadPackFile(QStringLiteral("no/such/file.json"), QStringLiteral("xx"), PackSource::Packaged);
  CHECK_FALSE(result.usable);
  CHECK(result.problem.contains(QStringLiteral("not found")));
}

TEST_CASE("a file on disk is read through the same parser", "[i18n][pack]") {
  QTemporaryDir directory;
  REQUIRE(directory.isValid());
  const QString path = directory.filePath(QStringLiteral("xx.json"));
  QFile file(path);
  REQUIRE(file.open(QIODevice::WriteOnly));
  file.write(pack("xx"));
  file.close();

  const PackLoadResult result = loadPackFile(path, QStringLiteral("xx"), PackSource::User);
  REQUIRE(result.usable);
  CHECK(result.path == path);
  CHECK(result.source == PackSource::User);
}

TEST_CASE("placeholders are compared as a set", "[i18n][pack]") {
  CHECK(placeholdersMatch(QStringLiteral("共 %1 条"), QStringLiteral("%1 entries")));
  CHECK_FALSE(placeholdersMatch(QStringLiteral("共 %1 条，%2 个文件"), QStringLiteral("%1 entries")));
  // Order matters for the reader even though QString::arg fills by number, so a
  // swapped pair is still a translation bug; only the numbering is compared.
  CHECK(placeholdersMatch(QStringLiteral("%2 of %1"), QStringLiteral("%1 of %2")));
  CHECK_FALSE(placeholdersMatch(QStringLiteral("100%"), QStringLiteral("100 %1")));
}

TEST_CASE("keysMissingFrom reports what the base has and the pack lacks", "[i18n][pack]") {
  LanguagePack base;
  base.id = QStringLiteral("zh-Hans");
  base.strings.insert(QStringLiteral("a"), QStringLiteral("A"));
  base.strings.insert(QStringLiteral("b"), QStringLiteral("B"));

  LanguagePack pack;
  pack.id = QStringLiteral("xx");
  pack.strings.insert(QStringLiteral("a"), QStringLiteral("A'"));
  pack.strings.insert(QStringLiteral("c"), QStringLiteral("C"));

  const QStringList missing = keysMissingFrom(pack, base);
  REQUIRE(missing.size() == 1);
  CHECK(missing.first() == QStringLiteral("b"));
}
