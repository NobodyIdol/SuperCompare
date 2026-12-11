// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QString>

#include <optional>
#include <vector>

#include "supercompare/updater/version.hpp"

namespace sc::updater {

/// One downloadable file in the feed.
struct Artifact {
  QString kind;  ///< "full" (a whole install) or "ui" (the interface module).
  int api = 1;         ///< Kernel API the artifact speaks.
  Version version;
  Version minKernel;  ///< Inclusive range the artifact accepts.
  Version maxKernel;
  QString qt;         ///< Qt the artifact was built against, e.g. "6.8.3".
  QString toolchain;  ///< "mingw" or "msvc".
  QString file;       ///< File name relative to the feed; never a path.
  qint64 size = 0;
  QString sha256;  ///< Lowercase hex.

  [[nodiscard]] bool isInterface() const { return kind == QStringLiteral("ui"); }
};

/// The feed document (`latest.json`).
struct Manifest {
  int schema = 0;
  QString generated;
  QString channel;
  Version kernelVersion;
  int kernelApi = 0;
  std::vector<Artifact> artifacts;
  QString notes;
  QString signature;  ///< Empty until signing lands.

  /// Parses and validates. Returns std::nullopt and fills `error` on failure; a
  /// half-understood manifest is refused rather than half-applied.
  static std::optional<Manifest> parse(const QByteArray& json, QString* error = nullptr);

  /// The newest interface artifact this installation can accept, or nullptr.
  /// Matching is strict on Qt and toolchain: a module for another Qt refuses to
  /// load anyway, so offering it would only produce a failed download.
  [[nodiscard]] const Artifact* interfaceFor(const Version& kernel, int kernelApi,
                                             const QString& qt, const QString& toolchain) const;
};

}  // namespace sc::updater
