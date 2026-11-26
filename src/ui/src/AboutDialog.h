#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QWidget;

/// About box: product identity plus the legal texts that must travel with every
/// build (Apache-2.0 license, attribution notice, third-party inventory).
///
/// The texts are read from the Qt resources under `:/legal/`, never from the
/// working directory: the executable may have been copied anywhere, and the
/// embedded copy is the one that was reviewed with this build.
class AboutDialog final : public QDialog {
  Q_OBJECT

 public:
  explicit AboutDialog(QWidget* parent = nullptr);

 private:
  /// Opens a read-only, selectable, scrollable viewer on `resources` (one or
  /// more embedded files, shown one after another). A resource that cannot be
  /// opened is replaced by the error text instead of crashing.
  void showLegalText(const QString& title, const QStringList& resources);
};
