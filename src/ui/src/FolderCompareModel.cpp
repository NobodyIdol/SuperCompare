#include "FolderCompareModel.h"

#include <QDateTime>
#include <QStringList>
#include <QVariant>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string_view>
#include <utility>

#include "supercompare/i18n/language_manager.hpp"
#include "theme.h"

namespace {

constexpr std::size_t kStatusCount = 8;  // number of sc::fs::EntryStatus values

int kindRank(sc::fs::EntryKind kind) {
  // Directories first, mirroring every file manager.
  return kind == sc::fs::EntryKind::Directory ? 0 : 1;
}

/// Case-insensitive (ASCII) byte comparison; equal names compared verbatim so
/// the ordering stays deterministic for names that differ only in case.
bool caseInsensitiveLess(std::string_view a, std::string_view b) {
  const std::size_t shared = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < shared; ++i) {
    const auto ca = static_cast<unsigned char>(a[i]);
    const auto cb = static_cast<unsigned char>(b[i]);
    const int la = std::tolower(ca);
    const int lb = std::tolower(cb);
    if (la != lb) return la < lb;
  }
  if (a.size() != b.size()) return a.size() < b.size();
  return a < b;
}

QColor withAlpha(const QString& hex, float alpha) {
  QColor color = QColor::fromString(hex);
  color.setAlphaF(alpha);
  return color;
}

}  // namespace

FolderCompareModel::FolderCompareModel(QObject* parent) : QAbstractItemModel(parent) {
  refreshThemeColors();

  monoFont_ = QFont();
  monoFont_.setFamilies(QStringList{QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"),
                                    QStringLiteral("Courier New")});
  monoFont_.setStyleHint(QFont::Monospace);
  monoFont_.setPixelSize(sc::ui::tokens::kMonoFontPx);
}

void FolderCompareModel::refreshThemeColors() {
  constexpr auto same = static_cast<std::size_t>(sc::fs::EntryStatus::Same);
  constexpr auto different = static_cast<std::size_t>(sc::fs::EntryStatus::Different);
  constexpr auto newer = static_cast<std::size_t>(sc::fs::EntryStatus::Newer);
  constexpr auto older = static_cast<std::size_t>(sc::fs::EntryStatus::Older);
  constexpr auto leftOnly = static_cast<std::size_t>(sc::fs::EntryStatus::LeftOnly);
  constexpr auto rightOnly = static_cast<std::size_t>(sc::fs::EntryStatus::RightOnly);
  constexpr auto filtered = static_cast<std::size_t>(sc::fs::EntryStatus::Filtered);
  constexpr auto error = static_cast<std::size_t>(sc::fs::EntryStatus::Error);
  static_assert(sc::fs::EntryStatus::Error == static_cast<sc::fs::EntryStatus>(7) &&
                sc::fs::EntryStatus::Same == static_cast<sc::fs::EntryStatus>(0));
  static_assert(kStatusCount == 8);

  // Foreground: an invalid colour means "use the palette default".
  statusFg_[same] = QColor();
  statusFg_[different] = QColor::fromString(sc::ui::tokens::kStatusDifferent);
  statusFg_[newer] = QColor::fromString(sc::ui::tokens::kStatusNewer);
  statusFg_[older] = QColor::fromString(sc::ui::tokens::kStatusOlder);
  statusFg_[leftOnly] = QColor::fromString(sc::ui::tokens::kStatusLeftOnly);
  statusFg_[rightOnly] = QColor::fromString(sc::ui::tokens::kStatusRightOnly);
  statusFg_[filtered] = QColor();
  statusFg_[error] = QColor::fromString(sc::ui::tokens::kStatusError);

  // Background tints; alpha keeps the surrounding tree background visible.
  statusBg_[same] = QColor();
  statusBg_[different] = withAlpha(sc::ui::tokens::kStatusDifferent, 0.14F);
  statusBg_[newer] = withAlpha(sc::ui::tokens::kStatusNewer, 0.12F);
  statusBg_[older] = withAlpha(sc::ui::tokens::kStatusOlder, 0.12F);
  statusBg_[leftOnly] = withAlpha(sc::ui::tokens::kStatusLeftOnly, 0.10F);
  statusBg_[rightOnly] = withAlpha(sc::ui::tokens::kStatusRightOnly, 0.10F);
  statusBg_[filtered] = QColor();
  statusBg_[error] = QColor();

  // Sync column: copies use the accent colour, deletions the "different" red.
  syncCopyFg_ = QColor::fromString(sc::ui::tokens::kAccent);
  syncDeleteFg_ = QColor::fromString(sc::ui::tokens::kStatusDifferent);
}

FolderCompareModel::~FolderCompareModel() = default;

void FolderCompareModel::setResult(std::unique_ptr<sc::fs::ScanResult> result) {
  beginResetModel();
  result_ = std::move(result);
  // A new comparison invalidates every entry index, so the marks go with it.
  const std::size_t size = result_ != nullptr ? result_->size() : 0;
  marks_.assign(size, sc::fs::SyncAction::None);
  markedCount_ = 0;
  rebuildIndex();
  endResetModel();
  emit marksChanged();
}

void FolderCompareModel::clearResult() { setResult(nullptr); }

void FolderCompareModel::setMark(std::uint32_t entryIndex, sc::fs::SyncAction action) {
  if (entryIndex >= marks_.size()) return;
  const sc::fs::SyncAction previous = marks_[entryIndex];
  if (previous == action) return;
  marks_[entryIndex] = action;
  if (previous == sc::fs::SyncAction::None && action != sc::fs::SyncAction::None) {
    ++markedCount_;
  } else if (previous != sc::fs::SyncAction::None && action == sc::fs::SyncAction::None) {
    --markedCount_;
  }
  notifyMarkChanged(entryIndex);
  emit marksChanged();
}

sc::fs::SyncAction FolderCompareModel::markOf(std::uint32_t entryIndex) const {
  if (entryIndex >= marks_.size()) return sc::fs::SyncAction::None;
  return marks_[entryIndex];
}

void FolderCompareModel::clearMarks() {
  if (marks_.empty() || markedCount_ == 0) return;
  std::vector<std::uint32_t> changed;
  changed.reserve(markedCount_);
  for (std::size_t i = 0; i < marks_.size(); ++i) {
    if (marks_[i] == sc::fs::SyncAction::None) continue;
    marks_[i] = sc::fs::SyncAction::None;
    changed.push_back(static_cast<std::uint32_t>(i));
  }
  markedCount_ = 0;
  for (const std::uint32_t entryIndex : changed) notifyMarkChanged(entryIndex);
  emit marksChanged();
}

void FolderCompareModel::setMarks(std::vector<sc::fs::SyncAction> marks) {
  const std::size_t size = result_ != nullptr ? result_->size() : 0;
  marks.resize(size, sc::fs::SyncAction::None);
  const std::size_t previousSize = marks_.size();

  std::vector<std::uint32_t> changed;
  for (std::size_t i = 0; i < size; ++i) {
    const sc::fs::SyncAction previous =
        i < previousSize ? marks_[i] : sc::fs::SyncAction::None;
    if (previous != marks[i]) changed.push_back(static_cast<std::uint32_t>(i));
  }

  marks_ = std::move(marks);
  recountMarks();
  for (const std::uint32_t entryIndex : changed) notifyMarkChanged(entryIndex);
  emit marksChanged();
}

void FolderCompareModel::recountMarks() {
  markedCount_ = 0;
  for (const sc::fs::SyncAction action : marks_) {
    if (action != sc::fs::SyncAction::None) ++markedCount_;
  }
}

QString FolderCompareModel::pathOf(const QModelIndex& index) const {
  if (result_ == nullptr || !index.isValid()) return {};
  return pathOfEntry(entryOf(index));
}

void FolderCompareModel::setShowOnlyDifferences(bool enabled) {
  if (enabled == onlyDifferences_) return;
  onlyDifferences_ = enabled;
  if (!result_) return;
  beginResetModel();
  rebuildIndex();
  endResetModel();
}

std::uint32_t FolderCompareModel::entryOf(const QModelIndex& index) const {
  return static_cast<std::uint32_t>(index.internalId());
}

void FolderCompareModel::rebuildIndex() {
  visParent_.clear();
  visRow_.clear();
  visBeg_.clear();
  visCnt_.clear();
  visChildren_.clear();
  visShown_.clear();
  if (!result_ || result_->empty()) return;

  const sc::fs::ScanResult& res = *result_;
  const auto count = static_cast<std::uint32_t>(res.size());

  // Pass 1, bottom-up: does the entry, or any descendant, differ from the
  // other side? A size warning counts as a difference so that the "⚠" row is
  // never filtered out of the difference-only view.
  std::vector<std::uint8_t> hasDiff(count, 0);
  {
    struct Frame {
      std::uint32_t entry;
      std::uint32_t nextChild;
    };
    std::vector<Frame> stack;
    stack.push_back({0U, 0U});
    while (!stack.empty()) {
      Frame& frame = stack.back();
      const std::uint32_t self = frame.entry;
      const sc::fs::Entry& entry = res.at(self);
      if (frame.nextChild < entry.childCount) {
        const std::uint32_t* children = res.children_begin(entry);
        const std::uint32_t child = children[frame.nextChild++];
        if (child < count) stack.push_back({child, 0U});
        continue;
      }
      const bool differs = entry.status != sc::fs::EntryStatus::Same ||
                           entry.sizeMismatchWarning || hasDiff[self] != 0;
      hasDiff[self] = differs ? 1 : 0;
      stack.pop_back();
      if (!stack.empty()) hasDiff[stack.back().entry] |= hasDiff[self];
    }
  }

  // Pass 2: which entries survive the filter. The root always stays so the
  // visible tree is connected.
  std::vector<std::uint8_t> visible(count, 1);
  if (onlyDifferences_) {
    for (std::uint32_t i = 0; i < count; ++i) visible[i] = hasDiff[i];
    visible[0] = 1;
  }
  visShown_.assign(visible.begin(), visible.end());

  visParent_.assign(count, sc::fs::kInvalidIndex);
  visRow_.assign(count, 0);
  visBeg_.assign(count, 0);
  visCnt_.assign(count, 0);

  // Pass 3: count visible children per entry, then prefix-sum them into ranges.
  std::uint32_t total = 0;
  for (std::uint32_t i = 1; i < count; ++i) {
    if (visible[i] == 0) continue;
    const std::uint32_t parent = res.at(i).parent;
    if (parent == sc::fs::kInvalidIndex || parent >= count) continue;
    ++visBeg_[parent];  // temporarily the child count
    ++total;
  }
  std::uint32_t offset = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint32_t children = visBeg_[i];
    visBeg_[i] = offset;
    offset += children;
  }
  visChildren_.assign(total, sc::fs::kInvalidIndex);

  for (std::uint32_t i = 1; i < count; ++i) {
    if (visible[i] == 0) continue;
    const std::uint32_t parent = res.at(i).parent;
    if (parent == sc::fs::kInvalidIndex || parent >= count) continue;
    const std::uint32_t slot = visBeg_[parent] + visCnt_[parent];
    if (slot >= visChildren_.size()) continue;
    visChildren_[slot] = i;
    visRow_[i] = visCnt_[parent];
    ++visCnt_[parent];
    visParent_[i] = visible[parent] != 0 ? parent : sc::fs::kInvalidIndex;
  }

  // Pass 4: siblings sorted directories-first, then case-insensitively by name.
  // The scan already emits a stable order, but sorting in the model guarantees
  // it regardless of how the core enumerates.
  for (std::uint32_t parent = 0; parent < count; ++parent) {
    const std::uint32_t begin = visBeg_[parent];
    const std::uint32_t children = visCnt_[parent];
    if (children < 2) continue;
    auto first = visChildren_.begin() + static_cast<std::ptrdiff_t>(begin);
    std::sort(first, first + static_cast<std::ptrdiff_t>(children),
              [&res](std::uint32_t a, std::uint32_t b) {
                const sc::fs::Entry& ea = res.at(a);
                const sc::fs::Entry& eb = res.at(b);
                const int ra = kindRank(ea.kind);
                const int rb = kindRank(eb.kind);
                if (ra != rb) return ra < rb;
                return caseInsensitiveLess(res.name_of(ea), res.name_of(eb));
              });
    for (std::uint32_t k = 0; k < children; ++k) {
      visRow_[visChildren_[begin + k]] = k;
    }
  }
}

QModelIndex FolderCompareModel::index(int row, int column, const QModelIndex& parent) const {
  if (!result_ || row < 0 || column < 0 || column >= ColumnCount) return {};
  // Top-level rows are the children of the (invisible) root entry.
  std::uint32_t parentEntry = 0;
  if (parent.isValid()) {
    if (parent.column() != 0) return {};
    parentEntry = entryOf(parent);
  }
  if (parentEntry >= visBeg_.size()) return {};
  if (static_cast<std::uint32_t>(row) >= visCnt_[parentEntry]) return {};
  const std::uint32_t entry = visChildren_[visBeg_[parentEntry] + static_cast<std::uint32_t>(row)];
  if (entry >= result_->size()) return {};
  return createIndex(row, column, static_cast<quintptr>(entry));
}

QModelIndex FolderCompareModel::parent(const QModelIndex& child) const {
  if (!result_ || !child.isValid()) return {};
  const std::uint32_t entry = entryOf(child);
  if (entry >= visParent_.size()) return {};
  const std::uint32_t parent = visParent_[entry];
  // The root (entry 0) and entries whose parent is the root are top-level rows.
  if (parent == sc::fs::kInvalidIndex || parent == 0) return {};
  if (parent >= visRow_.size()) return {};
  return createIndex(static_cast<int>(visRow_[parent]), 0, static_cast<quintptr>(parent));
}

QModelIndex FolderCompareModel::createIndexForEntry(std::uint32_t entryIndex, int column) const {
  if (!result_ || entryIndex == 0 || entryIndex >= result_->size()) return {};
  if (entryIndex >= visShown_.size() || visShown_[entryIndex] == 0) return {};
  if (entryIndex >= visRow_.size() || column < 0 || column >= ColumnCount) return {};

  const std::uint32_t parent = entryIndex < visParent_.size() ? visParent_[entryIndex]
                                                              : sc::fs::kInvalidIndex;
  if (parent != sc::fs::kInvalidIndex && parent != 0) {
    // make sure the ancestor chain is visible as well
    if (parent >= visShown_.size() || visShown_[parent] == 0) return {};
    if (!createIndexForEntry(parent, 0).isValid()) return {};
  }
  return createIndex(static_cast<int>(visRow_[entryIndex]), column,
                     static_cast<quintptr>(entryIndex));
}

void FolderCompareModel::notifyMarkChanged(std::uint32_t entryIndex) {
  const QModelIndex cell = createIndexForEntry(entryIndex, Sync);
  if (!cell.isValid()) return;
  emit dataChanged(cell, cell, {Qt::DisplayRole, Qt::ForegroundRole, Qt::ToolTipRole});
}

int FolderCompareModel::rowCount(const QModelIndex& parent) const {
  if (!result_ || result_->empty()) return 0;
  if (parent.isValid()) {
    if (parent.column() != 0) return 0;
    const std::uint32_t entry = entryOf(parent);
    if (entry >= visCnt_.size()) return 0;
    return static_cast<int>(visCnt_[entry]);
  }
  return static_cast<int>(visCnt_[0]);
}

int FolderCompareModel::columnCount(const QModelIndex& parent) const {
  if (parent.column() > 0) return 0;
  return ColumnCount;
}

QVariant FolderCompareModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || !result_) return {};
  const std::uint32_t entryIndex = entryOf(index);
  if (entryIndex >= result_->size()) return {};
  const sc::fs::Entry& entry = result_->at(entryIndex);
  const int column = index.column();

  switch (role) {
    case Qt::DisplayRole:
      if (column == Sync) return syncText(markOf(entryIndex));
      return displayForColumn(entry, column);
    case Qt::TextAlignmentRole:
      if (column == Status || column == Sync) return static_cast<int>(Qt::AlignCenter);
      if (column == LeftSize || column == RightSize) {
        return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
      }
      return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
    case Qt::ForegroundRole:
      if (column == Sync) {
        const sc::fs::SyncAction action = markOf(entryIndex);
        if (action == sc::fs::SyncAction::CopyToRight ||
            action == sc::fs::SyncAction::CopyToLeft) {
          return QBrush(syncCopyFg_);
        }
        if (action == sc::fs::SyncAction::DeleteLeft ||
            action == sc::fs::SyncAction::DeleteRight) {
          return QBrush(syncDeleteFg_);
        }
        return {};
      }
      return foregroundFor(entry, column);
    case Qt::BackgroundRole:
      return backgroundFor(entry);
    case Qt::FontRole:
      if (column == LeftSize || column == LeftTime || column == RightSize || column == RightTime) {
        return monoFont_;
      }
      return {};
    case Qt::ToolTipRole:
      if (column == Sync) {
        const sc::fs::SyncAction action = markOf(entryIndex);
        if (action != sc::fs::SyncAction::None) return syncToolTip(action);
      }
      return pathOfEntry(entryIndex);
    case Qt::UserRole:
      return static_cast<int>(entry.status);
    default:
      return {};
  }
}

QVariant FolderCompareModel::displayForColumn(const sc::fs::Entry& entry, int column) const {
  const auto nameText = [this, &entry]() -> QString {
    const std::string_view name = result_->name_of(entry);
    if (name.empty()) return {};
    return QString::fromUtf8(name.data(), static_cast<int>(name.size()));
  };
  const auto sizeText = [&entry](std::uint64_t size) -> QString {
    if (entry.kind == sc::fs::EntryKind::Directory) return {};
    return formatSize(size);
  };

  switch (static_cast<Column>(column)) {
    case LeftName:
      return entry.hasL ? nameText() : QString();
    case LeftSize:
      return entry.hasL ? sizeText(entry.sizeL) : QString();
    case LeftTime:
      return entry.hasL ? formatTime(entry.mtimeL) : QString();
    case RightName:
      return entry.hasR ? nameText() : QString();
    case RightSize:
      return entry.hasR ? sizeText(entry.sizeR) : QString();
    case RightTime:
      return entry.hasR ? formatTime(entry.mtimeR) : QString();
    case Status:
      if (entry.status == sc::fs::EntryStatus::Same && entry.sizeMismatchWarning) {
        return QStringLiteral("\u26A0");  // "⚠"
      }
      return statusText(entry.status);
    case Sync:
      // Handled in data(): the glyph depends on the mark, not on the entry.
      break;
    case ColumnCount:
      break;
  }
  return {};
}

QVariant FolderCompareModel::foregroundFor(const sc::fs::Entry& entry, int column) const {
  if (column == Sync) return {};
  if (entry.status == sc::fs::EntryStatus::Same) {
    if (entry.sizeMismatchWarning && column == Status) {
      return QBrush(statusFg_[static_cast<std::size_t>(sc::fs::EntryStatus::Newer)]);
    }
    return {};  // palette default
  }
  const QColor& color = statusFg_[static_cast<std::size_t>(entry.status)];
  if (!color.isValid()) return {};
  return QBrush(color);
}

QVariant FolderCompareModel::backgroundFor(const sc::fs::Entry& entry) const {
  const QColor& color = statusBg_[static_cast<std::size_t>(entry.status)];
  if (!color.isValid()) return {};
  return QBrush(color);
}

QString FolderCompareModel::pathOfEntry(std::uint32_t entryIndex) const {
  if (!result_) return {};
  QStringList parts;
  std::uint32_t entry = entryIndex;
  for (int guard = 0; guard < 512; ++guard) {
    if (entry >= result_->size()) break;
    const sc::fs::Entry& current = result_->at(entry);
    const std::string_view name = result_->name_of(current);
    if (!name.empty()) {
      parts.prepend(QString::fromUtf8(name.data(), static_cast<int>(name.size())));
    }
    if (entry == 0 || current.parent == sc::fs::kInvalidIndex) break;
    entry = current.parent;
  }
  return parts.join(QLatin1Char('/'));
}

QVariant FolderCompareModel::headerData(int section, Qt::Orientation orientation,
                                       int role) const {
  if (orientation != Qt::Horizontal) return {};
  if (role != Qt::DisplayRole && role != Qt::ToolTipRole) return {};
  switch (static_cast<Column>(section)) {
    case LeftName:
      return sc::i18n::t("tree.column.name");
    case LeftSize:
      return sc::i18n::t("tree.column.size");
    case LeftTime:
      return sc::i18n::t("tree.column.modified");
    case RightName:
      return sc::i18n::t("tree.column.name");
    case RightSize:
      return sc::i18n::t("tree.column.size");
    case RightTime:
      return sc::i18n::t("tree.column.modified");
    case Status:
      return sc::i18n::t("tree.column.status");
    case Sync:
      return sc::i18n::t("tree.column.sync");
    case ColumnCount:
      break;
  }
  return {};
}

QString FolderCompareModel::statusText(sc::fs::EntryStatus status) {
  switch (status) {
    case sc::fs::EntryStatus::Same:
      return QStringLiteral("=");
    case sc::fs::EntryStatus::Different:
      return QStringLiteral("\u2260");  // "≠"
    case sc::fs::EntryStatus::Newer:
      return QStringLiteral("\u2191");  // "↑"
    case sc::fs::EntryStatus::Older:
      return QStringLiteral("\u2193");  // "↓"
    case sc::fs::EntryStatus::LeftOnly:
      return QStringLiteral("\u2190");  // "←"
    case sc::fs::EntryStatus::RightOnly:
      return QStringLiteral("\u2192");  // "→"
    case sc::fs::EntryStatus::Filtered:
      return QStringLiteral("\u00B7");  // "·"
    case sc::fs::EntryStatus::Error:
      return QStringLiteral("!");
  }
  return {};
}

QString FolderCompareModel::syncText(sc::fs::SyncAction action) {
  switch (action) {
    case sc::fs::SyncAction::None:
      return {};
    case sc::fs::SyncAction::CopyToRight:
      return QStringLiteral("\u2192");  // "→"
    case sc::fs::SyncAction::CopyToLeft:
      return QStringLiteral("\u2190");  // "←"
    case sc::fs::SyncAction::DeleteLeft:
      return QStringLiteral("\u2715\u2190");  // "✕←"
    case sc::fs::SyncAction::DeleteRight:
      return QStringLiteral("\u2715\u2192");  // "✕→"
  }
  return {};
}

void FolderCompareModel::refreshLanguage() {
  emit headerDataChanged(Qt::Horizontal, 0, static_cast<int>(ColumnCount) - 1);
  // The sync column's tooltip is the only per-cell text that is translated.
  if (!visRow_.empty()) {
    emit dataChanged(index(0, 0), index(rowCount() - 1, static_cast<int>(ColumnCount) - 1));
  }
}

QString FolderCompareModel::syncToolTip(sc::fs::SyncAction action) {
  switch (action) {
    case sc::fs::SyncAction::None:
      return {};
    case sc::fs::SyncAction::CopyToRight:
      return sc::i18n::t("tree.mark.tooltip.copyRight");
    case sc::fs::SyncAction::CopyToLeft:
      return sc::i18n::t("tree.mark.tooltip.copyLeft");
    case sc::fs::SyncAction::DeleteLeft:
      return sc::i18n::t("tree.mark.tooltip.deleteLeft");
    case sc::fs::SyncAction::DeleteRight:
      return sc::i18n::t("tree.mark.tooltip.deleteRight");
  }
  return {};
}

QString FolderCompareModel::formatSize(std::uint64_t bytes) {
  if (bytes < 1024ULL) {
    return QStringLiteral("%1 B").arg(bytes);
  }
  static const char* const kUnits[] = {"B", "KB", "MB", "GB", "TB", "PB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024.0 && unit < 5) {
    value /= 1024.0;
    ++unit;
  }
  return QStringLiteral("%1 %2").arg(QString::number(value, 'f', 1),
                                     QLatin1String(kUnits[unit]));
}

QString FolderCompareModel::formatTime(std::int64_t unixNanos) {
  if (unixNanos == 0) return {};
  const qint64 seconds = static_cast<qint64>(unixNanos / 1000000000LL);
  const QDateTime local = QDateTime::fromSecsSinceEpoch(seconds).toLocalTime();
  return local.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}
