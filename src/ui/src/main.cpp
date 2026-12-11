#include <QApplication>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QStyleHints>
#include <QTranslator>

#include <cstdio>

#include "AppController.h"
#include "theme.h"
#include "pack.h"

#include "supercompare/version.hpp"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("SuperCompare"));
  // The version comes from the core, which is the only place that defines it.
  QApplication::setApplicationVersion(QString::fromStdString(sc::version()));
  QApplication::setOrganizationName(QStringLiteral("SuperCompare"));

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
  // the fallback), so a pack update can change it without a new build. The
  // executable's own icon is compiled in and cannot be replaced this way.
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

  // --diagnose prints what a bug report or an update needs (version, toolchain,
  // and which copy of the ui-pack the application really loaded) and exits
  // without showing a window. The executable is a GUI-subsystem program, so the
  // report goes to stdout, which is readable when it is redirected to a file.
  if (QApplication::arguments().contains(QStringLiteral("--diagnose"))) {
    const QString packDir = QApplication::applicationDirPath() + QStringLiteral("/ui-pack");
    const QString stylesheet = sc::ui::styleSheetSource();
    const qint64 styleBytes = QFileInfo(stylesheet).size();

    QString report = QStringLiteral("%1\nqt: %2\nbuild: %3\napp-dir: %4\nui-pack: %5\n");
    report = report.arg(QString::fromStdString(sc::version_string()),
                        QString::fromLatin1(qVersion()),
                        QString::fromStdString(sc::build_info()),
                        QApplication::applicationDirPath(),
                        QFileInfo(packDir).isDir() ? QStringLiteral("present")
                                                   : QStringLiteral("absent"));
    report += QStringLiteral("stylesheet: %1 (%2 bytes)\n")
                  .arg(stylesheet, styleBytes < 0 ? QStringLiteral("n/a")
                                                  : QString::number(styleBytes));

    // One line per pack file that must be replaceable, so "the pack took effect"
    // can be checked without opening the About box or changing a colour.
    const auto describe = [](const QString& relative) {
      const QString path = sc::ui::packPath(relative);
      return path.isEmpty() ? QStringLiteral("(missing)") : path;
    };
    report += QStringLiteral("icon: %1\n").arg(describe(QStringLiteral("icons/appicon.png")));
    for (const QString& legal : {QStringLiteral("legal/LICENSE"), QStringLiteral("legal/NOTICE"),
                                 QStringLiteral("legal/THIRD_PARTY_NOTICES.md")}) {
      report += QStringLiteral("%1: %2\n").arg(legal, describe(legal));
    }

    const QByteArray utf8 = report.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<std::size_t>(utf8.size()), stdout);
    std::fflush(stdout);
    return 0;
  }

  // Windows are independent top-level widgets (start page + one per comparison),
  // and the controller decides when the process ends. Closing the last visible
  // window must therefore not quit on its own: the last main window closing
  // brings the start page back instead.
  app.setQuitOnLastWindowClosed(false);

  // --left <dir> --right <dir> opens a comparison straight away, which also
  // makes the window scriptable for smoke tests and shell integration.
  QString left;
  QString right;
  QString openPath;
  const QStringList args = QApplication::arguments();
  for (int i = 1; i + 1 < args.size(); ++i) {
    if (args.at(i) == QStringLiteral("--left")) {
      left = args.at(++i);
    } else if (args.at(i) == QStringLiteral("--right")) {
      right = args.at(++i);
    } else if (args.at(i) == QStringLiteral("--open")) {
      openPath = args.at(++i);
    }
  }

  sc::ui::AppController controller;
  controller.start(left, right, openPath);

  return app.exec();
}
