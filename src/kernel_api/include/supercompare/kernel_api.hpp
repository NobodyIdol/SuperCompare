// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QString>

#include <functional>

/// The contract between the kernel (the launcher executable) and the interface
/// module (the Qt plugin that draws everything).
///
/// The kernel is deliberately small: it owns the process, the QApplication and
/// the update machinery, and it knows nothing about windows. Everything the user
/// sees lives in a module under `ui/<version>/`, which is why the interface can be
/// replaced without touching the kernel.
namespace sc::api {

/// Version of this contract. Adding a member keeps the number, because the
/// kernel keeps the previous interface working for one minor release; removing
/// or changing one bumps it.
inline constexpr int kApiVersion = 1;

/// IID of the interface module. Must match the literal in Q_DECLARE_INTERFACE and
/// in the module's Q_PLUGIN_METADATA; Qt refuses a module built for another Qt or
/// compiler through its embedded build key before this is even considered.
inline constexpr char kAppShellIid[] = "org.supercompare.AppShell/1";

/// Where an update check stands. The interface module draws these states; the
/// kernel does the work.
struct UpdateStatus {
  enum class Phase {
    Idle,
    Checking,
    UpToDate,
    Available,
    Downloading,
    Ready,   ///< Staged and verified; applies on the next start.
    Applying,
    Failed,
  };

  /// Why the update failed. The kernel reports a code and the system's own words
  /// in `errorDetail`; the sentence the user reads is composed by the interface,
  /// because only the interface knows which language is selected.
  enum class Error {
    None,
    Timeout,
    NoServer,
    ManifestUnsigned,
    ManifestSignatureInvalid,
    ManifestInvalid,
    UnknownVersion,
    CreateDirectoryFailed,
    WriteFailed,
    WriteFailedPlain,
    DownloadFailed,
    DownloadMismatch,
  };

  Phase phase = Phase::Idle;
  QString version;     ///< Interface version being offered or downloaded.
  qint64 downloaded = 0;
  qint64 total = 0;
  QString notes;       ///< Release notes from the feed, one short line.
  QString error;       ///< Filled when phase is Failed; a log line, never shown.
  Error errorCode = Error::None;
  QString errorDetail; ///< Untranslated detail behind `errorCode`.
};

/// The kernel's update machinery, as the interface sees it.
///
/// The service lives in the kernel and reports through a callback, which the
/// kernel invokes on the GUI thread — the module never has to build its own
/// networking. A nullptr is valid (a module may run outside the launcher, for
/// example while debugging), so check before use.
class IUpdateService {
 public:
  using Callback = std::function<void(const UpdateStatus&)>;

  virtual ~IUpdateService() = default;

  /// Replaces the receiver of state changes; called immediately with the
  /// current state so a dialog opened late still shows the truth.
  virtual void setStatusCallback(Callback callback) = 0;

  /// Starts a check. Cheap and safe to call repeatedly.
  virtual void check() = 0;

  /// Downloads and stages the offered interface update; a no-op unless the
  /// current phase is Available.
  virtual void download() = 0;

  /// Aborts a download in flight; a staged update stays staged.
  virtual void cancel() = 0;

  [[nodiscard]] virtual UpdateStatus status() const = 0;
};

/// What the command line asked for, resolved by the launcher.
struct LaunchOptions {
  QString left;
  QString right;
  QString openPath;
  bool diagnose = false;
  IUpdateService* updates = nullptr;  ///< Null when updating is unavailable.
};

/// Implemented by every interface module.
class IAppShell {
 public:
  virtual ~IAppShell() = default;

  /// kApiVersion the module was built against.
  virtual int apiVersion() const = 0;

  /// Creates the windows and runs the event loop; returns the process exit code.
  /// The launcher creates the QApplication, so the module never owns it.
  virtual int run(const LaunchOptions& options) = 0;
};

}  // namespace sc::api

Q_DECLARE_INTERFACE(sc::api::IAppShell, "org.supercompare.AppShell/1")
