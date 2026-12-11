// Copyright 2026 江忠毅 (Jiang Zhongyi)
// SPDX-License-Identifier: Apache-2.0

#include "supercompare/updater/service.hpp"

#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include "supercompare/updater/install.hpp"
#include "supercompare/updater/signature.hpp"

namespace sc::updater {
namespace {

constexpr int kTimeoutMs = 20000;
constexpr qint64 kProgressStep = 64 * 1024;

QUrl toSourceUrl(const QString& source) {
  const QString trimmed = source.trimmed();
  if (trimmed.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
      trimmed.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive)) {
    return QUrl(trimmed);
  }
  return QUrl::fromLocalFile(trimmed);
}

}  // namespace

Service::Service(const QString& installRoot, const QString& kernelVersion, const QString& qtVersion,
                 const QString& toolchain, QObject* parent)
    : QObject(parent),
      installRoot_(installRoot),
      kernelVersion_(kernelVersion),
      qtVersion_(qtVersion),
      toolchain_(toolchain),
      network_(new QNetworkAccessManager(this)),
      timeout_(new QTimer(this)) {
  timeout_->setSingleShot(true);
  connect(timeout_, &QTimer::timeout, this, [this]() {
    abortCurrent();
    fail(QStringLiteral("请求超时，请检查网络后重试"));
  });
}

Service::~Service() = default;

void Service::setSources(const QStringList& sources) { sources_ = sources; }

void Service::setStatusCallback(Callback callback) {
  callback_ = std::move(callback);
  if (callback_) {
    callback_(status_);
  }
}

void Service::publish() {
  if (callback_) {
    callback_(status_);
  }
}

void Service::fail(const QString& message) {
  status_.phase = sc::api::UpdateStatus::Phase::Failed;
  status_.error = message;
  logUpdate(installRoot_, QStringLiteral("check failed: %1").arg(message));
  publish();
}

sc::api::UpdateStatus Service::status() const { return status_; }

Version Service::currentVersion() const {
  if (const auto installed = installedVersion(installRoot_)) {
    return *installed;
  }
  if (const auto newest = newestInstalledVersion(installRoot_)) {
    return *newest;
  }
  return Version{};
}

QUrl Service::sourceUrl(int index) const {
  if (index < 0 || index >= sources_.size()) {
    return QUrl();
  }
  return toSourceUrl(sources_.at(index));
}

QUrl Service::joinSource(const QUrl& base, const QString& name) const {
  QUrl url = base;
  QString path = url.path();
  if (!path.endsWith(QLatin1Char('/'))) {
    path += QLatin1Char('/');
  }
  url.setPath(path + name);
  return url;
}

void Service::abortCurrent() {
  timeout_->stop();
  // Clear the member first: abort() emits finished synchronously, and the handler
  // must see a reply that is no longer the current one.
  QNetworkReply* const reply = reply_;
  reply_ = nullptr;
  if (reply) {
    reply->abort();
    reply->deleteLater();
  }
}

void Service::check() {
  if (reply_) {
    return;
  }
  status_ = {};
  status_.phase = sc::api::UpdateStatus::Phase::Checking;
  publish();
  sourceIndex_ = 0;
  fetchManifest();
}

void Service::fetchManifest() {
  if (sourceIndex_ >= sources_.size()) {
    fail(QStringLiteral("无法连接更新服务器"));
    return;
  }
  const QUrl url = joinSource(sourceUrl(sourceIndex_), QStringLiteral("latest.json"));
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  reply_ = network_->get(request);
  timeout_->start(kTimeoutMs);
  // Capture the request: abort() re-enters the handler synchronously, and by then
  // reply_ may already be cleared.
  QNetworkReply* const finished = reply_;
  connect(finished, &QNetworkReply::finished, this,
          [this, finished]() { onManifestFinished(finished); });
}

void Service::onManifestFinished(QNetworkReply* reply) {
  timeout_->stop();
  if (reply_ != reply) {
    return;
  }
  reply_ = nullptr;
  reply->deleteLater();

  if (reply->error() != QNetworkReply::NoError) {
    ++sourceIndex_;
    fetchManifest();
    return;
  }

  manifestBytes_ = reply->readAll();

  // Development builds may point at an unsigned local directory; a shipped build
  // must not, because an unsigned manifest is what an attacker would serve.
  if (qEnvironmentVariableIsSet("SUPERCOMPARE_ALLOW_UNSIGNED_FEED")) {
    acceptManifest();
    return;
  }
  fetchSignature();
}

void Service::fetchSignature() {
  const QUrl url = joinSource(sourceUrl(sourceIndex_), QStringLiteral("latest.json.sig"));
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  reply_ = network_->get(request);
  timeout_->start(kTimeoutMs);
  QNetworkReply* const finished = reply_;
  connect(finished, &QNetworkReply::finished, this,
          [this, finished]() { onSignatureFinished(finished); });
}

void Service::onSignatureFinished(QNetworkReply* reply) {
  timeout_->stop();
  if (reply_ != reply) {
    return;
  }
  reply_ = nullptr;
  reply->deleteLater();

  if (reply->error() != QNetworkReply::NoError) {
    fail(QStringLiteral("更新清单没有签名，已拒绝：%1").arg(reply->errorString()));
    return;
  }

  const QByteArray signature =
      QByteArray::fromBase64(reply->readAll().trimmed(), QByteArray::Base64Encoding);
  if (!verifyDetached(manifestBytes_, signature)) {
    fail(QStringLiteral("更新清单签名无效，已拒绝"));
    return;
  }
  acceptManifest();
}

void Service::acceptManifest() {
  QString error;
  const auto manifest = Manifest::parse(manifestBytes_, &error);
  if (!manifest) {
    fail(QStringLiteral("更新清单无效：%1").arg(error));
    return;
  }
  manifest_ = *manifest;
  status_.notes = manifest_.notes;

  const auto kernel = parseVersion(kernelVersion_.toStdString());
  if (!kernel) {
    fail(QStringLiteral("无法识别当前内核版本"));
    return;
  }
  const Artifact* pick = manifest_.interfaceFor(*kernel, manifest_.kernelApi, qtVersion_, toolchain_);
  if (!pick || pick->version <= currentVersion()) {
    status_.phase = sc::api::UpdateStatus::Phase::UpToDate;
    publish();
    return;
  }

  selected_ = *pick;
  status_.version = QString::fromStdString(selected_.version.str());
  status_.downloaded = 0;
  status_.total = selected_.size;
  status_.phase = sc::api::UpdateStatus::Phase::Available;
  publish();
}

void Service::download() {
  if (status_.phase != sc::api::UpdateStatus::Phase::Available || selected_.file.isEmpty()) {
    return;
  }
  startDownload();
}

void Service::startDownload() {
  const QString versionText = QString::fromStdString(selected_.version.str());
  const QString directory = installRoot_ + QStringLiteral("/updates/") + versionText;
  if (!QDir().mkpath(directory)) {
    fail(QStringLiteral("无法创建更新目录"));
    return;
  }

  stagedPath_ = directory + QLatin1Char('/') + selected_.file;
  file_ = new QFile(stagedPath_, this);
  if (!file_->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    fail(QStringLiteral("无法写入更新文件：%1").arg(file_->errorString()));
    file_->deleteLater();
    file_ = nullptr;
    return;
  }

  hash_ = QCryptographicHash(QCryptographicHash::Sha256);
  received_ = 0;
  published_ = 0;
  status_.phase = sc::api::UpdateStatus::Phase::Downloading;
  status_.downloaded = 0;
  publish();

  const QUrl url = joinSource(sourceUrl(sourceIndex_), selected_.file);
  QNetworkRequest request(url);
  request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                       QNetworkRequest::NoLessSafeRedirectPolicy);
  reply_ = network_->get(request);
  timeout_->start(kTimeoutMs);
  QNetworkReply* const current = reply_;
  connect(current, &QNetworkReply::readyRead, this, [this, current]() { onDownloadReadyRead(current); });
  connect(current, &QNetworkReply::finished, this, [this, current]() { onDownloadFinished(current); });
}

void Service::onDownloadReadyRead(QNetworkReply* reply) {
  if (reply_ != reply || !file_) {
    return;
  }
  // A stall timeout, not a total one: a slow but working link must not be killed
  // half way through a 1.3 MB download.
  timeout_->start(kTimeoutMs);
  const QByteArray chunk = reply->readAll();
  if (chunk.isEmpty()) {
    return;
  }
  if (file_->write(chunk) != chunk.size()) {
    abortCurrent();
    fail(QStringLiteral("写入更新文件失败"));
    return;
  }
  hash_.addData(chunk);
  received_ += chunk.size();
  status_.downloaded = received_;
  if (received_ - published_ >= kProgressStep) {
    published_ = received_;
    publish();
  }
}

void Service::onDownloadFinished(QNetworkReply* reply) {
  timeout_->stop();
  if (reply_ != reply) {
    return;
  }
  reply_ = nullptr;
  reply->deleteLater();

  if (file_) {
    file_->close();
    file_->deleteLater();
    file_ = nullptr;
  }

  if (reply->error() != QNetworkReply::NoError) {
    // A source that answered for the manifest can still fail for the artifact
    // (a mirror missing the file, a reset mid-download). Try the next one before
    // giving up, and start over so the hash covers the whole file.
    if (sourceIndex_ + 1 < sources_.size()) {
      ++sourceIndex_;
      startDownload();
      return;
    }
    fail(QStringLiteral("下载失败：%1").arg(reply->errorString()));
    return;
  }

  const QFileInfo info(stagedPath_);
  const QString digest = QString::fromLatin1(hash_.result().toHex());
  if (!info.exists() || info.size() != selected_.size ||
      digest.compare(selected_.sha256, Qt::CaseInsensitive) != 0) {
    QFile::remove(stagedPath_);
    fail(QStringLiteral("下载的文件与清单不一致，已丢弃"));
    return;
  }

  PendingUpdate pending;
  pending.version = selected_.version;
  pending.file = selected_.file;
  pending.sha256 = digest;
  pending.size = selected_.size;
  pending.notes = manifest_.notes;

  QString error;
  if (!writePending(installRoot_, pending, &error)) {
    fail(error);
    return;
  }

  status_.downloaded = received_;
  status_.phase = sc::api::UpdateStatus::Phase::Ready;
  logUpdate(installRoot_, QStringLiteral("staged %1").arg(QString::fromStdString(selected_.version.str())));
  publish();
}

void Service::cancel() {
  if (status_.phase != sc::api::UpdateStatus::Phase::Downloading) {
    return;
  }
  abortCurrent();
  if (file_) {
    file_->close();
    file_->remove();
    file_->deleteLater();
    file_ = nullptr;
  }
  status_.phase = sc::api::UpdateStatus::Phase::Available;
  status_.downloaded = 0;
  publish();
}

}  // namespace sc::updater
