#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "PathPickerDialog.h"

#include <QAbstractTableModel>
#include <QAction>
#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileInfoList>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointF>
#include <QPushButton>
#include <QResizeEvent>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QVariant>
#include <QVector>

#include <algorithm>
#include <functional>
#include <utility>

#include "supercompare/i18n/language_manager.hpp"
#include "theme.h"

namespace sc::ui {
namespace {

// Item role that carries the folder path of a navigation-pane row.
constexpr int kPathRole = Qt::UserRole + 1;

// Geometry of the breadcrumb, in pixels.
constexpr int kBreadcrumbInset = 8;
constexpr int kBreadcrumbIcon = 16;
constexpr int kBreadcrumbIconGap = 6;
constexpr int kSegmentPadding = 7;
constexpr int kChevronWidth = 14;
constexpr int kSegmentTop = 3;

QColor tokenColor(const QString& token) { return QColor::fromString(token); }

/// `CSV 文件`, `文件`, or `文件夹` for the type column.
QString typeLabel(const QFileInfo& info) {
  if (info.isDir()) return sc::i18n::t("picker.type.folder");
  const QString suffix = info.suffix();
  if (suffix.isEmpty()) return sc::i18n::t("picker.type.file");
  return sc::i18n::t("picker.type.fileExt").arg(suffix.toUpper());
}

QString normalizedPath(const QString& path) {
  return QDir::cleanPath(QDir::fromNativeSeparators(path));
}

Qt::CaseSensitivity pathCaseSensitivity() {
#if defined(Q_OS_WIN)
  return Qt::CaseInsensitive;
#else
  return Qt::CaseSensitive;
#endif
}

bool samePath(const QString& left, const QString& right) {
  return normalizedPath(left).compare(normalizedPath(right), pathCaseSensitivity()) == 0;
}

/// Explorer's size column: `12 KB`, `3.4 MB`, or `512 字节`.
QString formatSize(qint64 bytes) {
  if (bytes < 0) return QString();
  if (bytes < 1024) return sc::i18n::t("picker.size.bytes").arg(bytes);
  static const char* const units[] = {"KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = -1;
  while (value >= 1024.0 && unit + 1 < 4) {
    value /= 1024.0;
    ++unit;
  }
  const int precision = value < 10.0 ? 2 : 1;
  return QStringLiteral("%1 %2")
      .arg(QString::number(value, 'f', precision), QLatin1String(units[unit]));
}

/// `本地磁盘 (C:)`, `Windows (D:)`, or the root itself when it has no name.
QString driveText(const QStorageInfo& storage) {
  const QString rootPath = storage.rootPath();
  QString root = QDir::toNativeSeparators(rootPath);
  while (root.size() > 1 && (root.endsWith(QLatin1Char('\\')) || root.endsWith(QLatin1Char('/')))) {
    root.chop(1);
  }

  QString name;
#if defined(_WIN32)
  // QStorageInfo::displayName() is not reliable for volumes without a label on
  // Windows, so ask the shell API for the label and the drive type that
  // Explorer uses.
  const QString nativeRoot = QDir::toNativeSeparators(rootPath);
  const auto* native = reinterpret_cast<LPCWSTR>(nativeRoot.utf16());
  const UINT driveType = GetDriveTypeW(native);
  QString typeName;
  switch (driveType) {
    case DRIVE_REMOVABLE:
      typeName = sc::i18n::t("picker.drive.removable");
      break;
    case DRIVE_FIXED:
      typeName = sc::i18n::t("picker.drive.local");
      break;
    case DRIVE_REMOTE:
      typeName = sc::i18n::t("picker.drive.network");
      break;
    case DRIVE_CDROM:
      typeName = sc::i18n::t("picker.drive.optical");
      break;
    case DRIVE_RAMDISK:
      typeName = sc::i18n::t("picker.drive.ram");
      break;
    default:
      typeName = sc::i18n::t("picker.drive.disk");
      break;
  }
  wchar_t label[256] = {};
  // Do not probe a network share here: GetVolumeInformation can block for
  // seconds when the server is away, and the type name is enough for it.
  if (driveType != DRIVE_REMOTE &&
      GetVolumeInformationW(native, label, 256, nullptr, nullptr, nullptr, nullptr, 0) != 0) {
    name = QString::fromWCharArray(label).trimmed();
  }
  if (name.isEmpty()) name = typeName;
#else
  name = storage.displayName().trimmed();
  if (name.isEmpty() || name == root) name = sc::i18n::t("picker.drive.disk");
#endif

  if (root.isEmpty()) return name;
  return QStringLiteral("%1 (%2)").arg(name, root);
}

struct QuickAccessEntry {
  QString label;
  QString path;
};

QVector<QuickAccessEntry> quickAccessEntries() {
  QVector<QuickAccessEntry> entries;
  const auto add = [&entries](const QString& label, QStandardPaths::StandardLocation location) {
    const QString path = QStandardPaths::writableLocation(location);
    if (!path.isEmpty() && QDir(path).exists()) entries.append({label, path});
  };
  add(sc::i18n::t("picker.quick.home"), QStandardPaths::HomeLocation);
  add(sc::i18n::t("picker.quick.desktop"), QStandardPaths::DesktopLocation);
  add(sc::i18n::t("picker.quick.downloads"), QStandardPaths::DownloadLocation);
  add(sc::i18n::t("picker.quick.documents"), QStandardPaths::DocumentsLocation);
  add(sc::i18n::t("picker.quick.pictures"), QStandardPaths::PicturesLocation);
  add(sc::i18n::t("picker.quick.music"), QStandardPaths::MusicLocation);
  add(sc::i18n::t("picker.quick.videos"), QStandardPaths::MoviesLocation);
  return entries;
}

/// Explorer's magnifier, painted in the theme's dim text colour.
QIcon searchIcon() {
  QPixmap pixmap(16, 16);
  pixmap.fill(Qt::transparent);
  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(tokenColor(tokens::kTextDim), 1.6));
  painter.setBrush(Qt::NoBrush);
  painter.drawEllipse(QPointF(6.8, 6.8), 4.2, 4.2);
  painter.drawLine(QPointF(10.0, 10.0), QPointF(13.2, 13.2));
  return QIcon(pixmap);
}

/// Explorer's details rows are airier than the list default.
class RowHeightDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(std::max(size.height(), option.fontMetrics.height() + 10));
    return size;
  }
};

}  // namespace

/// Flat, folders-first list of the current folder, shown in a details view.
/// Sorting and the name filter live in the model: the details view only asks
/// for a column and an order, and the selection is restored by the dialog after
/// each reset.
class PathPickerDialog::EntryModel final : public QAbstractTableModel {
 public:
  explicit EntryModel(PathKind kind, QObject* parent = nullptr)
      : QAbstractTableModel(parent), kind_(kind) {
    collator_.setNumericMode(true);
    collator_.setCaseSensitivity(Qt::CaseInsensitive);
  }

  void setDirectory(const QString& directory) {
    directory_ = directory;
    reload();
  }

  void refresh() { reload(); }

  void setNameFilter(const QString& text) {
    const QString trimmed = text.trimmed();
    if (nameFilter_ == trimmed) return;
    nameFilter_ = trimmed;
    applyView();
  }

  bool hasNameFilter() const { return !nameFilter_.isEmpty(); }

  int totalCount() const { return static_cast<int>(allEntries_.size()); }

  int rowCount(const QModelIndex& parent = QModelIndex()) const override {
    return parent.isValid() ? 0 : static_cast<int>(entries_.size());
  }

  int columnCount(const QModelIndex& parent = QModelIndex()) const override {
    return parent.isValid() ? 0 : 4;
  }

  QVariant data(const QModelIndex& index, int role) const override {
    if (!index.isValid() || index.row() < 0 || index.row() >= entries_.size()) {
      return QVariant();
    }
    const QFileInfo& info = entries_.at(index.row());
    switch (role) {
      case Qt::DisplayRole:
        switch (index.column()) {
          case 0:
            return info.fileName();
          case 1:
            return info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
          case 2:
            return typeLabel(info);
          case 3:
            return info.isDir() ? QString() : formatSize(info.size());
          default:
            break;
        }
        break;
      case Qt::DecorationRole:
        if (index.column() == 0) return iconFor(info);
        break;
      case Qt::ToolTipRole:
        return QDir::toNativeSeparators(info.absoluteFilePath());
      case Qt::TextAlignmentRole:
        return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
      default:
        break;
    }
    return QVariant();
  }

  QVariant headerData(int section, Qt::Orientation orientation,
                      int role = Qt::DisplayRole) const override {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
    switch (section) {
      case 0:
        return sc::i18n::t("picker.column.name");
      case 1:
        return sc::i18n::t("picker.column.date");
      case 2:
        return sc::i18n::t("picker.column.type");
      case 3:
        return sc::i18n::t("picker.column.size");
      default:
        return QVariant();
    }
  }

  void sort(int column, Qt::SortOrder order) override {
    if (column < 0 || column >= 4) return;
    if (sortColumn_ == column && sortOrder_ == order) return;
    sortColumn_ = column;
    sortOrder_ = order;
    applyView();
  }

  QString pathAt(int row) const {
    if (row < 0 || row >= entries_.size()) return QString();
    return entries_.at(row).absoluteFilePath();
  }

  int rowOfPath(const QString& path) const {
    const QString wanted = normalizedPath(path);
    for (int row = 0; row < entries_.size(); ++row) {
      if (normalizedPath(entries_.at(row).absoluteFilePath())
              .compare(wanted, pathCaseSensitivity()) == 0) {
        return row;
      }
    }
    return -1;
  }

 private:
  void reload() {
    // A folder-only step hides files entirely; a file step keeps folders so the
    // user can still navigate into them, but the dialog refuses to confirm one.
    const QDir::Filters filters =
        kind_ == PathKind::Directory
            ? QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives
            : QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Drives;
    allEntries_ = QDir(directory_).entryInfoList(filters, QDir::NoSort);
    applyView();
  }

  void applyView() {
    beginResetModel();
    entries_.clear();
    for (const QFileInfo& info : allEntries_) {
      if (!nameFilter_.isEmpty() &&
          !info.fileName().contains(nameFilter_, Qt::CaseInsensitive)) {
        continue;
      }
      entries_.append(info);
    }
    std::stable_sort(entries_.begin(), entries_.end(),
                     [this](const QFileInfo& left, const QFileInfo& right) {
                       return lessThan(left, right);
                     });
    endResetModel();
  }

  bool lessThan(const QFileInfo& left, const QFileInfo& right) const {
    // Explorer keeps folders above files whatever the column or direction.
    if (left.isDir() != right.isDir()) return left.isDir();

    int result = 0;
    switch (sortColumn_) {
      case 1: {
        const QDateTime leftTime = left.lastModified();
        const QDateTime rightTime = right.lastModified();
        result = leftTime < rightTime ? -1 : (leftTime > rightTime ? 1 : 0);
        break;
      }
      case 2:
        result = typeLabel(left).compare(typeLabel(right), Qt::CaseInsensitive);
        break;
      case 3:
        result = left.size() < right.size() ? -1 : (left.size() > right.size() ? 1 : 0);
        break;
      default:
        result = collator_.compare(left.fileName(), right.fileName());
        break;
    }
    if (result == 0 && sortColumn_ != 0) {
      result = collator_.compare(left.fileName(), right.fileName());
    }
    if (result == 0) return false;
    return sortOrder_ == Qt::AscendingOrder ? result < 0 : result > 0;
  }

  /// Icons are cached by folder/suffix: loading a shell icon per row would make
  /// a folder with a few thousand files noticeably slow to open.
  QIcon iconFor(const QFileInfo& info) const {
    const QString key = info.isDir() ? QStringLiteral("<dir>") : info.suffix().toLower();
    const auto cached = icons_.constFind(key);
    if (cached != icons_.constEnd()) return cached.value();
    const QIcon icon = provider_.icon(info);
    icons_.insert(key, icon);
    return icon;
  }

  QString directory_;
  PathKind kind_;
  QFileInfoList allEntries_;
  QFileInfoList entries_;
  QString nameFilter_;
  int sortColumn_ = 0;
  Qt::SortOrder sortOrder_ = Qt::AscendingOrder;
  QCollator collator_;
  QFileIconProvider provider_;
  mutable QHash<QString, QIcon> icons_;
};

/// Details view that writes Explorer's `此文件夹为空` message over an empty list.
class PathPickerDialog::EntryTreeView final : public QTreeView {
 public:
  explicit EntryTreeView(QWidget* parent = nullptr)
      : QTreeView(parent), emptyText_(sc::i18n::t("picker.empty")) {}

  void setEmptyText(const QString& text) {
    if (emptyText_ == text) return;
    emptyText_ = text;
    viewport()->update();
  }

 protected:
  void paintEvent(QPaintEvent* event) override {
    QTreeView::paintEvent(event);
    if (model() == nullptr || model()->rowCount() != 0) return;
    QPainter painter(viewport());
    painter.setPen(tokenColor(tokens::kTextDim));
    painter.drawText(viewport()->rect(), Qt::AlignCenter, emptyText_);
  }

 private:
  QString emptyText_;
};

/// A single-line label that elides its text instead of widening the layout.
class PathPickerDialog::ElidedLabel final : public QLabel {
 public:
  explicit ElidedLabel(Qt::TextElideMode mode, QWidget* parent = nullptr)
      : QLabel(parent), mode_(mode) {
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setMinimumWidth(0);
  }

  void setFullText(const QString& text) {
    fullText_ = text;
    setToolTip(text);
    updateElided();
  }

 private:
  void updateElided() {
    const QFontMetrics metrics(font());
    QLabel::setText(metrics.elidedText(fullText_, mode_, std::max(1, width())));
  }

  void resizeEvent(QResizeEvent* event) override {
    QLabel::resizeEvent(event);
    updateElided();
  }

  void changeEvent(QEvent* event) override {
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange) updateElided();
  }

  QString fullText_;
  Qt::TextElideMode mode_;
};

/// Explorer's address bar: the path as clickable segments, with a typed-path
/// editor that appears when the empty area is clicked or Ctrl+L is pressed.
class PathPickerDialog::BreadcrumbBar final : public QWidget {
 public:
  explicit BreadcrumbBar(QWidget* parent = nullptr) : QWidget(parent) {
    setObjectName(QStringLiteral("pathPickerAddress"));
    setFixedHeight(30);
    setMinimumWidth(120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setCursor(Qt::IBeamCursor);

    edit_ = new QLineEdit(this);
    edit_->setObjectName(QStringLiteral("pathPickerAddressEdit"));
    edit_->setStyleSheet(
        QStringLiteral("QLineEdit#pathPickerAddressEdit { background: transparent; border: none; "
                       "padding: 0 2px; }"));
    edit_->setVisible(false);
    edit_->installEventFilter(this);
    connect(edit_, &QLineEdit::returnPressed, this, [this]() { commitEdit(); });
  }

  void setPath(const QString& path) {
    path_ = QDir::cleanPath(QDir::fromNativeSeparators(path));
    icon_ = QFileIconProvider().icon(QFileInfo(path_));
    hovered_ = -1;
    if (edit_->isVisible()) edit_->hide();
    relayout();
    update();
  }

  void beginEdit() {
    if (edit_->isVisible() || path_.isEmpty()) return;
    edit_->setGeometry(editGeometry());
    edit_->setText(QDir::toNativeSeparators(path_));
    edit_->show();
    edit_->selectAll();
    update();
    edit_->setFocus(Qt::ShortcutFocusReason);
  }

  bool isEditing() const { return edit_->isVisible(); }

  void setNavigateCallback(std::function<void(const QString&)> callback) {
    onNavigate = std::move(callback);
  }
  void setPathEnteredCallback(std::function<bool(const QString&)> callback) {
    onPathEntered = std::move(callback);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool active = hasFocus() || edit_->isVisible();
    painter.setPen(QPen(tokenColor(active ? tokens::kAccent : tokens::kBorder), 1));
    painter.setBrush(tokenColor(tokens::kSurface));
    painter.drawRoundedRect(frame, tokens::kRadius, tokens::kRadius);
    painter.setRenderHint(QPainter::Antialiasing, false);

    const QRect content = rect().adjusted(kBreadcrumbInset, 0, -kBreadcrumbInset, 0);
    if (!icon_.isNull()) {
      const QRect iconRect(content.left(),
                           content.top() + (content.height() - kBreadcrumbIcon) / 2,
                           kBreadcrumbIcon, kBreadcrumbIcon);
      icon_.paint(&painter, iconRect, Qt::AlignCenter, QIcon::Normal);
    }
    if (edit_->isVisible()) return;

    painter.setClipRect(rect().adjusted(1, 1, -1, -1));
    for (int i = 0; i < segments_.size(); ++i) {
      const Segment& segment = segments_.at(i);
      if (segment.rect.isEmpty()) continue;
      if (i == hovered_) {
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(tokenColor(tokens::kSurfaceHover));
        painter.drawRoundedRect(segment.rect, 4, 4);
        painter.setRenderHint(QPainter::Antialiasing, false);
      }
      painter.setPen(tokenColor(tokens::kText));
      painter.drawText(segment.rect.adjusted(kSegmentPadding, 0, -kSegmentPadding, 0),
                       Qt::AlignLeft | Qt::AlignVCenter, segment.text);
      if (i + 1 < segments_.size()) {
        const QRect chevron(segment.rect.right() + 1, segment.rect.top(), kChevronWidth,
                            segment.rect.height());
        painter.setPen(tokenColor(tokens::kTextDim));
        painter.drawText(chevron, Qt::AlignCenter, QStringLiteral("›"));
      }
    }
  }

  void resizeEvent(QResizeEvent* event) override {
    QWidget::resizeEvent(event);
    if (edit_->isVisible()) edit_->setGeometry(editGeometry());
    relayout();
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton || edit_->isVisible()) {
      QWidget::mousePressEvent(event);
      return;
    }
    for (const Segment& segment : segments_) {
      if (!segment.rect.contains(event->pos())) continue;
      if (segment.ellipsis) {
        showHiddenMenu(segment);
      } else if (onNavigate) {
        onNavigate(segment.path);
      }
      return;
    }
    beginEdit();
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (edit_->isVisible()) return;
    int hovered = -1;
    for (int i = 0; i < segments_.size(); ++i) {
      if (segments_.at(i).rect.contains(event->pos())) {
        hovered = i;
        break;
      }
    }
    setCursor(hovered >= 0 ? Qt::PointingHandCursor : Qt::IBeamCursor);
    if (hovered_ != hovered) {
      hovered_ = hovered;
      update();
    }
  }

  void leaveEvent(QEvent* event) override {
    QWidget::leaveEvent(event);
    if (hovered_ != -1) {
      hovered_ = -1;
      update();
    }
  }

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == edit_) {
      if (event->type() == QEvent::KeyPress &&
          static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        abortEdit();
        return true;
      }
      if (event->type() == QEvent::FocusOut) cancelEdit();
    }
    return QWidget::eventFilter(watched, event);
  }

  void keyPressEvent(QKeyEvent* event) override {
    if ((event->modifiers() & Qt::ControlModifier) != 0 &&
        event->key() == Qt::Key_L) {
      beginEdit();
      event->accept();
      return;
    }
    QWidget::keyPressEvent(event);
  }

 private:
  struct Part {
    QString text;
    QString path;
  };
  struct Segment {
    QString text;
    QString path;
    QRect rect;
    bool ellipsis = false;
    QVector<Part> hidden;
  };

  static QVector<Part> splitPath(const QString& path) {
    QVector<Part> parts;
    const QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(path));
    if (normalized.isEmpty()) return parts;

#if defined(Q_OS_WIN)
    if (normalized.size() >= 2 && normalized.at(1) == QLatin1Char(':')) {
      const QString root = normalized.left(2) + QLatin1Char('/');
      parts.append({normalized.left(2), root});
      QString current = root;
      const QStringList rest = normalized.mid(3).split(QLatin1Char('/'), Qt::SkipEmptyParts);
      for (const QString& name : rest) {
        current += name;
        parts.append({name, current});
        current += QLatin1Char('/');
      }
      return parts;
    }
#endif

    if (normalized.startsWith(QLatin1String("//"))) {
      const QStringList rest = normalized.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
      if (rest.size() >= 2) {
        QString current = QStringLiteral("//%1/%2/").arg(rest.at(0), rest.at(1));
        parts.append({QStringLiteral("%1/%2").arg(rest.at(0), rest.at(1)), current});
        for (int i = 2; i < rest.size(); ++i) {
          current += rest.at(i);
          parts.append({rest.at(i), current});
          current += QLatin1Char('/');
        }
        return parts;
      }
    }

    parts.append({QStringLiteral("/"), QStringLiteral("/")});
    QString current = QStringLiteral("/");
    const QStringList rest = normalized.mid(1).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& name : rest) {
      current += name;
      parts.append({name, current});
      current += QLatin1Char('/');
    }
    return parts;
  }

  int segmentWidth(const QString& text) const {
    return fontMetrics().horizontalAdvance(text) + 2 * kSegmentPadding;
  }

  QRect editGeometry() const {
    return rect().adjusted(kBreadcrumbInset + kBreadcrumbIcon + kBreadcrumbIconGap, 3,
                           -kBreadcrumbInset, -3);
  }

  void relayout() {
    segments_.clear();
    const QVector<Part> parts = splitPath(path_);
    if (parts.isEmpty()) return;

    const int startX = kBreadcrumbInset + kBreadcrumbIcon + kBreadcrumbIconGap;
    const int available = width() - startX - kBreadcrumbInset;
    if (available < 24) return;

    QVector<int> widths;
    widths.reserve(parts.size());
    for (const Part& part : parts) widths.append(segmentWidth(part.text));

    int total = kChevronWidth * (parts.size() - 1);
    for (int width : widths) total += width;

    QVector<Segment> visible;
    if (total <= available) {
      for (const Part& part : parts) {
        visible.append({part.text, part.path, QRect(), false, {}});
      }
    } else if (parts.size() <= 2) {
      // Nothing to collapse: shorten the last name instead.
      visible.append({parts.first().text, parts.first().path, QRect(), false, {}});
      if (parts.size() == 2) {
        const int budget =
            available - widths.first() - kChevronWidth - 2 * kSegmentPadding;
        const QString text = fontMetrics().elidedText(parts.last().text, Qt::ElideRight,
                                                      std::max(8, budget));
        visible.append({text, parts.last().path, QRect(), false, {}});
      }
    } else {
      const int ellipsisWidth = segmentWidth(QStringLiteral("…"));
      const auto fits = [&](int tailStart) {
        int used = widths.first() + ellipsisWidth + 2 * kChevronWidth;
        for (int i = tailStart; i < widths.size(); ++i) used += widths.at(i);
        used += kChevronWidth * (widths.size() - 1 - tailStart);
        return used <= available;
      };

      int tailStart = parts.size() - 1;
      while (tailStart > 1 && fits(tailStart - 1)) --tailStart;

      QVector<Part> hidden;
      for (int i = 1; i < tailStart; ++i) hidden.append(parts.at(i));
      visible.append({parts.first().text, parts.first().path, QRect(), false, {}});
      visible.append({QStringLiteral("…"), QString(), QRect(), true, hidden});
      for (int i = tailStart; i < parts.size(); ++i) {
        visible.append({parts.at(i).text, parts.at(i).path, QRect(), false, {}});
      }

      // Even first + … + last can be too wide for a very narrow bar.
      int used = kChevronWidth * (visible.size() - 1);
      for (const Segment& segment : visible) used += segmentWidth(segment.text);
      if (used > available) {
        const int last = visible.size() - 1;
        used -= segmentWidth(visible.last().text);
        const int budget = available - used - 2 * kSegmentPadding;
        const QString text = fontMetrics().elidedText(parts.last().text, Qt::ElideRight,
                                                      std::max(8, budget));
        visible[last].text = text;
      }
    }

    int x = startX;
    for (int i = 0; i < visible.size(); ++i) {
      const int width = segmentWidth(visible.at(i).text);
      visible[i].rect = QRect(x, kSegmentTop, width, height() - 2 * kSegmentTop);
      x += width;
      if (i + 1 < visible.size()) x += kChevronWidth;
    }
    segments_ = visible;
  }

  void commitEdit() {
    const QString text = edit_->text().trimmed();
    if (text.isEmpty()) {
      abortEdit();
      return;
    }
    if (onPathEntered && !onPathEntered(text)) {
      edit_->setFocus(Qt::OtherFocusReason);
      return;
    }
    edit_->hide();
    update();
  }

  void cancelEdit() {
    if (!edit_->isVisible()) return;
    edit_->hide();
    update();
  }

  void abortEdit() {
    if (!edit_->isVisible()) return;
    edit_->hide();
    setFocus(Qt::OtherFocusReason);
    update();
  }

  void showHiddenMenu(const Segment& segment) {
    if (segment.hidden.isEmpty()) return;
    QMenu menu(this);
    for (const Part& part : segment.hidden) {
      QAction* action = menu.addAction(part.text);
      action->setData(part.path);
    }
    QAction* chosen = menu.exec(mapToGlobal(segment.rect.bottomLeft()));
    if (chosen != nullptr && onNavigate) onNavigate(chosen->data().toString());
  }

  QString path_;
  QIcon icon_;
  QVector<Segment> segments_;
  int hovered_ = -1;
  QLineEdit* edit_ = nullptr;
  std::function<void(const QString&)> onNavigate;
  std::function<bool(const QString&)> onPathEntered;
};

PathPickerDialog::PathPickerDialog(const QString& title, const QString& hint,
                                   const QString& startPath, PathKind kind, QWidget* parent)
    : QDialog(parent), kind_(kind) {
  setObjectName(QStringLiteral("pathPickerDialog"));
  setWindowTitle(title);
  setModal(true);
  resize(940, 620);
  setMinimumSize(720, 480);

  model_ = new EntryModel(kind, this);
  buildUi(hint);

  connect(model_, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
    pendingSelection_ = selectionPath_;
  });
  connect(model_, &QAbstractItemModel::modelReset, this,
          &PathPickerDialog::handleModelReset);

  const QFileInfo start(startPath);
  QString startDirectory;
  if (start.isDir()) {
    startDirectory = start.absoluteFilePath();
  } else if (start.isFile()) {
    startDirectory = start.absolutePath();
  } else {
    startDirectory = QDir::homePath();
  }
  if (!navigateTo(startDirectory, true)) {
    navigateTo(QDir::rootPath(), true);
  }
  tree_->setFocus();
}

void PathPickerDialog::buildUi(const QString& hint) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  outer->addWidget(buildHeader(hint));

  auto* separator = new QFrame(this);
  separator->setObjectName(QStringLiteral("pathPickerSeparator"));
  separator->setFixedHeight(1);
  separator->setStyleSheet(
      QStringLiteral("background: %1; border: none;").arg(tokens::kBorder));
  outer->addWidget(separator);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  splitter_->setObjectName(QStringLiteral("pathPickerSplitter"));
  splitter_->setHandleWidth(5);
  splitter_->setChildrenCollapsible(false);
  splitter_->addWidget(buildNavigationPane());
  splitter_->addWidget(buildDetailsView());
  splitter_->setStretchFactor(0, 0);
  splitter_->setStretchFactor(1, 1);
  splitter_->setSizes({210, 730});
  splitter_->setStyleSheet(
      QStringLiteral("QSplitter#pathPickerSplitter::handle { background: transparent; }"
                     "QSplitter#pathPickerSplitter::handle:horizontal { width: 5px; margin: 0; "
                     "border: none; border-left: 1px solid %1; }")
          .arg(tokens::kBorder));
  outer->addWidget(splitter_, 1);

  outer->addWidget(buildStatusBar());
}

QWidget* PathPickerDialog::buildHeader(const QString& hint) {
  auto* header = new QWidget(this);
  auto* layout = new QVBoxLayout(header);
  layout->setContentsMargins(10, 8, 10, 6);
  layout->setSpacing(4);

  const auto makeNavButton = [this, header](const QString& objectName, const QString& glyph,
                                             const QString& tooltip) {
    auto* button = new QToolButton(header);
    button->setObjectName(objectName);
    button->setText(glyph);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QFont font = button->font();
    font.setPixelSize(17);
    button->setFont(font);
    button->setAutoRaise(true);
    button->setFixedSize(30, 28);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    return button;
  };

  auto* navRow = new QHBoxLayout();
  navRow->setSpacing(3);

  backButton_ = makeNavButton(QStringLiteral("pathPickerBack"), QStringLiteral("←"),
                              sc::i18n::t("picker.toolbar.back"));
  forwardButton_ = makeNavButton(QStringLiteral("pathPickerForward"), QStringLiteral("→"),
                                 sc::i18n::t("picker.toolbar.forward"));
  upButton_ = makeNavButton(QStringLiteral("pathPickerUp"), QStringLiteral("↑"),
                            sc::i18n::t("picker.toolbar.up"));
  navRow->addWidget(backButton_);
  navRow->addWidget(forwardButton_);
  navRow->addWidget(upButton_);
  navRow->addSpacing(6);

  breadcrumb_ = new BreadcrumbBar(header);
  navRow->addWidget(breadcrumb_, 1);
  navRow->addSpacing(8);

  searchEdit_ = new QLineEdit(header);
  searchEdit_->setObjectName(QStringLiteral("pathPickerSearch"));
  searchEdit_->setPlaceholderText(sc::i18n::t("picker.search.placeholder"));
  searchEdit_->setClearButtonEnabled(true);
  searchEdit_->setFixedWidth(210);
  searchEdit_->setToolTip(sc::i18n::t("picker.search.tooltip"));
  searchEdit_->addAction(searchIcon(), QLineEdit::LeadingPosition);
  navRow->addWidget(searchEdit_);
  layout->addLayout(navRow);

  auto* commandRow = new QHBoxLayout();
  commandRow->setSpacing(4);

  const auto makeCommandButton = [this, header](const QString& objectName, const QString& text,
                                                 QStyle::StandardPixmap icon,
                                                 const QString& tooltip) {
    auto* button = new QToolButton(header);
    button->setObjectName(objectName);
    button->setText(text);
    button->setIcon(style()->standardIcon(icon));
    button->setIconSize(QSize(16, 16));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setAutoRaise(true);
    button->setToolTip(tooltip);
    button->setCursor(Qt::PointingHandCursor);
    return button;
  };

  auto* newFolderButton =
      makeCommandButton(QStringLiteral("pathPickerNewFolder"), sc::i18n::t("picker.newFolder"),
                        QStyle::SP_FileDialogNewFolder,
                        sc::i18n::t("picker.newFolder.tooltip"));
  auto* refreshButton = makeCommandButton(QStringLiteral("pathPickerRefresh"),
                                          sc::i18n::t("picker.refresh"), QStyle::SP_BrowserReload,
                                          sc::i18n::t("picker.refresh.tooltip"));
  commandRow->addWidget(newFolderButton);
  commandRow->addWidget(refreshButton);
  commandRow->addSpacing(10);

  hintLabel_ = new ElidedLabel(Qt::ElideRight, header);
  hintLabel_->setObjectName(QStringLiteral("pathPickerHint"));
  hintLabel_->setProperty("dim", true);
  hintLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  QFont hintFont = hintLabel_->font();
  hintFont.setPixelSize(12);
  hintLabel_->setFont(hintFont);
  hintLabel_->setFullText(hint);
  commandRow->addWidget(hintLabel_, 1);
  layout->addLayout(commandRow);

  connect(backButton_, &QToolButton::clicked, this, &PathPickerDialog::goBack);
  connect(forwardButton_, &QToolButton::clicked, this, &PathPickerDialog::goForward);
  connect(upButton_, &QToolButton::clicked, this, &PathPickerDialog::goUp);
  connect(newFolderButton, &QToolButton::clicked, this, &PathPickerDialog::createFolder);
  connect(refreshButton, &QToolButton::clicked, this, &PathPickerDialog::refresh);
  connect(searchEdit_, &QLineEdit::textChanged, this, &PathPickerDialog::applySearchFilter);

  breadcrumb_->setNavigateCallback([this](const QString& path) { navigateTo(path, true); });
  breadcrumb_->setPathEnteredCallback([this](const QString& text) {
    const bool handled = commitTypedPath(text);
    if (handled) tree_->setFocus();
    return handled;
  });

  const auto addShortcut = [this](const QString& sequence, void (PathPickerDialog::*slot)()) {
    auto* shortcut = new QShortcut(QKeySequence(sequence), this);
    connect(shortcut, &QShortcut::activated, this, slot);
  };
  addShortcut(QStringLiteral("Alt+Left"), &PathPickerDialog::goBack);
  addShortcut(QStringLiteral("Alt+Right"), &PathPickerDialog::goForward);
  addShortcut(QStringLiteral("Alt+Up"), &PathPickerDialog::goUp);
  addShortcut(QStringLiteral("F5"), &PathPickerDialog::refresh);
  auto* editShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+L")), this);
  connect(editShortcut, &QShortcut::activated, this, [this]() { breadcrumb_->beginEdit(); });

  return header;
}

QWidget* PathPickerDialog::buildNavigationPane() {
  navTree_ = new QTreeWidget(this);
  navTree_->setObjectName(QStringLiteral("pathPickerNav"));
  navTree_->setHeaderHidden(true);
  navTree_->setFrameShape(QFrame::NoFrame);
  navTree_->setRootIsDecorated(true);
  navTree_->setIndentation(14);
  navTree_->setIconSize(QSize(16, 16));
  navTree_->setUniformRowHeights(true);
  navTree_->setExpandsOnDoubleClick(false);
  navTree_->setSelectionMode(QAbstractItemView::SingleSelection);
  navTree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  navTree_->setMinimumWidth(150);
  navTree_->setMaximumWidth(340);
  navTree_->setStyleSheet(
      QStringLiteral(
          "QTreeView#pathPickerNav { background: %1; border: none; border-radius: 0; "
          "padding: 6px 4px; outline: none; }"
          "QTreeView#pathPickerNav::item { min-height: 26px; border-radius: 4px; "
          "padding-left: 4px; }"
          "QTreeView#pathPickerNav::item:hover { background: %2; }"
          "QTreeView#pathPickerNav::item:selected { background: %3; color: #FFFFFF; }")
          .arg(tokens::kBackground, tokens::kSurfaceHover,
               tokens::kSelection));

  populateNavigationPane();

  connect(navTree_, &QTreeWidget::itemClicked, this,
          [this](QTreeWidgetItem* item, int) {
            if (updatingNavigation_ || item == nullptr) return;
            const QString path = item->data(0, kPathRole).toString();
            if (path.isEmpty()) {
              item->setExpanded(!item->isExpanded());
              return;
            }
            navigateTo(path, true);
          });
  navTree_->installEventFilter(this);
  return navTree_;
}

void PathPickerDialog::populateNavigationPane() {
  QFileIconProvider provider;

  auto* quickRoot = new QTreeWidgetItem(navTree_);
  quickRoot->setText(0, sc::i18n::t("picker.quick.access"));
  quickRoot->setIcon(0, provider.icon(QFileIconProvider::Folder));
  quickRoot->setFlags(quickRoot->flags() & ~Qt::ItemIsSelectable);
  QFont sectionFont = quickRoot->font(0);
  sectionFont.setWeight(QFont::DemiBold);
  quickRoot->setFont(0, sectionFont);

  for (const QuickAccessEntry& entry : quickAccessEntries()) {
    auto* item = new QTreeWidgetItem(quickRoot);
    item->setText(0, entry.label);
    item->setIcon(0, provider.icon(QFileInfo(entry.path)));
    item->setData(0, kPathRole, entry.path);
    item->setToolTip(0, QDir::toNativeSeparators(entry.path));
  }

  auto* computerRoot = new QTreeWidgetItem(navTree_);
  computerRoot->setText(0, sc::i18n::t("picker.quick.computer"));
  computerRoot->setIcon(0, provider.icon(QFileIconProvider::Computer));
  computerRoot->setFlags(computerRoot->flags() & ~Qt::ItemIsSelectable);
  computerRoot->setFont(0, sectionFont);

  QVector<QStorageInfo> volumes;
  QSet<QString> seen;
  for (const QStorageInfo& storage : QStorageInfo::mountedVolumes()) {
    if (!storage.isValid() || !storage.isReady()) continue;
    const QString root = QDir::cleanPath(storage.rootPath());
    if (root.isEmpty() || seen.contains(root)) continue;
#if defined(_WIN32)
    // Volume-GUID roots such as \\?\Volume{...}\ are not Explorer's C: / D:
    // entries and cannot be shown as a usable location in the pane.
    const bool driveLetter = root.size() >= 3 && root.at(1) == QLatin1Char(':') &&
                             root.at(2) == QLatin1Char('/');
    if (!driveLetter && !root.startsWith(QLatin1String("//"))) continue;
#endif
    seen.insert(root);
    volumes.append(storage);
  }
  std::sort(volumes.begin(), volumes.end(),
            [](const QStorageInfo& left, const QStorageInfo& right) {
              return left.rootPath().compare(right.rootPath(), Qt::CaseInsensitive) < 0;
            });

  for (const QStorageInfo& storage : volumes) {
    auto* item = new QTreeWidgetItem(computerRoot);
    item->setText(0, driveText(storage));
    item->setIcon(0, provider.icon(QFileInfo(storage.rootPath())));
    item->setData(0, kPathRole, storage.rootPath());
    item->setToolTip(0, QDir::toNativeSeparators(storage.rootPath()));
  }

  if (volumes.isEmpty()) {
    for (const QFileInfo& drive : QDir::drives()) {
      auto* item = new QTreeWidgetItem(computerRoot);
      item->setText(0, QDir::toNativeSeparators(drive.absoluteFilePath()));
      item->setIcon(0, provider.icon(drive));
      item->setData(0, kPathRole, drive.absoluteFilePath());
    }
  }

  quickRoot->setExpanded(true);
  computerRoot->setExpanded(true);
}

QWidget* PathPickerDialog::buildDetailsView() {
  tree_ = new EntryTreeView(this);
  tree_->setObjectName(QStringLiteral("pathPickerTree"));
  tree_->setModel(model_);
  tree_->setFrameShape(QFrame::NoFrame);
  tree_->setRootIsDecorated(false);
  tree_->setItemsExpandable(false);
  tree_->setExpandsOnDoubleClick(false);
  tree_->setAllColumnsShowFocus(true);
  tree_->setUniformRowHeights(true);
  tree_->setAlternatingRowColors(false);
  tree_->setTextElideMode(Qt::ElideMiddle);
  tree_->setWordWrap(false);
  tree_->setIconSize(QSize(16, 16));
  tree_->setSelectionBehavior(QAbstractItemView::SelectRows);
  tree_->setSelectionMode(QAbstractItemView::SingleSelection);
  tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  tree_->setItemDelegate(new RowHeightDelegate(tree_));
  tree_->setStyleSheet(
      QStringLiteral("QTreeView#pathPickerTree { border: none; border-radius: 0; padding: 0; }"));

  auto* header = tree_->header();
  header->setStretchLastSection(false);
  header->setSectionsMovable(false);
  header->setSectionResizeMode(0, QHeaderView::Stretch);
  for (int column = 1; column < 4; ++column) {
    header->setSectionResizeMode(column, QHeaderView::Interactive);
  }
  tree_->setColumnWidth(1, 150);
  tree_->setColumnWidth(2, 130);
  tree_->setColumnWidth(3, 90);

  tree_->setSortingEnabled(true);
  tree_->sortByColumn(0, Qt::AscendingOrder);

  connect(tree_, &QTreeView::doubleClicked, this, &PathPickerDialog::activateIndex);
  connect(tree_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
          [this]() { updateSelection(); });
  tree_->installEventFilter(this);
  return tree_;
}

QWidget* PathPickerDialog::buildStatusBar() {
  auto* status = new QWidget(this);
  status->setObjectName(QStringLiteral("pathPickerStatus"));
  status->setAttribute(Qt::WA_StyledBackground, true);
  status->setStyleSheet(
      QStringLiteral("QWidget#pathPickerStatus { background: %1; border-top: 1px solid %2; }")
          .arg(tokens::kSurface, tokens::kBorder));

  auto* layout = new QHBoxLayout(status);
  layout->setContentsMargins(12, 8, 12, 8);
  layout->setSpacing(12);

  countLabel_ = new QLabel(status);
  countLabel_->setObjectName(QStringLiteral("pathPickerCount"));
  countLabel_->setProperty("dim", true);
  layout->addWidget(countLabel_);

  infoLabel_ = new ElidedLabel(Qt::ElideMiddle, status);
  infoLabel_->setObjectName(QStringLiteral("pathPickerInfo"));
  layout->addWidget(infoLabel_, 1);

  auto* cancelButton = new QPushButton(sc::i18n::t("common.cancel"), status);
  cancelButton->setObjectName(QStringLiteral("pathPickerCancel"));
  cancelButton->setAutoDefault(false);
  layout->addWidget(cancelButton);

  QString confirmText = sc::i18n::t("picker.select");
  if (kind_ == PathKind::Directory) {
    confirmText = sc::i18n::t("picker.select.folder");
  } else if (kind_ == PathKind::File) {
    confirmText = sc::i18n::t("picker.select.file");
  }
  okButton_ = new QPushButton(confirmText, status);
  okButton_->setObjectName(QStringLiteral("pathPickerConfirm"));
  okButton_->setProperty("accent", true);
  okButton_->setAutoDefault(false);
  okButton_->setDefault(false);
  okButton_->setEnabled(false);
  layout->addWidget(okButton_);

  connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
  connect(okButton_, &QPushButton::clicked, this, &PathPickerDialog::accept);
  return status;
}

bool PathPickerDialog::navigateTo(const QString& directory, bool recordHistory) {
  if (directory.isEmpty()) {
    setErrorText(sc::i18n::t("picker.error.emptyPath"));
    return false;
  }
  const QFileInfo info(directory);
  if (!info.exists() || !info.isDir()) {
    setErrorText(sc::i18n::t("picker.error.folderMissing")
                     .arg(QDir::toNativeSeparators(directory)));
    return false;
  }

  const QString absolute = QDir::cleanPath(info.absoluteFilePath());
  if (recordHistory &&
      (historyIndex_ < 0 || !samePath(history_.value(historyIndex_), absolute))) {
    while (history_.size() > historyIndex_ + 1) history_.removeLast();
    history_.append(absolute);
    historyIndex_ = history_.size() - 1;
  }
  currentDirectory_ = absolute;
  selectionPath_.clear();

  // A filter belongs to the folder it was typed in; a new folder starts fresh.
  if (!searchEdit_->text().isEmpty()) {
    const QSignalBlocker blocker(searchEdit_);
    searchEdit_->clear();
  }
  model_->setNameFilter(QString());
  model_->setDirectory(absolute);

  breadcrumb_->setPath(absolute);
  upButton_->setEnabled(QDir(absolute).cdUp());
  updateHistoryButtons();
  updateNavigationSelection();
  clearErrorText();
  updateStatus();
  tree_->scrollToTop();
  return true;
}

void PathPickerDialog::goBack() {
  if (historyIndex_ <= 0) return;
  const int previous = historyIndex_;
  --historyIndex_;
  if (!navigateTo(history_.at(historyIndex_), false)) historyIndex_ = previous;
  updateHistoryButtons();
}

void PathPickerDialog::goForward() {
  if (historyIndex_ < 0 || historyIndex_ + 1 >= history_.size()) return;
  const int previous = historyIndex_;
  ++historyIndex_;
  if (!navigateTo(history_.at(historyIndex_), false)) historyIndex_ = previous;
  updateHistoryButtons();
}

void PathPickerDialog::goUp() {
  QDir parent(currentDirectory_);
  if (parent.cdUp()) navigateTo(parent.absolutePath(), true);
}

void PathPickerDialog::refresh() {
  if (model_ == nullptr) return;
  clearErrorText();
  model_->refresh();
}

void PathPickerDialog::createFolder() {
  QDir directory(currentDirectory_);
  QString name = sc::i18n::t("picker.newFolder");
  for (int index = 2; directory.exists(name); ++index) {
    name = sc::i18n::t("picker.newFolder.indexedName").arg(index);
  }

  bool accepted = false;
  const QString input = QInputDialog::getText(this, sc::i18n::t("picker.newFolder"),
                                              sc::i18n::t("picker.newFolder.prompt"), QLineEdit::Normal,
                                              name, &accepted);
  if (!accepted) return;
  const QString folderName = input.trimmed();
  if (folderName.isEmpty()) return;

  if (!directory.mkdir(folderName)) {
    setErrorText(sc::i18n::t("picker.error.createFailed").arg(folderName));
    return;
  }

  // The new folder must be visible even while a search filter is active.
  if (!searchEdit_->text().isEmpty()) {
    const QSignalBlocker blocker(searchEdit_);
    searchEdit_->clear();
  }
  model_->setNameFilter(QString());
  model_->refresh();
  selectRow(indexOf(QDir::cleanPath(directory.absoluteFilePath(folderName))));
  tree_->setFocus();
}

bool PathPickerDialog::commitTypedPath(const QString& text) {
  QString value = text.trimmed();
  // Explorer lets a quoted path from "Copy as path" be pasted as is.
  if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) &&
      value.endsWith(QLatin1Char('"'))) {
    value = value.mid(1, value.size() - 2).trimmed();
  }
  if (value.isEmpty()) return false;

  const QFileInfo info(normalizedPath(value));
  if (info.isDir()) return navigateTo(info.absoluteFilePath(), true);
  if (info.isFile()) {
    if (kind_ == PathKind::Directory) {
      setErrorText(sc::i18n::t("picker.error.folderOnly"));
      return false;
    }
    if (!navigateTo(info.absolutePath(), true)) return false;
    const int row = indexOf(info.absoluteFilePath());
    if (row < 0) return false;
    selectRow(row);
    if (okButton_->isEnabled()) accept();
    return true;
  }
  setErrorText(sc::i18n::t("picker.error.pathMissing").arg(QDir::toNativeSeparators(value)));
  return false;
}

void PathPickerDialog::activateIndex(const QModelIndex& index) {
  if (!index.isValid()) return;
  const QString path = model_->pathAt(index.row());
  const QFileInfo info(path);

  // Double-click enters a folder, as in Explorer; a folder is confirmed with a
  // single click and the button, otherwise it could never be picked.
  if (info.isDir()) {
    navigateTo(path, true);
    return;
  }
  if (kind_ == PathKind::Directory || !info.isFile()) return;
  selectRow(index.row());
  if (okButton_->isEnabled()) accept();
}

void PathPickerDialog::handleModelReset() {
  const QString keep = pendingSelection_;
  pendingSelection_.clear();
  if (!keep.isEmpty()) {
    const int row = model_->rowOfPath(keep);
    if (row >= 0) {
      selectRow(row);
      return;
    }
  }
  selectionPath_.clear();
  updateStatus();
}

void PathPickerDialog::updateSelection() {
  if (tree_ == nullptr || tree_->selectionModel() == nullptr) return;
  const QModelIndexList rows = tree_->selectionModel()->selectedRows(0);
  selectionPath_ = rows.isEmpty() ? QString() : model_->pathAt(rows.first().row());
  errorText_.clear();
  updateStatus();
}

void PathPickerDialog::updateStatus() {
  if (model_ == nullptr || countLabel_ == nullptr) return;

  const int visible = model_->rowCount();
  const int total = model_->totalCount();
  if (model_->hasNameFilter()) {
    countLabel_->setText(sc::i18n::t("picker.count.filtered").arg(visible).arg(total));
    tree_->setEmptyText(sc::i18n::t("picker.empty.search"));
  } else {
    countLabel_->setText(sc::i18n::t("picker.count").arg(visible));
    tree_->setEmptyText(kind_ == PathKind::Directory ? sc::i18n::t("picker.empty.folders")
                                                     : sc::i18n::t("picker.empty"));
  }

  const QFileInfo selected(selectionPath_);
  QString info;
  QString confirm;
  if (kind_ == PathKind::Directory) {
    if (selected.exists() && selected.isDir()) {
      confirm = selected.absoluteFilePath();
      info = sc::i18n::t("picker.info.folderChosen").arg(QDir::toNativeSeparators(confirm));
    } else if (!currentDirectory_.isEmpty()) {
      confirm = currentDirectory_;
      info = sc::i18n::t("picker.info.folderCurrent").arg(QDir::toNativeSeparators(confirm));
    }
  } else if (kind_ == PathKind::File) {
    if (selected.exists() && selected.isFile()) {
      confirm = selected.absoluteFilePath();
      info = sc::i18n::t("picker.info.fileChosen").arg(QDir::toNativeSeparators(confirm));
    } else {
      info = sc::i18n::t("picker.info.pickFile");
    }
  } else if (selected.exists() && selected.isDir()) {
    confirm = selected.absoluteFilePath();
    info = sc::i18n::t("picker.info.folderChosen").arg(QDir::toNativeSeparators(confirm));
  } else if (selected.exists() && selected.isFile()) {
    confirm = selected.absoluteFilePath();
    info = sc::i18n::t("picker.info.fileChosen").arg(QDir::toNativeSeparators(confirm));
  } else {
    info = sc::i18n::t("picker.info.pickAny");
  }

  if (!errorText_.isEmpty()) info = errorText_;
  confirmedPath_ = confirm;
  infoLabel_->setStyleSheet(
      errorText_.isEmpty()
          ? QString()
          : QStringLiteral("color: %1;").arg(tokens::kStatusDifferent));
  infoLabel_->setFullText(info);
  okButton_->setEnabled(!confirmedPath_.isEmpty());
}

void PathPickerDialog::updateNavigationSelection() {
  if (navTree_ == nullptr || updatingNavigation_) return;
  updatingNavigation_ = true;

  // Only an exact match is highlighted: the pane shows Quick Access folders and
  // drives, not the whole folder hierarchy, so highlighting an ancestor would
  // claim the current folder is that ancestor.
  QTreeWidgetItem* match = nullptr;
  for (int top = 0; top < navTree_->topLevelItemCount() && match == nullptr; ++top) {
    QTreeWidgetItem* root = navTree_->topLevelItem(top);
    for (int child = 0; child < root->childCount(); ++child) {
      QTreeWidgetItem* item = root->child(child);
      const QString path = item->data(0, kPathRole).toString();
      if (!path.isEmpty() && samePath(path, currentDirectory_)) {
        match = item;
        break;
      }
    }
  }

  if (match != nullptr) {
    navTree_->setCurrentItem(match);
    if (match->parent() != nullptr) match->parent()->setExpanded(true);
  } else {
    navTree_->setCurrentItem(nullptr);
    navTree_->clearSelection();
  }

  updatingNavigation_ = false;
}

void PathPickerDialog::updateHistoryButtons() {
  if (backButton_ != nullptr) backButton_->setEnabled(historyIndex_ > 0);
  if (forwardButton_ != nullptr) {
    forwardButton_->setEnabled(historyIndex_ >= 0 && historyIndex_ + 1 < history_.size());
  }
}

void PathPickerDialog::applySearchFilter(const QString& text) {
  if (model_ == nullptr) return;
  model_->setNameFilter(text);
  tree_->scrollToTop();
}

int PathPickerDialog::indexOf(const QString& path) const {
  return model_ != nullptr ? model_->rowOfPath(path) : -1;
}

void PathPickerDialog::selectPath(const QString& path) { selectRow(indexOf(path)); }

void PathPickerDialog::selectRow(int row) {
  if (tree_ == nullptr || model_ == nullptr || row < 0) return;
  const QModelIndex index = model_->index(row, 0);
  if (!index.isValid()) return;
  tree_->setCurrentIndex(index);
  tree_->selectionModel()->select(
      index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  tree_->scrollTo(index);
}

void PathPickerDialog::setErrorText(const QString& text) {
  errorText_ = text;
  updateStatus();
}

void PathPickerDialog::clearErrorText() {
  if (errorText_.isEmpty()) return;
  errorText_.clear();
  updateStatus();
}

void PathPickerDialog::accept() {
  if (confirmedPath_.isEmpty()) return;
  resultPath_ = confirmedPath_;
  QDialog::accept();
}

bool PathPickerDialog::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::KeyPress) {
    auto* key = static_cast<QKeyEvent*>(event);
    if (watched == tree_) {
      // The tree consumes Enter itself, and there is no default button that
      // could confirm for it, so both keys are handled here.
      if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
        if (okButton_->isEnabled()) {
          event->accept();
          accept();
          return true;
        }
      } else if (key->key() == Qt::Key_Backspace) {
        event->accept();
        goUp();
        return true;
      }
    } else if (watched == navTree_ && key->key() == Qt::Key_Backspace) {
      event->accept();
      goUp();
      return true;
    }
  }
  return QDialog::eventFilter(watched, event);
}

}  // namespace sc::ui
