// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "update_ui.h"

#include <QApplication>
#include <QDialog>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include "supercompare/version.hpp"

namespace sc::ui {
namespace {

using Phase = sc::api::UpdateStatus::Phase;

sc::api::IUpdateService* g_service = nullptr;

QString sizeText(qint64 bytes) {
  if (bytes <= 0) {
    return QStringLiteral("未知大小");
  }
  return QStringLiteral("%1 MB").arg(QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0),
                                                    'f', 1));
}

/// A one-line description of the state, for the dialog's main label.
QString headline(const sc::api::UpdateStatus& status) {
  switch (status.phase) {
    case Phase::Idle:
      return QStringLiteral("尚未检查更新");
    case Phase::Checking:
      return QStringLiteral("正在检查更新…");
    case Phase::UpToDate:
      return QStringLiteral("已是最新版本（内核 %1）")
          .arg(QString::fromStdString(sc::version()));
    case Phase::Available:
      return QStringLiteral("发现新版本 %1（%2）")
          .arg(status.version, sizeText(status.total));
    case Phase::Downloading:
      return QStringLiteral("正在下载 %1…").arg(status.version);
    case Phase::Ready:
      return QStringLiteral("更新 %1 已下载，重启后生效").arg(status.version);
    case Phase::Applying:
      return QStringLiteral("正在安装更新…");
    case Phase::Failed:
      return QStringLiteral("更新失败");
  }
  return QString();
}

}  // namespace

void setUpdateService(sc::api::IUpdateService* service) { g_service = service; }

sc::api::IUpdateService* updateService() { return g_service; }

void showUpdateDialog(QWidget* parent) {
  QDialog dialog(parent);
  dialog.setObjectName(QStringLiteral("updateDialog"));
  dialog.setWindowTitle(QStringLiteral("检查更新"));
  dialog.setModal(true);
  dialog.setMinimumWidth(460);

  auto* layout = new QVBoxLayout(&dialog);
  layout->setContentsMargins(24, 22, 24, 16);
  layout->setSpacing(10);

  auto* title = new QLabel(QStringLiteral("检查更新"), &dialog);
  QFont titleFont = title->font();
  titleFont.setPixelSize(18);
  titleFont.setWeight(QFont::DemiBold);
  title->setFont(titleFont);
  layout->addWidget(title);

  auto* current = new QLabel(&dialog);
  current->setProperty("dim", true);
  current->setWordWrap(true);
  layout->addWidget(current);

  auto* headlineLabel = new QLabel(&dialog);
  headlineLabel->setWordWrap(true);
  layout->addWidget(headlineLabel);

  auto* notesLabel = new QLabel(&dialog);
  notesLabel->setProperty("dim", true);
  notesLabel->setWordWrap(true);
  layout->addWidget(notesLabel);

  auto* progress = new QProgressBar(&dialog);
  progress->setTextVisible(false);
  progress->setVisible(false);
  layout->addWidget(progress);

  auto* errorLabel = new QLabel(&dialog);
  errorLabel->setWordWrap(true);
  errorLabel->setStyleSheet(QStringLiteral("color: #F14C4C;"));
  errorLabel->setVisible(false);
  layout->addWidget(errorLabel);

  auto* buttons = new QHBoxLayout();
  buttons->setContentsMargins(0, 6, 0, 0);
  buttons->setSpacing(8);

  auto* updateButton = new QPushButton(QStringLiteral("立即更新"), &dialog);
  updateButton->setObjectName(QStringLiteral("updateNowButton"));
  updateButton->setProperty("accent", true);
  auto* restartButton = new QPushButton(QStringLiteral("立即重启"), &dialog);
  restartButton->setObjectName(QStringLiteral("updateRestartButton"));
  restartButton->setProperty("accent", true);
  auto* cancelButton = new QPushButton(QStringLiteral("取消"), &dialog);
  cancelButton->setObjectName(QStringLiteral("updateCancelButton"));
  auto* closeButton = new QPushButton(QStringLiteral("关闭"), &dialog);
  closeButton->setObjectName(QStringLiteral("updateCloseButton"));
  closeButton->setDefault(true);

  buttons->addWidget(updateButton);
  buttons->addWidget(restartButton);
  buttons->addWidget(cancelButton);
  buttons->addStretch(1);
  buttons->addWidget(closeButton);
  layout->addLayout(buttons);

  sc::api::IUpdateService* service = g_service;
  if (service == nullptr) {
    headlineLabel->setText(QStringLiteral("当前版本不支持在线更新"));
    updateButton->setEnabled(false);
  }

  const auto applyStatus = [&](const sc::api::UpdateStatus& status) {
    headlineLabel->setText(headline(status));
    current->setText(QStringLiteral("内核 %1 · Qt %2")
                         .arg(QString::fromStdString(sc::version()), QString::fromLatin1(qVersion())));
    notesLabel->setText(status.notes);
    notesLabel->setVisible(!status.notes.isEmpty());

    const bool downloading = status.phase == Phase::Downloading;
    progress->setVisible(downloading);
    if (downloading) {
      progress->setMaximum(static_cast<int>(status.total > 0 ? status.total : 100));
      progress->setValue(static_cast<int>(status.downloaded));
    }

    errorLabel->setVisible(status.phase == Phase::Failed);
    errorLabel->setText(status.error);

    updateButton->setEnabled(status.phase == Phase::Available);
    updateButton->setVisible(status.phase != Phase::Ready);
    restartButton->setVisible(status.phase == Phase::Ready);
    cancelButton->setVisible(downloading);
  };

  QObject::connect(updateButton, &QPushButton::clicked, &dialog, [service]() {
    if (service != nullptr) {
      service->download();
    }
  });
  QObject::connect(cancelButton, &QPushButton::clicked, &dialog, [service]() {
    if (service != nullptr) {
      service->cancel();
    }
  });
  QObject::connect(restartButton, &QPushButton::clicked, &dialog, []() {
    QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList());
    QCoreApplication::quit();
  });
  QObject::connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);

  // The callback fires on this thread, but the dialog can be closed while a
  // download continues, so guard the widgets through a QPointer.
  QPointer<QDialog> guard(&dialog);
  if (service != nullptr) {
    service->setStatusCallback([guard, applyStatus](const sc::api::UpdateStatus& status) {
      if (guard) {
        applyStatus(status);
      }
    });
    applyStatus(service->status());
    if (service->status().phase == Phase::Idle) {
      service->check();
    }
  }

  dialog.exec();

  // Detach the callback: the dialog is gone and a late download must not touch
  // destroyed widgets.
  if (service != nullptr) {
    service->setStatusCallback(nullptr);
  }
}

}  // namespace sc::ui
