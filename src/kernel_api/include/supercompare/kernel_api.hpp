// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QObject>
#include <QString>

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

/// What the command line asked for, resolved by the launcher.
struct LaunchOptions {
  QString left;
  QString right;
  QString openPath;
  bool diagnose = false;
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
