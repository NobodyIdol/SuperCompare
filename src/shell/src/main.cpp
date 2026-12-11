// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

// The kernel launcher.
//
// It owns the process: argument parsing, the QApplication, the interface module
// lookup and (from the next milestone) the update machinery. It deliberately
// knows nothing about windows, so the interface can be replaced by a newer module
// without shipping a new launcher.

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QPluginLoader>
#include <QStringList>

#include <algorithm>
#include <cstdio>

#include "supercompare/kernel_api.hpp"
#include "supercompare/version.hpp"

namespace {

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

void report(const QString& text) {
  const QByteArray utf8 = text.toUtf8();
  std::fwrite(utf8.constData(), 1, static_cast<std::size_t>(utf8.size()), stdout);
  std::fflush(stdout);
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

  // --left <dir> --right <dir> opens a comparison straight away, which also makes
  // the application scriptable for smoke tests and shell integration.
  sc::api::LaunchOptions options;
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
    }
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

  if (options.diagnose) {
    QString text = QStringLiteral("%1\nqt: %2\nbuild: %3\napp-dir: %4\n")
                       .arg(QString::fromStdString(sc::version_string()),
                            QString::fromLatin1(qVersion()),
                            QString::fromStdString(sc::build_info()),
                            QApplication::applicationDirPath());
    text += QStringLiteral("ui-module: %1\n")
                .arg(loadedFrom.isEmpty() ? QStringLiteral("(none)")
                                          : loadedFrom);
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
            .arg(QApplication::applicationDirPath());
    report(QStringLiteral("ui module missing under %1\n")
               .arg(QApplication::applicationDirPath()));
    if (!options.diagnose) {
      QMessageBox::critical(nullptr, QStringLiteral("SuperCompare"), message);
    }
    return 1;
  }

  return shell->run(options);
}
