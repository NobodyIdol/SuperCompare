// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/updater/manifest.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>

namespace sc::updater {
namespace {

bool isHexSha256(const QString& text) {
  static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{64}$"));
  return pattern.match(text).hasMatch();
}

bool isPlainFileName(const QString& text) {
  return !text.isEmpty() && !text.contains(QLatin1Char('/')) && !text.contains(QLatin1Char('\\')) &&
         !text.contains(QStringLiteral("..")) && text.endsWith(QStringLiteral(".zip"));
}

bool fail(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
  return false;
}

bool readVersion(const QJsonObject& object, const QString& key, Version* out, QString* error) {
  const auto value = parseVersion(object.value(key).toString().toStdString());
  if (!value) {
    return fail(error, QStringLiteral("artifact.%1 is not a version").arg(key));
  }
  *out = *value;
  return true;
}

}  // namespace

std::optional<Manifest> Manifest::parse(const QByteArray& json, QString* error) {
  QJsonParseError parseError{};
  const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
  if (parseError.error != QJsonParseError::NoError) {
    fail(error, QStringLiteral("feed is not valid JSON: %1").arg(parseError.errorString()));
    return std::nullopt;
  }
  if (!document.isObject()) {
    fail(error, QStringLiteral("feed is not a JSON object"));
    return std::nullopt;
  }
  const QJsonObject root = document.object();

  Manifest manifest;
  manifest.schema = root.value(QStringLiteral("schema")).toInt();
  if (manifest.schema != 1) {
    fail(error, QStringLiteral("unsupported feed schema %1").arg(manifest.schema));
    return std::nullopt;
  }
  manifest.generated = root.value(QStringLiteral("generated")).toString();
  manifest.channel = root.value(QStringLiteral("channel")).toString();
  manifest.notes = root.value(QStringLiteral("notes")).toString();
  manifest.signature = root.value(QStringLiteral("signature")).toString();

  const QJsonObject kernel = root.value(QStringLiteral("kernel")).toObject();
  const auto kernelVersion = parseVersion(kernel.value(QStringLiteral("version")).toString().toStdString());
  if (!kernelVersion) {
    fail(error, QStringLiteral("kernel.version is not a version"));
    return std::nullopt;
  }
  manifest.kernelVersion = *kernelVersion;
  manifest.kernelApi = kernel.value(QStringLiteral("api")).toInt();
  if (manifest.kernelApi <= 0) {
    fail(error, QStringLiteral("kernel.api is missing"));
    return std::nullopt;
  }

  const QJsonArray artifacts = root.value(QStringLiteral("artifacts")).toArray();
  if (artifacts.isEmpty()) {
    fail(error, QStringLiteral("feed has no artifacts"));
    return std::nullopt;
  }

  for (const QJsonValue& value : artifacts) {
    const QJsonObject object = value.toObject();
    Artifact artifact;
    artifact.kind = object.value(QStringLiteral("kind")).toString();
    artifact.api = object.value(QStringLiteral("api")).toInt(1);
    if (artifact.kind != QStringLiteral("full") && artifact.kind != QStringLiteral("ui")) {
      fail(error, QStringLiteral("unknown artifact kind '%1'").arg(artifact.kind));
      return std::nullopt;
    }
    if (!readVersion(object, QStringLiteral("version"), &artifact.version, error) ||
        !readVersion(object, QStringLiteral("minKernel"), &artifact.minKernel, error) ||
        !readVersion(object, QStringLiteral("maxKernel"), &artifact.maxKernel, error)) {
      return std::nullopt;
    }
    artifact.qt = object.value(QStringLiteral("qt")).toString();
    artifact.toolchain = object.value(QStringLiteral("toolchain")).toString();
    artifact.file = object.value(QStringLiteral("file")).toString();
    artifact.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
    artifact.sha256 = object.value(QStringLiteral("sha256")).toString();

    // The feed is not trusted with paths: a file name that could escape the
    // staging directory is refused here, before anything touches the disk.
    if (!isPlainFileName(artifact.file)) {
      fail(error, QStringLiteral("artifact.file '%1' is not a plain .zip name").arg(artifact.file));
      return std::nullopt;
    }
    if (artifact.size <= 0) {
      fail(error, QStringLiteral("artifact '%1' has no size").arg(artifact.file));
      return std::nullopt;
    }
    if (!isHexSha256(artifact.sha256)) {
      fail(error, QStringLiteral("artifact '%1' has no SHA-256").arg(artifact.file));
      return std::nullopt;
    }
    manifest.artifacts.push_back(std::move(artifact));
  }

  return manifest;
}

const Artifact* Manifest::interfaceFor(const Version& kernel, int kernelApi, const QString& qt,
                                       const QString& toolchain) const {
  const Artifact* best = nullptr;
  for (const Artifact& artifact : artifacts) {
    if (!artifact.isInterface()) {
      continue;
    }
    if (artifact.api != kernelApi) {
      continue;
    }
    if (kernel < artifact.minKernel || artifact.maxKernel < kernel) {
      continue;
    }
    if (artifact.qt != qt || artifact.toolchain != toolchain) {
      continue;
    }
    if (!best || best->version < artifact.version) {
      best = &artifact;
    }
  }
  return best;
}

}  // namespace sc::updater
