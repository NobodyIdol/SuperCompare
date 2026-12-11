// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QString>

#include <optional>

#include "supercompare/updater/version.hpp"

namespace sc::updater {

/// A downloaded interface update waiting to be applied on the next start.
struct PendingUpdate {
  Version version;
  QString file;   ///< Staged zip under updates/<version>/.
  QString sha256;
  qint64 size = 0;
  QString notes;
};

/// What happened while preparing for the module load.
struct StartupReport {
  std::optional<Version> applied;  ///< Set when this launch installed an update.
  bool rolledBack = false;
  QString error;
};

/// Appends one line to `logs/update.log` next to the install (1 MB rotation).
///
/// The updater logs there instead of in the launcher so a failure is recorded
/// whether the update was driven from a dialog or from the command line.
void logUpdate(const QString& installRoot, const QString& line);

QString pendingPath(const QString& installRoot);
QString currentPath(const QString& installRoot);

bool writePending(const QString& installRoot, const PendingUpdate& pending, QString* error);
std::optional<PendingUpdate> readPending(const QString& installRoot, QString* error);

/// The version recorded in ui/current.json, or std::nullopt when there is none.
std::optional<Version> installedVersion(const QString& installRoot);

/// Runs the startup sequence, in this order:
///
/// 1. If the last launch installed something and never confirmed it, roll back.
/// 2. If an update is staged, verify it and install it.
///
/// It only touches `updates/`, `ui/` and `ui-pack/`, and every step that can
/// fail leaves the previous state intact.
StartupReport prepareStartup(const QString& installRoot);

/// Called once the interface module has loaded: marks the running version as
/// confirmed and drops the rollback copies.
void confirmRunning(const QString& installRoot);

/// The newest version directory under ui/, used as the version to report when
/// ui/current.json is missing (a hand-copied install).
std::optional<Version> newestInstalledVersion(const QString& installRoot);

}  // namespace sc::updater
