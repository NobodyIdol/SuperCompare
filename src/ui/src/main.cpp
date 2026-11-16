#include <QApplication>
#include <QString>
#include <QStringList>

#include "MainWindow.h"
#include "theme.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName(QStringLiteral("SuperCompare"));
  QApplication::setApplicationVersion(QStringLiteral("0.3"));
  QApplication::setOrganizationName(QStringLiteral("SuperCompare"));

  sc::ui::applyDarkPalette(app);
  app.setStyleSheet(sc::ui::styleSheet());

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

  MainWindow window;
  window.setWindowTitle(QStringLiteral("SuperCompare 0.3"));
  window.resize(1280, 800);
  window.show();

  if (!left.isEmpty() && !right.isEmpty()) {
    if (!openPath.isEmpty()) {
      window.setPendingDetailPath(openPath);
    }
    window.startComparison(left, right);
  }

  return app.exec();
}
