#pragma once

#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

namespace sc::ui {

/// One remembered comparison, as stored in `recent.json`.
struct RecentEntry {
  QString left;
  QString right;
  QString mode;          // "fast" | "time" | "content"
  QStringList excludes;  // ignore rules of that comparison
  qint64 lastUsedMs = 0;
};

/// Persists the recent-comparison list as JSON under AppDataLocation.
///
/// The store owns no widgets and no policy: the start page renders entries(),
/// the app controller records sessions. Every mutation saves immediately, so a
/// crash cannot lose the list. A corrupt file is reported once through qWarning
/// and then ignored; load() never writes, so the broken file survives until the
/// next mutation replaces it.
class SessionStore {
 public:
  /// Loads from `filePath`, or from `<AppDataLocation>/recent.json` when empty.
  explicit SessionStore(QString filePath = QString());

  const QVector<RecentEntry>& entries() const { return entries_; }

  /// Upserts by (left, right), case-insensitively, and moves the entry to the
  /// front with the mode and excludes of `entry`. At most 20 entries survive.
  void record(const RecentEntry& entry);
  void removeAt(int index);
  void clear();

  /// Writes the current list. Creates the directory when it does not exist.
  void save() const;
  /// Re-reads the file, discarding a malformed one after a qWarning.
  void load();

  /// Absolute path of the backing file.
  const QString& filePath() const { return filePath_; }

  /// Maximum number of remembered comparisons.
  static constexpr int kMaxEntries = 20;

 private:
  QString filePath_;
  QVector<RecentEntry> entries_;
};

/// `<AppDataLocation>/recent.json`, the default SessionStore file.
QString defaultRecentFilePath();

}  // namespace sc::ui

Q_DECLARE_METATYPE(sc::ui::RecentEntry)
