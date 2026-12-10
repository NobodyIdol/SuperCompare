#include <QApplication>
#include <QGuiApplication>
#include <QIcon>
#include <QString>
#include <QStringList>
#include <QStyleHints>

#include "AppController.h"
#include "theme.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("SuperCompare"));
  QApplication::setApplicationVersion(QStringLiteral("0.16"));
  QApplication::setOrganizationName(QStringLiteral("SuperCompare"));

  // The icon is embedded, so the window and the taskbar match the executable.
  QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/appicon.png")));

  // 主题 › 跟随系统: while the preference asks for it, a change of the OS colour
  // scheme re-applies the matching theme to the whole application.
  sc::ui::applySavedTheme(app);
  QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app,
                   [](Qt::ColorScheme) {
                     if (sc::ui::themePreference().followSystem) {
                       sc::ui::applySavedTheme(*qApp);
                     }
                   });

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
