#pragma once

#include <QAbstractItemModel>
#include <QBrush>
#include <QColor>
#include <QFont>
#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/sync.hpp"
#include "supercompare/fs/types.hpp"

/// Model shared by the left and the right comparison view.
///
/// One flat model with eight columns is used for both panes so the panes stay
/// row-aligned: column 0..2 describe the left side, 3..5 the right side, 6 is
/// the shared status and 7 holds the per-entry sync mark. A pane simply hides
/// the columns of the other side; the sync column is shown on the left only.
///
/// The model owns the `ScanResult` (it is move-only) and keeps a precomputed
/// view index so row lookup never walks the tree:
///   * `visBeg_/visCnt_/visChildren_` - a filtered child list per entry,
///   * `visParent_/visRow_`           - reverse links used by `parent()`.
/// Both are rebuilt from scratch on every `setResult()` and whenever the
/// "only show differences" filter is toggled.
///
/// Sync marks are tied to entry indices, so they survive filter toggles but are
/// dropped by `setResult()` (a new comparison invalidates the old rows).
class FolderCompareModel final : public QAbstractItemModel {
  Q_OBJECT

 public:
  enum Column {
    LeftName = 0,
    LeftSize,
    LeftTime,
    RightName,
    RightSize,
    RightTime,
    Status,
    Sync,
    ColumnCount,
  };

  explicit FolderCompareModel(QObject* parent = nullptr);
  ~FolderCompareModel() override;

  FolderCompareModel(const FolderCompareModel&) = delete;
  FolderCompareModel& operator=(const FolderCompareModel&) = delete;

  /// Takes ownership of `result` and rebuilds the view index. Clears all marks.
  void setResult(std::unique_ptr<sc::fs::ScanResult> result);
  void clearResult();

  /// Hides every subtree that contains no difference. Rebuilds the view index.
  void setShowOnlyDifferences(bool enabled);
  bool showOnlyDifferences() const noexcept { return onlyDifferences_; }

  /// Re-reads the status colours from the current theme. Called after a theme
  /// switch, because the colours are cached rather than looked up per paint.
  void refreshThemeColors();

  /// Re-queries the column titles and the sync-column tooltips after a language
  /// switch. A model has no widget to receive QEvent::LanguageChange, so the
  /// window that owns it calls this.
  void refreshLanguage();

  bool hasResult() const noexcept { return result_ != nullptr; }
  const sc::fs::ScanResult* result() const noexcept { return result_.get(); }

  /// Path of the entry behind @p index relative to the comparison root, using
  /// '/' separators ("a/b/c.txt"). Empty for an invalid index.
  QString pathOf(const QModelIndex& index) const;

  // --- sync marks ----------------------------------------------------------

  /// Marks one entry. Silently ignored for an out-of-range index.
  void setMark(std::uint32_t entryIndex, sc::fs::SyncAction action);
  /// The mark of one entry; `SyncAction::None` for an unknown index.
  sc::fs::SyncAction markOf(std::uint32_t entryIndex) const;
  /// Resets every mark to `SyncAction::None`.
  void clearMarks();
  /// Number of entries whose mark is not `SyncAction::None`.
  std::size_t markedCount() const noexcept { return markedCount_; }
  /// One mark per entry index, always sized to `result()->size()`.
  const std::vector<sc::fs::SyncAction>& marks() const noexcept { return marks_; }
  /// Replaces the whole mark vector; padded/truncated to the result size.
  void setMarks(std::vector<sc::fs::SyncAction> marks);

  QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
  QModelIndex parent(const QModelIndex& child) const override;
  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;

  /// Status column glyph: "=", "≠", "↑", "↓", "←", "→", "!", "·".
  static QString statusText(sc::fs::EntryStatus status);
  /// Sync column glyph: "→", "←", "✕←", "✕→" or empty.
  static QString syncText(sc::fs::SyncAction action);
  /// Sync column tooltip: "复制到右侧" / "复制到左侧" / "删除左侧" / "删除右侧".
  static QString syncToolTip(sc::fs::SyncAction action);
  /// `bytes` rendered 1024-based with one decimal, e.g. "1.2 KB" / "48.3 MB".
  static QString formatSize(std::uint64_t bytes);
  /// Local "yyyy-MM-dd HH:mm:ss"; empty for the "unknown" timestamp 0.
  static QString formatTime(std::int64_t unixNanos);

 signals:
  /// Emitted whenever the mark set changes, including by `setResult()`.
  void marksChanged();

 private:
  std::uint32_t entryOf(const QModelIndex& index) const;
  void rebuildIndex();
  QVariant displayForColumn(const sc::fs::Entry& entry, int column) const;
  QVariant foregroundFor(const sc::fs::Entry& entry, int column) const;
  QVariant backgroundFor(const sc::fs::Entry& entry) const;
  QString pathOfEntry(std::uint32_t entryIndex) const;

  /// Row index of a visible entry in @p column, or an invalid index when the
  /// entry is hidden by the difference filter (or is the invisible root).
  QModelIndex createIndexForEntry(std::uint32_t entryIndex, int column) const;
  /// Repaints the sync cell of one entry after its mark changed.
  void notifyMarkChanged(std::uint32_t entryIndex);
  /// Recomputes `markedCount_` from `marks_`.
  void recountMarks();

  std::unique_ptr<sc::fs::ScanResult> result_;
  bool onlyDifferences_ = false;

  std::vector<sc::fs::SyncAction> marks_;
  std::size_t markedCount_ = 0;

  // View index into result_->size(); the root entry (0) itself is never a row,
  // the top-level rows are the visible children of the root.
  std::vector<std::uint32_t> visParent_;
  std::vector<std::uint32_t> visRow_;
  std::vector<std::uint32_t> visBeg_;
  std::vector<std::uint32_t> visCnt_;
  std::vector<std::uint32_t> visChildren_;
  std::vector<std::uint8_t> visShown_;

  std::array<QColor, 8> statusFg_{};
  std::array<QColor, 8> statusBg_{};
  QColor syncCopyFg_;
  QColor syncDeleteFg_;
  QFont monoFont_;
};
