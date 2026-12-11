// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QString>
#include <QTemporaryDir>

#include "language_resolve.hpp"

using sc::i18n::detail::buildFallbackChain;
using sc::i18n::detail::Catalogue;
using sc::i18n::detail::lookupKey;
using sc::i18n::detail::scanCatalogue;
using sc::i18n::detail::scanDirectory;
using sc::i18n::LanguagePack;
using sc::i18n::PackSource;

namespace {

bool writePack(const QString& directory, const QString& id, const QString& strings,
               const QString& base = QString()) {
  const QString path = QDir(directory).filePath(id + QStringLiteral(".json"));
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  const QString basePart =
      base.isEmpty() ? QString() : QStringLiteral(R"(,"base":"%1")").arg(base);
  file.write(QStringLiteral(R"({"format":1,"id":"%1","name":"%1"%2,"strings":%3})")
                 .arg(id, basePart, strings)
                 .toUtf8());
  file.close();
  return true;
}

LanguagePack packWith(const QString& id, const QString& key, const QString& text) {
  LanguagePack pack;
  pack.id = id;
  pack.strings.insert(key, text);
  return pack;
}

}  // namespace

TEST_CASE("a pack directory is read file by file", "[i18n][resolve]") {
  QTemporaryDir directory;
  REQUIRE(directory.isValid());
  REQUIRE(writePack(directory.path(), QStringLiteral("xx"), R"({"k":"v"})"));
  // A broken neighbour must not take the usable pack with it.
  const QString broken = directory.filePath(QStringLiteral("yy.json"));
  QFile file(broken);
  REQUIRE(file.open(QIODevice::WriteOnly));
  file.write("{ not json");
  file.close();

  const QVector<sc::i18n::PackLoadResult> results =
      scanDirectory(directory.path(), PackSource::User);
  REQUIRE(results.size() == 2);
  CHECK(results.at(0).usable);
  CHECK_FALSE(results.at(1).usable);
}

TEST_CASE("a later directory wins for the same id", "[i18n][resolve]") {
  QTemporaryDir packaged;
  QTemporaryDir user;
  REQUIRE(packaged.isValid());
  REQUIRE(user.isValid());
  REQUIRE(writePack(packaged.path(), QStringLiteral("xx"), R"({"k":"packaged"})"));
  REQUIRE(writePack(user.path(), QStringLiteral("xx"), R"({"k":"user"})"));

  const Catalogue catalogue = scanCatalogue({
      {packaged.path(), PackSource::Packaged},
      {user.path(), PackSource::User},
  });
  REQUIRE(catalogue.packs.contains(QStringLiteral("xx")));
  CHECK(catalogue.packs.value(QStringLiteral("xx")).strings.value(QStringLiteral("k")) ==
        QStringLiteral("user"));
  CHECK(catalogue.sources.value(QStringLiteral("xx")) == PackSource::User);
}

TEST_CASE("a broken user copy does not hide the working official pack", "[i18n][resolve]") {
  QTemporaryDir packaged;
  QTemporaryDir user;
  REQUIRE(packaged.isValid());
  REQUIRE(user.isValid());
  REQUIRE(writePack(packaged.path(), QStringLiteral("xx"), R"({"k":"official"})"));
  const QString broken = QDir(user.path()).filePath(QStringLiteral("xx.json"));
  QFile file(broken);
  REQUIRE(file.open(QIODevice::WriteOnly));
  file.write("{ broken");
  file.close();

  const Catalogue catalogue = scanCatalogue({
      {packaged.path(), PackSource::Packaged},
      {user.path(), PackSource::User},
  });
  REQUIRE(catalogue.packs.contains(QStringLiteral("xx")));
  CHECK(catalogue.packs.value(QStringLiteral("xx")).strings.value(QStringLiteral("k")) ==
        QStringLiteral("official"));
  REQUIRE(catalogue.problems.size() == 1);
  CHECK(catalogue.problems.first().contains(QStringLiteral("xx")));
}

TEST_CASE("the fallback chain follows base links and ends at Chinese", "[i18n][resolve]") {
  QHash<QString, LanguagePack> packs;
  LanguagePack user;
  user.id = QStringLiteral("xx");
  user.base = QStringLiteral("yy");
  packs.insert(user.id, user);
  LanguagePack middle;
  middle.id = QStringLiteral("yy");
  middle.base = QStringLiteral("zh-Hans");
  packs.insert(middle.id, middle);
  packs.insert(QStringLiteral("zh-Hans"), packWith(QStringLiteral("zh-Hans"), QStringLiteral("k"),
                                                  QStringLiteral("基准")));

  CHECK(buildFallbackChain(packs, QStringLiteral("xx")) ==
        QStringList{QStringLiteral("xx"), QStringLiteral("yy"), QStringLiteral("zh-Hans")});
  // An unknown active id still gets the reference pack.
  CHECK(buildFallbackChain(packs, QStringLiteral("nope")) ==
        QStringList{QStringLiteral("nope"), QStringLiteral("zh-Hans")});
}

TEST_CASE("a base cycle terminates", "[i18n][resolve]") {
  QHash<QString, LanguagePack> packs;
  LanguagePack a;
  a.id = QStringLiteral("a");
  a.base = QStringLiteral("b");
  packs.insert(a.id, a);
  LanguagePack b;
  b.id = QStringLiteral("b");
  b.base = QStringLiteral("a");
  packs.insert(b.id, b);

  const QStringList chain = buildFallbackChain(packs, QStringLiteral("a"));
  CHECK(chain.size() <= 2);
}

TEST_CASE("lookup falls through the chain and then to the key", "[i18n][resolve]") {
  QHash<QString, LanguagePack> packs;
  packs.insert(QStringLiteral("xx"), packWith(QStringLiteral("xx"), QStringLiteral("own"),
                                              QStringLiteral("self")));
  packs.insert(QStringLiteral("zh-Hans"), packWith(QStringLiteral("zh-Hans"), QStringLiteral("only"),
                                                  QStringLiteral("基准")));
  const QStringList chain{QStringLiteral("xx"), QStringLiteral("zh-Hans")};

  CHECK(lookupKey(packs, chain, QStringLiteral("own")) == QStringLiteral("self"));
  CHECK(lookupKey(packs, chain, QStringLiteral("only")) == QStringLiteral("基准"));
  CHECK(lookupKey(packs, chain, QStringLiteral("missing")) == QStringLiteral("missing"));
}

TEST_CASE("an empty value does not shadow the base pack", "[i18n][resolve]") {
  QHash<QString, LanguagePack> packs;
  packs.insert(QStringLiteral("xx"), packWith(QStringLiteral("xx"), QStringLiteral("k"), QString()));
  packs.insert(QStringLiteral("zh-Hans"),
               packWith(QStringLiteral("zh-Hans"), QStringLiteral("k"), QStringLiteral("基准")));
  CHECK(lookupKey(packs, {QStringLiteral("xx"), QStringLiteral("zh-Hans")}, QStringLiteral("k")) ==
        QStringLiteral("基准"));
}
