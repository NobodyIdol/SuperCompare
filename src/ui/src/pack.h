// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

/// The replaceable part of the installation.
///
/// A ui-pack is a directory next to the executable (`<exe>/ui-pack/`) holding the
/// things that should change without rebuilding the application: the style
/// sheet, icons and the legal texts. It is also the directory a future update
/// swaps, which is why every lookup goes through this header instead of naming a
/// Qt resource path directly.
///
/// Every file exists twice: the packaged copy wins, the copy embedded in the
/// executable is the fallback. A deleted, half-copied or damaged pack therefore
/// leaves the application fully styled rather than unstyled.
namespace sc::ui {

/// `<exe>/ui-pack` — where the replaceable copy lives.
QString packDirectory();

/// `<exe>/ui-pack/<relative>`, whether or not the file exists.
QString packExternalPath(const QString& relative);

/// Existing candidates for one pack file, most specific first: the packaged copy
/// next to the executable, then the embedded copy (`:/ui-pack/<relative>`).
/// Empty when neither exists.
QStringList packCandidates(const QString& relative);

/// First existing candidate, or an empty string.
QString packPath(const QString& relative);

/// Contents of the first candidate that can be read and is not empty; an empty
/// QByteArray when neither works.
QByteArray packFile(const QString& relative);

}  // namespace sc::ui
