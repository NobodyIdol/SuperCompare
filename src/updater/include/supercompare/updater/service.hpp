// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "supercompare/kernel_api.hpp"
#include "supercompare/updater/manifest.hpp"
#include "supercompare/updater/version.hpp"

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QFile;

namespace sc::updater {

/// The kernel's updater: reads the feed, picks the newest interface this
/// installation can run, downloads it, verifies it and stages it for the next
/// start.
///
/// Everything is asynchronous and reports through the IUpdateService callback,
/// which is always invoked on the thread that created the service (the GUI
/// thread). A local directory works as a source as well as an https URL, which
/// is how the end-to-end tests run without a network.
class Service final : public QObject, public sc::api::IUpdateService {
 public:
  Service(const QString& installRoot, const QString& kernelVersion, const QString& qtVersion,
          const QString& toolchain, QObject* parent = nullptr);
  ~Service() override;

  /// Base locations of the feed: directory paths or https URLs. The manifest is
  /// `<source>/latest.json`, artifacts `<source>/<file>`. Sources are tried in
  /// order.
  void setSources(const QStringList& sources);

  void setStatusCallback(Callback callback) override;
  void check() override;
  void download() override;
  void cancel() override;
  [[nodiscard]] sc::api::UpdateStatus status() const override;

 private:
  void publish();
  /// Reports a failure. `detail` is the system's own text (a Qt error string);
  /// the sentence the user reads is composed by the interface from the code.
  void fail(sc::api::UpdateStatus::Error code, const QString& detail = QString());
  void fetchManifest();
  void onManifestFinished(QNetworkReply* reply);
  void fetchSignature();
  void onSignatureFinished(QNetworkReply* reply);
  void acceptManifest();
  void startDownload();
  void onDownloadReadyRead(QNetworkReply* reply);
  void onDownloadFinished(QNetworkReply* reply);
  void abortCurrent();
  [[nodiscard]] QUrl sourceUrl(int index) const;
  [[nodiscard]] QUrl joinSource(const QUrl& base, const QString& name) const;
  [[nodiscard]] Version currentVersion() const;

  QString installRoot_;
  QString kernelVersion_;
  QString qtVersion_;
  QString toolchain_;
  QStringList sources_;
  int sourceIndex_ = 0;

  QNetworkAccessManager* network_ = nullptr;
  QNetworkReply* reply_ = nullptr;
  QTimer* timeout_ = nullptr;
  QFile* file_ = nullptr;

  Callback callback_;
  sc::api::UpdateStatus status_;
  QByteArray manifestBytes_;
  Manifest manifest_;
  Artifact selected_;
  QCryptographicHash hash_{QCryptographicHash::Sha256};
  QString stagedPath_;
  qint64 received_ = 0;
  qint64 published_ = 0;
};

}  // namespace sc::updater
