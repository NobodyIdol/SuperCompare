// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

// The kernel launcher.
//
// It owns the process: argument parsing, the QApplication, the update machinery
// and the interface module lookup. It deliberately knows nothing about windows,
// so the interface can be replaced by a newer module without shipping a new
// launcher.

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QEventLoop>
#include <QFileInfo>
#include <QMessageBox>
#include <QPluginLoader>
#include <QStringList>
#include <QTimer>

#include <algorithm>
#include <cstdio>

#include "supercompare/kernel_api.hpp"
#include "supercompare/updater/install.hpp"
#include "supercompare/updater/service.hpp"
#include "supercompare/version.hpp"

namespace {

/// The release feed. A package can point at a mirror or a local directory with
/// SUPERCOMPARE_UPDATE_SOURCE (semicolon-separated), which is also how the
/// end-to-end tests run offline.
constexpr char kDefaultSource[] = "https://github.com/NobodyIdol/SuperCompare/releases/latest/download";

QString toolchainName() {
#if defined(_MSC_VER)
  return QStringLiteral("msvc");
#else
  return QStringLiteral("mingw");
#endif
}

void report(const QString& text) {
  const QByteArray utf8 = text.toUtf8();
  std::fwrite(utf8.constData(), 1, static_cast<std::size_t>(utf8.size()), stdout);
  std::fflush(stdout);
}

/// Appends one line to `logs/update.log` next to the install.
///
/// A failed update is exactly the kind of thing users cannot report usefully from
/// a dialog, so the launcher writes down what it did: the version it applied, the
/// rollback it performed, or the reason it refused. The file rotates at 1 MB.
void logUpdate(const QString& installRoot, const QString& line) {
  const QString directory = installRoot + QStringLiteral("/logs");
  if (!QDir().mkpath(directory)) {
    return;
  }
  const QString path = directory + QStringLiteral("/update.log");
  const QFileInfo info(path);
  if (info.exists() && info.size() > 1024 * 1024) {
    QFile::remove(path + QStringLiteral(".1"));
    QFile::rename(path, path + QStringLiteral(".1"));
  }
  QFile file(path);
  if (!file.open(QIODevice::Append | QIODevice::Text)) {
    return;
  }
  const QString stamp = QDateTime::currentDateTime().toString(Qt::ISODate);
  file.write(QStringLiteral("[%1] %2\n").arg(stamp, line).toUtf8());
}

QStringList updateSources() {
  const QString configured = qEnvironmentVariable("SUPERCOMPARE_UPDATE_SOURCE");
  if (!configured.trimmed().isEmpty()) {
    QStringList sources;
    for (const QString& part : configured.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
      sources.append(part.trimmed());
    }
    return sources;
  }
  return {QString::fromLatin1(kDefaultSource)};
}

QStringList uiModuleCandidates() {
  const QString base = QApplication::applicationDirPath();

  // A packaged install keeps one directory per interface version.
  QStringList versions = QDir(base + QStringLiteral("/ui"))
                             .entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
  std::sort(versions.begin(), versions.end(), std::greater<QString>());

  QStringList candidates;
  for (const QString& version : versions) {
    candidates.append(base + QStringLiteral("/ui/") + version +
                      QStringLiteral("/supercompare_ui.dll"));
  }
  // Flat layouts: the development build, and a package that keeps the module
  // beside the launcher.
  candidates.append(base + QStringLiteral("/supercompare_ui.dll"));
  return candidates;
}

/// --check-update / --update-now: no window, one line of output, exit code 0
/// when the requested state was reached.
int runHeadless(sc::updater::Service& service, bool download, const QString& installRoot) {
  QEventLoop loop;
  int code = 1;
  QString lastLine;

  service.setStatusCallback([&](const sc::api::UpdateStatus& status) {
    using Phase = sc::api::UpdateStatus::Phase;
    switch (status.phase) {
      case Phase::UpToDate:
        lastLine = QStringLiteral("update: up-to-date");
        code = 0;
        loop.quit();
        break;
      case Phase::Available:
        if (!download) {
          lastLine = QStringLiteral("update: available %1 (%2 bytes)")
                         .arg(status.version)
                         .arg(status.total);
          code = 0;
          loop.quit();
        } else {
          service.download();
        }
        break;
      case Phase::Ready:
        lastLine = QStringLiteral("update: ready %1 (staged; applies on next start)")
                       .arg(status.version);
        code = 0;
        loop.quit();
        break;
      case Phase::Failed:
        lastLine = QStringLiteral("update: failed %1").arg(status.error);
        code = 1;
        loop.quit();
        break;
      default:
        break;
    }
  });

  QTimer::singleShot(0, &service, [&service]() { service.check(); });
  QTimer::singleShot(120000, &loop, &QEventLoop::quit);
  loop.exec();

  report(lastLine + QStringLiteral("\n"));
  logUpdate(installRoot, lastLine);
  return code;
}

}  // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("SuperCompare"));
  QApplication::setApplicationVersion(QString::fromStdString(sc::version()));
  QApplication::setOrganizationName(QStringLiteral("SuperCompare"));

  // Windows are independent top-level widgets and the interface module decides
  // when the process ends, so closing the last window must not quit on its own.
  app.setQuitOnLastWindowClosed(false);

  const QString installRoot = QApplication::applicationDirPath();

  // Apply a staged update before the module is loaded: at this point the old
  // module is not mapped, so its files can be moved. A previous launch that
  // never confirmed itself is rolled back first.
  const sc::updater::StartupReport startup = sc::updater::prepareStartup(installRoot);
  if (startup.applied) {
    const QString line = QStringLiteral("applied interface %1")
                             .arg(QString::fromStdString(startup.applied->str()));
    report(QStringLiteral("update: %1\n").arg(line));
    logUpdate(installRoot, line);
  }
  if (startup.rolledBack) {
    report(QStringLiteral("update: rolled back to the previous interface\n"));
    logUpdate(installRoot, QStringLiteral("rolled back: the previous interface did not confirm"));
  }
  if (!startup.error.isEmpty()) {
    report(QStringLiteral("update: startup problem: %1\n").arg(startup.error));
    logUpdate(installRoot, QStringLiteral("startup problem: %1").arg(startup.error));
  }

  sc::updater::Service updates(installRoot, QString::fromStdString(sc::version()),
                               QString::fromLatin1(qVersion()), toolchainName());
  updates.setSources(updateSources());

  // --left <dir> --right <dir> opens a comparison straight away, which also makes
  // the application scriptable for smoke tests and shell integration.
  sc::api::LaunchOptions options;
  bool checkOnly = false;
  bool updateNow = false;
  const QStringList args = QApplication::arguments();
  for (int i = 1; i < args.size(); ++i) {
    const QString arg = args.at(i);
    if (arg == QStringLiteral("--left") && i + 1 < args.size()) {
      options.left = args.at(++i);
    } else if (arg == QStringLiteral("--right") && i + 1 < args.size()) {
      options.right = args.at(++i);
    } else if (arg == QStringLiteral("--open") && i + 1 < args.size()) {
      options.openPath = args.at(++i);
    } else if (arg == QStringLiteral("--diagnose")) {
      options.diagnose = true;
    } else if (arg == QStringLiteral("--check-update")) {
      checkOnly = true;
    } else if (arg == QStringLiteral("--update-now")) {
      updateNow = true;
    }
  }

  if (checkOnly || updateNow) {
    return runHeadless(updates, updateNow, installRoot);
  }

  // The module stays loaded for as long as this loader is alive, so keep it in
  // scope until the event loop returns.
  QPluginLoader loader;
  sc::api::IAppShell* shell = nullptr;
  QString loadedFrom;
  for (const QString& candidate : uiModuleCandidates()) {
    if (!QFileInfo::exists(candidate)) {
      continue;
    }
    loader.setFileName(candidate);
    QObject* instance = loader.instance();
    if (!instance) {
      // A build-key mismatch (another Qt, compiler or architecture) lands here.
      report(QStringLiteral("ui module rejected: %1\n%2\n").arg(candidate, loader.errorString()));
      continue;
    }
    shell = qobject_cast<sc::api::IAppShell*>(instance);
    if (!shell) {
      report(QStringLiteral("ui module rejected: %1\nnot an AppShell\n").arg(candidate));
      loader.unload();
      continue;
    }
    if (shell->apiVersion() != sc::api::kApiVersion) {
      report(QStringLiteral("ui module rejected: %1\napi %2, kernel wants %3\n")
                 .arg(candidate)
                 .arg(shell->apiVersion())
                 .arg(sc::api::kApiVersion));
      loader.unload();
      shell = nullptr;
      continue;
    }
    loadedFrom = candidate;
    break;
  }

  options.updates = &updates;

  // The module loaded and matches this kernel, so the version it belongs to is
  // known good: confirm it and drop the rollback copies. This also runs for
  // --diagnose, otherwise the next start would treat the install as unconfirmed
  // and roll it back.
  sc::updater::confirmRunning(installRoot);

  if (options.diagnose) {
    QString text = QStringLiteral("%1\nqt: %2\nbuild: %3\napp-dir: %4\n")
                       .arg(QString::fromStdString(sc::version_string()),
                            QString::fromLatin1(qVersion()),
                            QString::fromStdString(sc::build_info()), installRoot);
    text += QStringLiteral("ui-module: %1\n")
                .arg(loadedFrom.isEmpty() ? QStringLiteral("(none)") : loadedFrom);
    report(text);
    if (loadedFrom.isEmpty()) {
      return 1;
    }
  }

  if (!shell) {
    const QString message =
        QStringLiteral("找不到界面模块 supercompare_ui.dll。\n\n"
                       "安装可能不完整：请重新安装，或从官网下载完整包。\n\n"
                       "查找位置：%1")
            .arg(installRoot);
    report(QStringLiteral("ui module missing under %1\n").arg(installRoot));
    if (!options.diagnose) {
      QMessageBox::critical(nullptr, QStringLiteral("SuperCompare"), message);
    }
    return 1;
  }

  return shell->run(options);
}
