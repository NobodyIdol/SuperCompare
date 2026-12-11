#include "StartPage.h"

#include <QAction>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QShowEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <functional>
#include <utility>

#include "supercompare/i18n/language_manager.hpp"
#include "PathPickerDialog.h"
#include "theme.h"

#include "supercompare/version.hpp"

namespace sc::ui {
namespace {

// Item roles filled by rebuildList() and read by the delegate. Keeping the row
// as data (instead of child widgets) makes eliding and dimming a paint job.
constexpr int kNameRole = Qt::UserRole + 1;
constexpr int kPathsRole = Qt::UserRole + 2;
constexpr int kTimeRole = Qt::UserRole + 3;
constexpr int kMissingRole = Qt::UserRole + 4;

constexpr int kRowPadding = 7;
constexpr int kRowSpacing = 2;
constexpr int kContentInset = 10;

QColor tokenColor(const QString& token) { return QColor::fromString(token); }

bool pathExists(const QString& path) { return !path.isEmpty() && QFileInfo::exists(path); }

/// Last path segment, or the path itself for roots such as `D:/`.
QString segmentName(const QString& path) {
  const QString name = QFileInfo(path).fileName();
  if (!name.isEmpty()) return name;
  return QDir::toNativeSeparators(QDir::cleanPath(path));
}

/// `刚刚`, `N 分钟前`, `昨天`, `N 天前`, then an absolute date.
QString relativeTime(qint64 lastUsedMs) {
  if (lastUsedMs <= 0) return QString();
  const QDateTime used = QDateTime::fromMSecsSinceEpoch(lastUsedMs);
  const QDateTime now = QDateTime::currentDateTime();
  const qint64 seconds = used.secsTo(now);
  const qint64 days = used.date().daysTo(now.date());
  if (seconds < 0) return sc::i18n::t("start.relative.now");
  if (days <= 0) {
    if (seconds < 60) return sc::i18n::t("start.relative.now");
    if (seconds < 3600) return sc::i18n::t("start.relative.minutes").arg(seconds / 60);
    return sc::i18n::t("start.relative.hours").arg(seconds / 3600);
  }
  if (days == 1) return sc::i18n::t("start.relative.yesterday");
  if (days < 7) return sc::i18n::t("start.relative.days").arg(days);
  return used.toString(QStringLiteral("yyyy-MM-dd"));
}

/// Two-line recent row: `name ⇄ name` with the relative time on the right, and
/// the two full paths (elided in the middle) below it. A row whose paths are
/// gone is painted with the disabled text colour instead of the normal one.
class RecentItemDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    Q_UNUSED(index);
    const QFontMetrics metrics(option.font);
    const int height = kRowPadding * 2 + metrics.height() * 2 + kRowSpacing;
    return QSize(360, height);
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool missing = index.data(kMissingRole).toBool();

    const QRect row = option.rect.adjusted(2, 1, -2, -1);
    if (selected || hovered) {
      painter->setPen(Qt::NoPen);
      painter->setBrush(selected ? tokenColor(tokens::kSelection)
                                 : tokenColor(tokens::kSurfaceHover));
      painter->drawRoundedRect(row, tokens::kRadius, tokens::kRadius);
    }

    const QRect content = row.adjusted(kContentInset, kRowPadding, -kContentInset, -kRowPadding);
    const QColor nameColor =
        missing ? tokenColor(tokens::kTextDisabled) : tokenColor(tokens::kText);
    const QColor subColor =
        missing ? tokenColor(tokens::kTextDisabled) : tokenColor(tokens::kTextDim);

    QFont nameFont = option.font;
    nameFont.setWeight(QFont::DemiBold);
    const QFontMetrics nameMetrics(nameFont);
    const QFontMetrics pathMetrics(option.font);

    // First line: name on the left, relative time on the right.
    const QString time = index.data(kTimeRole).toString();
    QRect nameRect = content;
    nameRect.setHeight(nameMetrics.height());
    QRect timeRect = content;
    timeRect.setHeight(pathMetrics.height());
    const int timeWidth = pathMetrics.horizontalAdvance(time);
    timeRect.setLeft(std::max(content.left(), content.right() - timeWidth));
    nameRect.setRight(std::max(nameRect.left(), timeRect.left() - 8));

    painter->setFont(nameFont);
    painter->setPen(nameColor);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      nameMetrics.elidedText(index.data(kNameRole).toString(), Qt::ElideRight,
                                             nameRect.width()));

    painter->setFont(option.font);
    painter->setPen(subColor);
    painter->drawText(timeRect, Qt::AlignRight | Qt::AlignVCenter,
                      pathMetrics.elidedText(time, Qt::ElideRight, timeRect.width()));

    // Second line: both full paths, elided in the middle so both roots stay
    // readable.
    QRect pathsRect = content;
    pathsRect.setTop(nameRect.bottom() + kRowSpacing);
    pathsRect.setHeight(pathMetrics.height());
    painter->setPen(subColor);
    painter->drawText(pathsRect, Qt::AlignLeft | Qt::AlignVCenter,
                      pathMetrics.elidedText(index.data(kPathsRole).toString(), Qt::ElideMiddle,
                                             pathsRect.width()));

    painter->restore();
  }
};

/// The list turns Enter/Return into an activation; double-click is connected
/// separately, so a platform that also activates on double-click cannot open
/// the same comparison twice.
class RecentListWidget final : public QListWidget {
 public:
  using QListWidget::QListWidget;

  std::function<void()> onActivate;

 protected:
  void keyPressEvent(QKeyEvent* event) override {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && onActivate) {
      event->accept();
      onActivate();
      return;
    }
    QListWidget::keyPressEvent(event);
  }
};

/// Full-area affordance painted over the list while a valid pair is dragged:
/// a 2 px accent border, a left/right split highlight and the drop hint.
///
/// It is transparent for mouse events so it never steals clicks from the list,
/// and it accepts drops itself only so that the page's event filter keeps
/// receiving drag events if the hit test happens to land on the overlay.
class DropOverlay final : public QWidget {
 public:
  explicit DropOverlay(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("dropOverlay"));
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAutoFillBackground(false);
    setAcceptDrops(true);
    setVisible(false);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRect area = rect().adjusted(1, 1, -1, -1);
    const int half = area.width() / 2;

    // Left/right split: the drops that decide the sides land in these halves.
    QColor leftTint = tokenColor(tokens::kSelection);
    leftTint.setAlpha(120);
    QColor rightTint = tokenColor(tokens::kSurfaceHover);
    rightTint.setAlpha(90);
    painter.fillRect(QRect(area.left(), area.top(), half, area.height()), leftTint);
    painter.fillRect(QRect(area.left() + half, area.top(), area.width() - half, area.height()),
                     rightTint);

    const QColor accent = tokenColor(tokens::kAccent);
    painter.setPen(QPen(accent, 1, Qt::DashLine));
    painter.drawLine(area.left() + half, area.top() + 8, area.left() + half,
                     area.bottom() - 8);

    // The border the user is supposed to notice.
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(accent, 2));
    painter.drawRoundedRect(area, tokens::kRadius, tokens::kRadius);

    QFont sideFont = font();
    sideFont.setWeight(QFont::DemiBold);
    painter.setFont(sideFont);
    painter.setPen(tokenColor(tokens::kTextDim));
    painter.drawText(QRect(area.left() + 10, area.top() + 8, 40, 22),
                     Qt::AlignLeft | Qt::AlignVCenter, sc::i18n::t("start.drag.side.left"));
    painter.drawText(QRect(area.right() - 50, area.top() + 8, 40, 22),
                     Qt::AlignRight | Qt::AlignVCenter, sc::i18n::t("start.drag.side.right"));

    // Centred hint on a pill so it stays readable over the list rows.
    const QString hint = sc::i18n::t("start.drag.drop");
    QFont hintFont = font();
    hintFont.setPixelSize(16);
    hintFont.setWeight(QFont::DemiBold);
    painter.setFont(hintFont);
    const QFontMetrics metrics(hintFont);
    const QSize pillSize(metrics.horizontalAdvance(hint) + 36, metrics.height() + 20);
    const QRect pill(area.center().x() - pillSize.width() / 2,
                     area.center().y() - pillSize.height() / 2, pillSize.width(),
                     pillSize.height());
    painter.setBrush(tokenColor(tokens::kSurface));
    painter.setPen(QPen(accent, 1));
    painter.drawRoundedRect(pill, tokens::kRadius, tokens::kRadius);
    painter.setPen(tokenColor(tokens::kText));
    painter.drawText(pill, Qt::AlignCenter, hint);
  }
};

}  // namespace

StartPage::StartPage(SessionStore& store, QWidget* parent) : QWidget(parent), store_(store) {
  setWindowTitle(QString::fromStdString(sc::version_string()) + sc::i18n::t("start.windowSuffix"));
  resize(780, 560);
  setMinimumSize(640, 420);
  buildUi();
  rebuildList();
  installDropTargets();
}

void StartPage::buildUi() {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(18, 16, 18, 16);
  outer->setSpacing(10);

  // --- header: product name + the primary action --------------------------
  auto* header = new QHBoxLayout();
  header->setSpacing(12);

  auto* titles = new QVBoxLayout();
  titles->setSpacing(2);
  auto* product = new QLabel(QStringLiteral("SuperCompare"), this);
  QFont productFont = product->font();
  productFont.setPixelSize(22);
  productFont.setWeight(QFont::DemiBold);
  product->setFont(productFont);
  titles->addWidget(product);
  subtitleLabel_ = new QLabel(sc::i18n::t("start.subtitle"), this);
  subtitleLabel_->setProperty("dim", true);
  titles->addWidget(subtitleLabel_);
  header->addLayout(titles, 0);
  header->addStretch(1);

  newButton_ = new QPushButton(sc::i18n::t("start.new"), this);
  newButton_->setObjectName(QStringLiteral("newComparisonButton"));
  newButton_->setProperty("accent", true);
  newButton_->setMinimumWidth(150);
  newButton_->setMinimumHeight(40);
  newButton_->setToolTip(sc::i18n::t("start.new.tooltip"));
  newButton_->setCursor(Qt::PointingHandCursor);
  header->addWidget(newButton_, 0, Qt::AlignVCenter);

  outer->addLayout(header);

  // --- section row: title, count, clear -----------------------------------
  auto* recentRow = new QHBoxLayout();
  recentRow->setSpacing(8);
  recentTitle_ = new QLabel(sc::i18n::t("start.recent"), this);
  QFont recentFont = recentTitle_->font();
  recentFont.setWeight(QFont::DemiBold);
  recentTitle_->setFont(recentFont);
  recentRow->addWidget(recentTitle_);
  recentRow->addStretch(1);

  countLabel_ = new QLabel(this);
  countLabel_->setObjectName(QStringLiteral("recentCountLabel"));
  countLabel_->setProperty("dim", true);
  recentRow->addWidget(countLabel_);

  clearButton_ = new QPushButton(sc::i18n::t("start.clear"), this);
  clearButton_->setObjectName(QStringLiteral("clearRecentButton"));
  recentRow->addWidget(clearButton_);

  outer->addLayout(recentRow);

  // Status line for the pending single drop and for rejected drops. Hidden
  // until there is something to say, so it does not shift the layout.
  statusLabel_ = new QLabel(this);
  statusLabel_->setObjectName(QStringLiteral("dropStatusLabel"));
  statusLabel_->setWordWrap(true);
  statusLabel_->setVisible(false);
  outer->addWidget(statusLabel_);

  // --- list / empty state --------------------------------------------------
  stack_ = new QStackedWidget(this);
  stack_->setObjectName(QStringLiteral("recentStack"));

  auto* list = new RecentListWidget(stack_);
  list->setObjectName(QStringLiteral("recentList"));
  list->setItemDelegate(new RecentItemDelegate(list));
  list->onActivate = [this]() { openItem(list_->currentRow()); };
  list->setSelectionMode(QAbstractItemView::SingleSelection);
  list->setEditTriggers(QAbstractItemView::NoEditTriggers);
  list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list->setContextMenuPolicy(Qt::CustomContextMenu);
  list->setMouseTracking(true);
  list->setFrameShape(QFrame::NoFrame);
  list->setWordWrap(false);
  // The frame colours come from the style sheet (#recentList), so a theme
  // switch restyles the list without this page having to rebuild it.
  list_ = list;
  stack_->addWidget(list_);

  emptyPage_ = new QWidget(stack_);
  auto* emptyLayout = new QVBoxLayout(emptyPage_);
  emptyLayout->setContentsMargins(24, 24, 24, 24);
  emptyLayout->setSpacing(8);
  emptyLayout->addStretch(1);
  emptyTitle_ = new QLabel(sc::i18n::t("start.empty.title"), emptyPage_);
  emptyTitle_->setAlignment(Qt::AlignCenter);
  QFont emptyFont = emptyTitle_->font();
  emptyFont.setPixelSize(16);
  emptyFont.setWeight(QFont::DemiBold);
  emptyTitle_->setFont(emptyFont);
  emptyLayout->addWidget(emptyTitle_);
  emptyHint_ = new QLabel(sc::i18n::t("start.empty.hint"), emptyPage_);
  emptyHint_->setProperty("dim", true);
  emptyHint_->setAlignment(Qt::AlignCenter);
  emptyHint_->setWordWrap(true);
  emptyLayout->addWidget(emptyHint_);
  emptyLayout->addStretch(1);
  stack_->addWidget(emptyPage_);

  // Painted over the list area only while a valid pair is dragged.
  dropOverlay_ = new DropOverlay(stack_);

  outer->addWidget(stack_, 1);

  connect(newButton_, &QPushButton::clicked, this, &StartPage::beginNewComparison);
  connect(clearButton_, &QPushButton::clicked, this, [this]() { clearAll(); });
  connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
    if (item != nullptr) openItem(list_->row(item));
  });
  connect(list_, &QListWidget::customContextMenuRequested, this,
          [this](const QPoint& position) { showContextMenu(position); });
}

void StartPage::reload() { rebuildList(); }

void StartPage::changeEvent(QEvent* event) {
  QWidget::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslate();
  }
}

void StartPage::retranslate() {
  setWindowTitle(QString::fromStdString(sc::version_string()) + sc::i18n::t("start.windowSuffix"));
  if (subtitleLabel_ != nullptr) subtitleLabel_->setText(sc::i18n::t("start.subtitle"));
  if (newButton_ != nullptr) {
    newButton_->setText(sc::i18n::t("start.new"));
    newButton_->setToolTip(sc::i18n::t("start.new.tooltip"));
  }
  if (recentTitle_ != nullptr) recentTitle_->setText(sc::i18n::t("start.recent"));
  if (clearButton_ != nullptr) clearButton_->setText(sc::i18n::t("start.clear"));
  if (emptyTitle_ != nullptr) emptyTitle_->setText(sc::i18n::t("start.empty.title"));
  if (emptyHint_ != nullptr) emptyHint_->setText(sc::i18n::t("start.empty.hint"));
  // Rows carry relative times ("昨天", "3 天前") and the missing-path tooltip, so
  // they are rebuilt rather than patched; the list is small by construction.
  rebuildList();
  updateCountLabel();
  // A hint left over from a half-finished drop would stay in the old language.
  clearStatusText();
}

void StartPage::rebuildList() {
  list_->clear();
  const QVector<RecentEntry>& entries = store_.entries();
  for (const RecentEntry& entry : entries) {
    const bool missing = !pathExists(entry.left) || !pathExists(entry.right);
    auto* item = new QListWidgetItem(list_);
    item->setData(kNameRole, QStringLiteral("%1 ⇄ %2")
                                 .arg(segmentName(entry.left), segmentName(entry.right)));
    item->setData(kPathsRole, QStringLiteral("%1  ⇄  %2").arg(entry.left, entry.right));
    item->setData(kTimeRole, relativeTime(entry.lastUsedMs));
    item->setData(kMissingRole, missing);
    item->setToolTip(missing ? sc::i18n::t("start.item.missing")
                             : QStringLiteral("%1\n%2").arg(entry.left, entry.right));
  }
  updateCountLabel();
  stack_->setCurrentWidget(entries.isEmpty() ? emptyPage_ : list_);
}

void StartPage::updateCountLabel() {
  const int count = store_.entries().size();
  countLabel_->setText(sc::i18n::t("start.count").arg(count));
  clearButton_->setEnabled(count > 0);
}

void StartPage::beginNewComparison() {
  // A pick supersedes whatever was half-dropped.
  clearPendingItem();
  clearStatusText();

  // Start where the user last picked or compared, if that folder still exists.
  QString startDir = lastPickDir_;
  if (startDir.isEmpty() || !pathExists(startDir)) {
    startDir = QDir::homePath();
    for (const RecentEntry& entry : store_.entries()) {
      if (pathExists(entry.left)) {
        startDir = entry.left;
        break;
      }
    }
  }

  // One picker for both kinds: the left side decides whether this becomes a
  // folder comparison or a file comparison, and the right picker is then
  // restricted to that kind.
  PathPickerDialog leftPicker(
      sc::i18n::t("start.pick.left"),
      sc::i18n::t("start.pick.left.hint"), startDir,
      PathKind::Any, this);
  if (leftPicker.exec() != QDialog::Accepted) return;

  const QString left = leftPicker.selectedPath();
  const QFileInfo leftInfo(left);
  if (!leftInfo.exists()) return;
  const bool leftIsDirectory = leftInfo.isDir();
  lastPickDir_ = leftIsDirectory ? leftInfo.absoluteFilePath() : leftInfo.absolutePath();

  const QString leftName = segmentName(left);
  const QString title = leftIsDirectory ? sc::i18n::t("start.pick.right.folder")
                                        : sc::i18n::t("start.pick.right.file");
  const QString hint = leftIsDirectory
                           ? sc::i18n::t("start.pick.right.folderHint")
                                 .arg(leftName)
                           : sc::i18n::t("start.pick.right.fileHint")
                                 .arg(leftName);
  // Open the right picker in the left item's parent folder, so sibling folders
  // are visible and one click away; the folder step then preselects the left
  // folder as the anchor.
  PathPickerDialog rightPicker(title, hint, leftInfo.absolutePath(),
                               leftIsDirectory ? PathKind::Directory : PathKind::File, this);
  if (leftIsDirectory) rightPicker.selectPath(left);
  if (rightPicker.exec() != QDialog::Accepted) return;

  const QString right = rightPicker.selectedPath();
  const QFileInfo rightInfo(right);
  // The picker already filters by kind; this is the last line of defence
  // against a path that changed type between the pick and the confirmation.
  if (!rightInfo.exists() || rightInfo.isDir() != leftIsDirectory) return;
  lastPickDir_ = leftIsDirectory ? rightInfo.absoluteFilePath() : rightInfo.absolutePath();

  if (leftIsDirectory) {
    emit newComparisonRequested(QDir::toNativeSeparators(left),
                                QDir::toNativeSeparators(right));
  } else {
    emit fileComparisonRequested(QDir::toNativeSeparators(left),
                                 QDir::toNativeSeparators(right));
  }
}

void StartPage::openItem(int row) {
  if (row < 0 || row >= store_.entries().size()) return;
  const RecentEntry entry = store_.entries().at(row);
  if (!pathExists(entry.left) || !pathExists(entry.right)) {
    showMissingPathPrompt(row);
    return;
  }
  // Opening something else supersedes the half-finished drop.
  clearPendingItem();
  clearStatusText();
  emit openRequested(entry);
}

void StartPage::showMissingPathPrompt(int row) {
  QMessageBox box(QMessageBox::Question, sc::i18n::t("start.item.missing"),
                  sc::i18n::t("start.missing.question"),
                  QMessageBox::NoButton, this);
  auto* removeButton = box.addButton(sc::i18n::t("common.remove"), QMessageBox::AcceptRole);
  auto* cancelButton = box.addButton(sc::i18n::t("common.cancel"), QMessageBox::RejectRole);
  box.setDefaultButton(cancelButton);
  box.setEscapeButton(cancelButton);
  box.exec();
  if (box.clickedButton() == removeButton) removeItem(row);
}

void StartPage::removeItem(int row) {
  if (row < 0 || row >= store_.entries().size()) return;
  store_.removeAt(row);
  rebuildList();
}

void StartPage::clearAll() {
  if (store_.entries().isEmpty()) return;
  QMessageBox box(QMessageBox::Question, sc::i18n::t("start.clear.title"),
                  sc::i18n::t("start.clear.question")
                      .arg(store_.entries().size()),
                  QMessageBox::NoButton, this);
  auto* clearButton = box.addButton(sc::i18n::t("common.clear"), QMessageBox::DestructiveRole);
  auto* cancelButton = box.addButton(sc::i18n::t("common.cancel"), QMessageBox::RejectRole);
  box.setDefaultButton(cancelButton);
  box.setEscapeButton(cancelButton);
  box.exec();
  if (box.clickedButton() != clearButton) return;
  store_.clear();
  rebuildList();
}

void StartPage::showContextMenu(const QPoint& position) {
  QListWidgetItem* item = list_->itemAt(position);
  if (item == nullptr) return;
  const int row = list_->row(item);

  QMenu menu(this);
  QAction* openAction = menu.addAction(sc::i18n::t("common.open"));
  menu.addSeparator();
  QAction* removeAction = menu.addAction(sc::i18n::t("common.remove"));
  QAction* chosen = menu.exec(list_->viewport()->mapToGlobal(position));
  if (chosen == openAction) {
    openItem(row);
  } else if (chosen == removeAction) {
    removeItem(row);
  }
}

// --- drag and drop ---------------------------------------------------------

void StartPage::installDropTargets() {
  setAcceptDrops(true);

  // Qt delivers drag/drop events to the widget under the cursor, so every
  // descendant is made a drop target and this page filters the events. That
  // turns the whole window — list, empty state, toolbar — into one drop area.
  const QList<QWidget*> descendants = findChildren<QWidget*>();
  for (QWidget* widget : descendants) {
    widget->setAcceptDrops(true);
    widget->installEventFilter(this);
  }
  if (dropOverlay_ != nullptr) {
    dropOverlay_->setGeometry(stack_->rect());
    dropOverlay_->raise();
  }
}

bool StartPage::eventFilter(QObject* watched, QEvent* event) {
  auto* widget = qobject_cast<QWidget*>(watched);
  if (widget == nullptr) return QWidget::eventFilter(watched, event);

  switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Show:
      if (widget == stack_ && dropOverlay_ != nullptr) {
        dropOverlay_->setGeometry(stack_->rect());
        dropOverlay_->raise();
      }
      break;
    case QEvent::KeyPress:
      // Escape cancels the remembered single drop.
      if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && hasPendingItem_) {
        clearPendingItem();
        clearStatusText();
        event->accept();
        return true;
      }
      break;
    case QEvent::DragEnter: {
      auto* drag = static_cast<QDragEnterEvent*>(event);
      const bool accepted =
          previewDrop(dropAreaPosition(widget, drag->position()), drag->mimeData());
      if (accepted) {
        drag->setDropAction(Qt::CopyAction);
        drag->accept();
      } else {
        drag->ignore();
      }
      return true;
    }
    case QEvent::DragMove: {
      auto* drag = static_cast<QDragMoveEvent*>(event);
      const bool accepted =
          previewDrop(dropAreaPosition(widget, drag->position()), drag->mimeData());
      if (accepted) {
        drag->setDropAction(Qt::CopyAction);
        drag->accept();
      } else {
        drag->ignore();
      }
      return true;
    }
    case QEvent::DragLeave:
      handleDragLeave();
      event->accept();
      return true;
    case QEvent::Drop: {
      auto* drop = static_cast<QDropEvent*>(event);
      handleDrop(dropAreaPosition(widget, drop->position()), drop->mimeData());
      drop->setDropAction(Qt::CopyAction);
      drop->accept();
      return true;
    }
    default:
      break;
  }
  return QWidget::eventFilter(watched, event);
}

void StartPage::dragEnterEvent(QDragEnterEvent* event) {
  const bool accepted = previewDrop(dropAreaPosition(this, event->position()), event->mimeData());
  if (accepted) {
    event->setDropAction(Qt::CopyAction);
    event->accept();
  } else {
    event->ignore();
  }
}

void StartPage::dragMoveEvent(QDragMoveEvent* event) {
  const bool accepted = previewDrop(dropAreaPosition(this, event->position()), event->mimeData());
  if (accepted) {
    event->setDropAction(Qt::CopyAction);
    event->accept();
  } else {
    event->ignore();
  }
}

void StartPage::dragLeaveEvent(QDragLeaveEvent* event) {
  handleDragLeave();
  event->accept();
}

void StartPage::dropEvent(QDropEvent* event) {
  handleDrop(dropAreaPosition(this, event->position()), event->mimeData());
  event->setDropAction(Qt::CopyAction);
  event->accept();
}

QPoint StartPage::dropAreaPosition(const QWidget* source, const QPointF& position) const {
  if (source == nullptr || stack_ == nullptr) return QPoint();
  return stack_->mapFromGlobal(source->mapToGlobal(position.toPoint()));
}

QVector<StartPage::DroppedItem> StartPage::collectDropItems(const QMimeData* mime,
                                                            const QPoint& areaPosition) const {
  QVector<DroppedItem> items;
  if (mime == nullptr || !mime->hasUrls()) return items;
  for (const QUrl& url : mime->urls()) {
    // Only local file paths are meaningful here; a drag carrying web URLs or
    // text is not something the comparison can use.
    if (!url.isLocalFile()) return {};
    DroppedItem item;
    item.path = QDir::toNativeSeparators(url.toLocalFile());
    item.areaPosition = areaPosition;
    const QFileInfo info(item.path);
    item.directory = info.isDir();
    item.valid = item.directory || info.isFile();
    items.append(item);
  }
  return items;
}

StartPage::DropPlan StartPage::planDrop(const QVector<DroppedItem>& items) const {
  const auto pairOutcome = [](const DroppedItem& first, const DroppedItem& second) {
    if (!first.valid || !second.valid) return DropOutcome::Invalid;
    if (first.directory != second.directory) return DropOutcome::Mixed;
    return first.directory ? DropOutcome::PairDirectories : DropOutcome::PairFiles;
  };

  DropPlan plan;
  if (items.isEmpty()) return plan;
  if (items.size() > 2) {
    plan.outcome = DropOutcome::TooMany;
    return plan;
  }
  if (items.size() == 2) {
    // A simultaneous drop of two URLs carries a single position, so the pair
    // is ordered by the URLs themselves.
    plan.first = items.at(0);
    plan.second = items.at(1);
    plan.outcome = pairOutcome(plan.first, plan.second);
    return plan;
  }
  if (hasPendingItem_) {
    // The remembered item keeps the position it was dropped at, which is what
    // makes the left/right half assignment work across two separate drops.
    plan.first = pendingItem_;
    plan.second = items.at(0);
    plan.outcome = pairOutcome(plan.first, plan.second);
    return plan;
  }
  plan.first = items.at(0);
  plan.outcome = DropOutcome::Pending;
  return plan;
}

bool StartPage::previewDrop(const QPoint& areaPosition, const QMimeData* mime) {
  dragActive_ = true;
  const QVector<DroppedItem> items = collectDropItems(mime, areaPosition);
  const DropPlan plan = planDrop(items);
  const bool pair = plan.outcome == DropOutcome::PairDirectories ||
                    plan.outcome == DropOutcome::PairFiles;
  if (pair) {
    showDropOverlay();
  } else {
    hideDropOverlay();
  }
  // Invalid drags are still accepted so that dropping them can show the hint;
  // completely foreign drags are not accepted at all.
  return plan.outcome != DropOutcome::Ignore;
}

void StartPage::handleDragLeave() {
  dragActive_ = false;
  // A leave also fires while the cursor moves from one child widget to the
  // next; hide deferred so the following enter can keep the overlay up.
  QTimer::singleShot(0, this, [this]() {
    if (!dragActive_) hideDropOverlay();
  });
}

void StartPage::handleDrop(const QPoint& areaPosition, const QMimeData* mime) {
  dragActive_ = false;
  hideDropOverlay();

  const QVector<DroppedItem> items = collectDropItems(mime, areaPosition);
  const DropPlan plan = planDrop(items);

  const int half = std::max(1, stack_->width() / 2);
  const auto sidesFor = [half](const DroppedItem& first, const DroppedItem& second) {
    const bool firstIsLeft = first.areaPosition.x() < half;
    const bool secondIsLeft = second.areaPosition.x() < half;
    if (firstIsLeft != secondIsLeft) {
      return firstIsLeft ? std::make_pair(first.path, second.path)
                         : std::make_pair(second.path, first.path);
    }
    // Both on the same half: keep the order the pair arrived in.
    return std::make_pair(first.path, second.path);
  };

  switch (plan.outcome) {
    case DropOutcome::Ignore:
      return;
    case DropOutcome::TooMany:
      setStatusText(sc::i18n::t("start.status.drag"), true);
      return;
    case DropOutcome::Mixed:
      setStatusText(sc::i18n::t("start.status.mixed"), true);
      return;
    case DropOutcome::Invalid:
      setStatusText(sc::i18n::t("start.status.drag"), true);
      return;
    case DropOutcome::Pending:
      setPendingItem(plan.first);
      return;
    case DropOutcome::PairDirectories:
    case DropOutcome::PairFiles: {
      const std::pair<QString, QString> sides = sidesFor(plan.first, plan.second);
      clearPendingItem();
      clearStatusText();
      if (plan.outcome == DropOutcome::PairDirectories) {
        emit comparisonRequested(sides.first, sides.second);
      } else {
        emit fileComparisonRequested(sides.first, sides.second);
      }
      return;
    }
  }
}

void StartPage::showDropOverlay() {
  if (dropOverlay_ == nullptr) return;
  dropOverlay_->setGeometry(stack_->rect());
  dropOverlay_->raise();
  dropOverlay_->show();
}

void StartPage::hideDropOverlay() {
  if (dropOverlay_ != nullptr) dropOverlay_->hide();
}

void StartPage::setPendingItem(const DroppedItem& item) {
  hasPendingItem_ = true;
  pendingItem_ = item;
  const QString kind = item.directory ? sc::i18n::t("start.kind.folder") : sc::i18n::t("start.kind.file");
  setStatusText(sc::i18n::t("start.status.picked").arg(segmentName(item.path), kind),
                false);
}

void StartPage::clearPendingItem() {
  hasPendingItem_ = false;
  pendingItem_ = DroppedItem();
}

void StartPage::setStatusText(const QString& text, bool error) {
  if (statusLabel_ == nullptr) return;
  statusLabel_->setText(text);
  // The colour comes from the style sheet (QLabel#dropStatusLabel[error="true"]),
  // so a theme switch recolours the hint without rebuilding it.
  const QString errorValue = error ? QStringLiteral("true") : QStringLiteral("false");
  if (statusLabel_->property("error").toString() != errorValue) {
    statusLabel_->setProperty("error", errorValue);
    statusLabel_->style()->unpolish(statusLabel_);
    statusLabel_->style()->polish(statusLabel_);
  }
  statusLabel_->setVisible(!text.isEmpty());
}

void StartPage::clearStatusText() {
  if (statusLabel_ == nullptr) return;
  statusLabel_->clear();
  statusLabel_->setVisible(false);
}

void StartPage::closeEvent(QCloseEvent* event) {
  // The controller owns the lifetime decision; closing here only reports it.
  emit closed();
  QWidget::closeEvent(event);
}

void StartPage::showEvent(QShowEvent* event) {
  // Relative timestamps ("5 分钟前") age while the window is hidden, and a drag
  // cannot survive being hidden.
  dragActive_ = false;
  hideDropOverlay();
  rebuildList();
  QWidget::showEvent(event);
}

}  // namespace sc::ui
