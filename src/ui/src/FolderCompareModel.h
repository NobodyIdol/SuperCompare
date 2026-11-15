#pragma once

#include <QAbstractItemModel>
#include <QBrush>
#include <QColor>
#include <QFont>
#include <QString>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "supercompare/fs/scan_result.hpp"
#include "supercompare/fs/types.hpp"

/// Model shared by the left and the right comparison view.
///
/// One flat model with seven columns is used for both panes so the panes stay
/// row-aligned: column 0..2 describe the left side, 3..5 the right side and 6 is
/// the shared status. A pane simply hides the columns of the other side.
///
/// The model owns the `ScanResult` (it is move-only) and keeps a precomputed
/// view index so row lookup never walks the tree:
///   * `visBeg_/visCnt_/visChildren_` - a filtered child list per entry,
///   * `visParent_/visRow_`           - reverse links used by `parent()`.
/// Both are rebuilt from scratch on every `setResult()` and whenever the
/// "only show differences" filter is toggled.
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
    ColumnCount,
  };

  explicit FolderCompareModel(QObject* parent = nullptr);  ~FolderCompareModel() override;

  FolderCompareModel(const FolderCompareModel&) = delete;
  FolderCompareModel& operator=(const FolderCompareModel&) = delete;

  /// Takes ownership of `result` and rebuilds the view index.
  void setResult(std::unique_ptr<sc::fs::ScanResult> result);
  void clearResult();

  /// Hides every subtree that contains no difference. Rebuilds the view index.
  void setShowOnlyDifferences(bool enabled);
  bool showOnlyDifferences() const noexcept { return onlyDifferences_; }

  bool hasResult() const noexcept { return result_ != nullptr; }
  const sc::fs::ScanResult* result() const noexcept { return result_.get(); }

  QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
  QModelIndex parent(const QModelIndex& child) const override;
  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  int columnCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override;

  /// Status column glyph: "=", "≠", "↑", "↓", "←", "→", "!".
  static QString statusText(sc::fs::EntryStatus status);
  /// `bytes` rendered 1024-based with one decimal, e.g. "1.2 KB" / "48.3 MB".
  static QString formatSize(std::uint64_t bytes);
  /// Local "yyyy-MM-dd HH:mm:ss"; empty for the "unknown" timestamp 0.
  static QString formatTime(std::int64_t unixNanos);

 private:
  std::uint32_t entryOf(const QModelIndex& index) const;
  void rebuildIndex();
  QVariant displayForColumn(const sc::fs::Entry& entry, int column) const;
  QVariant foregroundFor(const sc::fs::Entry& entry, int column) const;
  QVariant backgroundFor(const sc::fs::Entry& entry) const;
  QString pathOfEntry(std::uint32_t entryIndex) const;

  std::unique_ptr<sc::fs::ScanResult> result_;
  bool onlyDifferences_ = false;

  // View index into result_->size(); the root entry (0) itself is never a row,
  // the top-level rows are the visible children of the root.
  std::vector<std::uint32_t> visParent_;
  std::vector<std::uint32_t> visRow_;
  std::vector<std::uint32_t> visBeg_;
  std::vector<std::uint32_t> visCnt_;
  std::vector<std::uint32_t> visChildren_;

  std::array<QColor, 8> statusFg_{};
  std::array<QColor, 8> statusBg_{};
  QFont monoFont_;
};
