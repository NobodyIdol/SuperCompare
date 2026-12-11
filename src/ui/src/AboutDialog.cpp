#include "AboutDialog.h"

#include <QDialog>
#include <QIcon>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtGlobal>

#include <string>

#include "pack.h"

#include "supercompare/version.hpp"

namespace {

/// Reads one pack file. The packaged copy next to the executable wins over the
/// embedded one; a missing file is a packaging problem, not a crash, so the
/// message is shown in place of the text.
QString readPackText(const QString& relative) {
  const QByteArray data = sc::ui::packFile(relative);
  if (data.isEmpty()) {
    return QStringLiteral("[无法读取 %1]\n\n"
                          "该文本应随安装包位于 ui-pack/%1，或以回退副本内置于可执行文件。")
        .arg(relative);
  }
  return QString::fromUtf8(data);
}

/// Concatenates the given pack files, one section per file, with the file name as
/// a heading so a combined notice stays attributable.
QString legalSections(const QStringList& files) {
  QStringList sections;
  sections.reserve(files.size());
  for (const QString& file : files) {
    const QString name = QFileInfo(file).fileName();
    sections.append(QStringLiteral("== %1 ==\n\n%2").arg(name, readPackText(file)));
  }
  return sections.join(QStringLiteral("\n\n"));
}

}  // namespace

AboutDialog::AboutDialog(QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("aboutDialog"));
  setWindowTitle(QStringLiteral("关于 SuperCompare"));
  // Fixed: the content is a handful of short lines, and a resizable About box
  // only invites the user to stretch an empty area.
  setFixedSize(560, 420);
  setModal(true);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(28, 26, 28, 20);
  layout->setSpacing(10);

  // Product name and version both come from the core, so the About box cannot
  // claim a version the binary does not have.
  auto* mark = new QLabel(this);
  const QString iconPath = sc::ui::packPath(QStringLiteral("icons/appicon.png"));
  if (!iconPath.isEmpty()) {
    mark->setPixmap(QIcon(iconPath).pixmap(56, 56));
  }
  mark->setFixedSize(56, 56);
  layout->addWidget(mark);

  auto* title = new QLabel(QString::fromStdString(sc::version_string()), this);
  title->setObjectName(QStringLiteral("aboutVersionLabel"));
  QFont titleFont = title->font();
  titleFont.setPixelSize(22);
  titleFont.setWeight(QFont::DemiBold);
  title->setFont(titleFont);
  title->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(title);

  auto* tagline = new QLabel(QStringLiteral("跨平台的文件与文件夹对比工具"), this);
  tagline->setObjectName(QStringLiteral("aboutTaglineLabel"));
  tagline->setWordWrap(true);
  layout->addWidget(tagline);

  layout->addSpacing(8);

  auto* copyright = new QLabel(QStringLiteral("Copyright 2026 江忠毅 (Jiang Zhongyi)"), this);
  copyright->setObjectName(QStringLiteral("aboutCopyrightLabel"));
  copyright->setWordWrap(true);
  layout->addWidget(copyright);

  auto* licence = new QLabel(QStringLiteral("基于 Apache License 2.0 授权"), this);
  licence->setObjectName(QStringLiteral("aboutLicenseLabel"));
  licence->setWordWrap(true);
  layout->addWidget(licence);

  auto* buildInfo =
      new QLabel(QStringLiteral("Qt %1 · %2")
                     .arg(QString::fromLatin1(qVersion()),
                          QString::fromStdString(sc::build_info())),
                 this);
  buildInfo->setProperty("dim", true);
  buildInfo->setWordWrap(true);
  layout->addWidget(buildInfo);

  layout->addStretch(1);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 0, 0, 0);
  buttons->setSpacing(8);

  auto* licenceButton = new QPushButton(QStringLiteral("查看许可证"), this);
  licenceButton->setObjectName(QStringLiteral("viewLicenseButton"));
  licenceButton->setToolTip(QStringLiteral("查看嵌入的 Apache License 2.0 全文"));
  buttons->addWidget(licenceButton);

  auto* thirdPartyButton = new QPushButton(QStringLiteral("第三方声明"), this);
  thirdPartyButton->setObjectName(QStringLiteral("viewThirdPartyButton"));
  thirdPartyButton->setToolTip(QStringLiteral("查看归属声明与第三方组件清单"));
  buttons->addWidget(thirdPartyButton);

  buttons->addStretch(1);

  auto* closeButton = new QPushButton(QStringLiteral("关闭"), this);
  closeButton->setObjectName(QStringLiteral("aboutCloseButton"));
  closeButton->setProperty("accent", true);
  closeButton->setDefault(true);
  buttons->addWidget(closeButton);

  layout->addLayout(buttons);

  connect(licenceButton, &QPushButton::clicked, this, [this]() {
    showLegalText(QStringLiteral("Apache License 2.0"), {QStringLiteral("legal/LICENSE")});
  });
  connect(thirdPartyButton, &QPushButton::clicked, this, [this]() {
    showLegalText(QStringLiteral("第三方声明"),
                  {QStringLiteral("legal/NOTICE"),
                   QStringLiteral("legal/THIRD_PARTY_NOTICES.md")});
  });
  connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
}

void AboutDialog::showLegalText(const QString& title, const QStringList& resources) {
  QDialog viewer(this);
  viewer.setObjectName(QStringLiteral("legalTextViewer"));
  viewer.setWindowTitle(title);
  viewer.setMinimumSize(640, 480);
  viewer.resize(820, 640);

  auto* layout = new QVBoxLayout(&viewer);
  layout->setContentsMargins(14, 14, 14, 12);
  layout->setSpacing(8);

  auto* header = new QLabel(
      QStringLiteral("以下文本已嵌入程序本身，可随可执行文件一起分发。"), &viewer);
  header->setProperty("dim", true);
  layout->addWidget(header);

  auto* view = new QPlainTextEdit(&viewer);
  view->setObjectName(QStringLiteral("legalText"));
  view->setReadOnly(true);
  // Monospace so the license's indented structure stays readable; read-only
  // editors are selectable and scrollable by default.
  QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  mono.setStyleHint(QFont::Monospace);
  view->setFont(mono);
  view->setLineWrapMode(QPlainTextEdit::NoWrap);
  view->setPlainText(legalSections(resources));
  layout->addWidget(view, 1);

  auto* row = new QHBoxLayout();
  row->setContentsMargins(0, 0, 0, 0);
  row->addStretch(1);
  auto* close = new QPushButton(QStringLiteral("关闭"), &viewer);
  close->setObjectName(QStringLiteral("legalViewerCloseButton"));
  close->setProperty("accent", true);
  close->setDefault(true);
  row->addWidget(close);
  layout->addLayout(row);

  connect(close, &QPushButton::clicked, &viewer, &QDialog::accept);
  viewer.exec();
}
