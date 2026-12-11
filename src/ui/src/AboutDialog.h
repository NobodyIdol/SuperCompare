#pragma once

#include <QDialog>
#include <QString>
#include <QStringList>

class QWidget;

/// About box: product identity plus the legal texts that must travel with every
/// build (Apache-2.0 license, attribution notice, third-party inventory).
///
/// The texts are read through the ui-pack resolver: the copy under
/// `<exe>/ui-pack/legal/` wins and the copy embedded in the executable is the
/// fallback. Editing the pack cannot remove the notices from a build — the
/// embedded copy is always there.
class AboutDialog final : public QDialog {
  Q_OBJECT

 public:
  explicit AboutDialog(QWidget* parent = nullptr);

 private:
  /// Opens a read-only, selectable, scrollable viewer on `files` (pack-relative
  /// names, shown one after another). A file that cannot be read is replaced by
  /// the error text instead of crashing.
  void showLegalText(const QString& title, const QStringList& files);
};
