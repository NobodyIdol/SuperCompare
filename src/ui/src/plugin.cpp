// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

// The interface module.
//
// The launcher executable owns the process and the QApplication; everything the
// user sees is built here. Because this is a Qt plugin, QPluginLoader checks the
// module's embedded build key (Qt version, compiler, architecture) before
// loading it, and the kernel checks the API version after, so a mismatched
// module is rejected instead of crashing.

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QStyleHints>
#include <QTranslator>
#include <QtPlugin>

#include <cstdio>
#include <string_view>

#include "AppController.h"
#include "pack.h"
#include "theme.h"
#include "update_ui.h"

#include "supercompare/kernel_api.hpp"
#include "supercompare/version.hpp"

static_assert(std::string_view("org.supercompare.AppShell/1") == sc::api::kAppShellIid,
              "Q_PLUGIN_METADATA must carry the same IID as kernel_api.hpp");

namespace {

void report(const QString& text) {
  const QByteArray utf8 = text.toUtf8();
  std::fwrite(utf8.constData(), 1, static_cast<std::size_t>(utf8.size()), stdout);
  std::fflush(stdout);
}

/// The pack half of --diagnose: one line per replaceable file, so "the pack took
/// effect" can be checked without opening the About box.
void reportPack() {
  const QString packDir = QApplication::applicationDirPath() + QStringLiteral("/ui-pack");
  const QString stylesheet = sc::ui::styleSheetSource();
  const qint64 styleBytes = QFileInfo(stylesheet).size();

  QString text = QStringLiteral("ui-pack: %1\n")
                     .arg(QFileInfo(packDir).isDir() ? QStringLiteral("present")
                                                     : QStringLiteral("absent"));
  text += QStringLiteral("stylesheet: %1 (%2 bytes)\n")
              .arg(stylesheet, styleBytes < 0 ? QStringLiteral("n/a")
                                              : QString::number(styleBytes));

  const auto describe = [](const QString& relative) {
    const QString path = sc::ui::packPath(relative);
    return path.isEmpty() ? QStringLiteral("(missing)") : path;
  };
  text += QStringLiteral("icon: %1\n").arg(describe(QStringLiteral("icons/appicon.png")));
  for (const QString& legal : {QStringLiteral("legal/LICENSE"), QStringLiteral("legal/NOTICE"),
                               QStringLiteral("legal/THIRD_PARTY_NOTICES.md")}) {
    text += QStringLiteral("%1: %2\n").arg(legal, describe(legal));
  }
  report(text);
}

}  // namespace

class AppShellPlugin final : public QObject, public sc::api::IAppShell {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID "org.supercompare.AppShell/1")
  Q_INTERFACES(sc::api::IAppShell)

 public:
  int apiVersion() const override { return sc::api::kApiVersion; }
  int run(const sc::api::LaunchOptions& options) override;
};

int AppShellPlugin::run(const sc::api::LaunchOptions& options) {
  auto& app = *qApp;

  // A ui-pack may ship translations under i18n/. Nothing is translatable yet —
  // the strings are still literals — so this only takes effect once they move to
  // tr(); the loader exists so a pack can add a language without a new build.
  QTranslator translator;
  const QString translation =
      sc::ui::packPath(QStringLiteral("i18n/%1.qm").arg(QLocale::system().name()));
  if (!translation.isEmpty() && translator.load(translation)) {
    QApplication::installTranslator(&translator);
  }

  // The window icon comes from the ui-pack (packaged copy first, embedded copy as
  // the fallback), so a pack update can change it without a new build.
  const QString iconPath = sc::ui::packPath(QStringLiteral("icons/appicon.png"));
  if (!iconPath.isEmpty()) {
    QApplication::setWindowIcon(QIcon(iconPath));
  }

  // 主题 › 跟随系统: while the preference asks for it, a change of the OS colour
  // scheme re-applies the matching theme to the whole application.
  sc::ui::applySavedTheme(app);
  QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app,
                   [](Qt::ColorScheme) {
                     if (sc::ui::themePreference().followSystem) {
                       sc::ui::applySavedTheme(*qApp);
                     }
                   });

  // The updater lives in the kernel; the module only draws it.
  sc::ui::setUpdateService(options.updates);

  if (options.diagnose) {
    reportPack();
    return 0;
  }

  sc::ui::AppController controller;
  controller.start(options.left, options.right, options.openPath);
  return app.exec();
}

#include "plugin.moc"
