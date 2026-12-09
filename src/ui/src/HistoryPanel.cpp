#include "HistoryPanel.h"

#include <QDateTime>
#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QShowEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

#include "theme.h"

namespace sc::ui {
namespace {

// Roles of a history row. A row carries an index into HistoryPanel::sorted_
// rather than the RecentEntry itself: QVariant round-trips of a user type trip
// a GCC array-bounds false positive and buy nothing here.
constexpr int kEntryIndexRole = Qt::UserRole;
constexpr int kHeaderRole = Qt::UserRole + 1;
constexpr int kNameRole = Qt::UserRole + 2;
constexpr int kPathsRole = Qt::UserRole + 3;
constexpr int kTimeRole = Qt::UserRole + 4;
constexpr int kMissingRole = Qt::UserRole + 5;

QColor tokenColor(const char* token) { return QColor::fromString(QLatin1String(token)); }

/// Last path segment, or the path itself for roots such as `D:/`.
QString segmentName(const QString& path) {
  const QString name = QFileInfo(path).fileName();
  if (!name.isEmpty()) return name;
  return QDir::toNativeSeparators(QDir::cleanPath(path));
}

/// Today and yesterday show the clock; older entries show a date as well.
QString timeText(qint64 milliseconds) {
  if (milliseconds <= 0) return QString();
  const QDateTime time = QDateTime::fromMSecsSinceEpoch(milliseconds);
  const QDate today = QDate::currentDate();
  if (time.date() == today || time.date() == today.addDays(-1)) {
    return time.toString(QStringLiteral("HH:mm"));
  }
  if (time.date().year() == today.year()) {
    return time.toString(QStringLiteral("MM-dd HH:mm"));
  }
  return time.toString(QStringLiteral("yyyy-MM-dd"));
}

/// Timeline section of a remembered comparison.
QString groupText(qint64 milliseconds) {
  const QDate today = QDate::currentDate();
  const QDate date = QDateTime::fromMSecsSinceEpoch(milliseconds).date();
  if (date == today) return QStringLiteral("今天");
  if (date == today.addDays(-1)) return QStringLiteral("昨天");
  if (date >= today.addDays(-7)) return QStringLiteral("本周");
  return QStringLiteral("更早");
}

}  // namespace

/// Two-line history row (name + time, then both paths) plus the day headings.
class HistoryPanel::ItemDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    Q_UNUSED(option);
    if (index.data(kHeaderRole).toBool()) return QSize(280, 32);
    return QSize(280, 54);
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (index.data(kHeaderRole).toBool()) {
      QFont font = option.font;
      font.setPixelSize(12);
      font.setWeight(QFont::DemiBold);
      painter->setFont(font);
      painter->setPen(tokenColor(tokens::kTextDim));
      painter->drawText(option.rect.adjusted(14, 0, -14, 0), Qt::AlignLeft | Qt::AlignVCenter,
                        index.data(Qt::DisplayRole).toString());
      painter->restore();
      return;
    }

    const bool selected = (option.state & QStyle::State_Selected) != 0;
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool missing = index.data(kMissingRole).toBool();
    const QRect row = option.rect.adjusted(6, 2, -6, -2);
    if (selected || hovered) {
      painter->setPen(Qt::NoPen);
      painter->setBrush(tokenColor(selected ? tokens::kSelection : tokens::kSurfaceHover));
      painter->drawRoundedRect(row, tokens::kRadius, tokens::kRadius);
    }

    const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
    const QRect iconRect(row.left() + 10, row.top() + (row.height() - 16) / 2, 16, 16);
    if (!icon.isNull()) {
      icon.paint(painter, iconRect, Qt::AlignCenter,
                 missing ? QIcon::Disabled : QIcon::Normal);
    }

    const QColor nameColor = tokenColor(missing ? tokens::kTextDisabled : tokens::kText);
    const QColor subColor = tokenColor(missing ? tokens::kTextDisabled : tokens::kTextDim);
    const QFontMetrics metrics(option.font);

    QFont nameFont = option.font;
    nameFont.setWeight(QFont::DemiBold);
    const QFontMetrics nameMetrics(nameFont);

    const int left = iconRect.right() + 10;
    const int right = row.right() - 10;

    // First line: name on the left, clock on the right.
    const QString time = index.data(kTimeRole).toString();
    const int timeWidth = metrics.horizontalAdvance(time);
    QRect timeRect(left, row.top() + 7, std::max(0, right - left), metrics.height());
    timeRect.setLeft(std::max(left, right - timeWidth));
    painter->setFont(option.font);
    painter->setPen(subColor);
    painter->drawText(timeRect, Qt::AlignRight | Qt::AlignVCenter,
                      metrics.elidedText(time, Qt::ElideRight, timeRect.width()));

    const int nameWidth = std::max(0, timeRect.left() - 8 - left);
    const QRect nameRect(left, row.top() + 7, nameWidth, nameMetrics.height());
    painter->setFont(nameFont);
    painter->setPen(nameColor);
    painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                      nameMetrics.elidedText(index.data(kNameRole).toString(), Qt::ElideRight,
                                             nameRect.width()));

    // Second line: both roots, elided in the middle.
    const QRect pathsRect(left, nameRect.bottom() + 3, right - left, metrics.height());
    painter->setFont(option.font);
    painter->setPen(subColor);
    painter->drawText(pathsRect, Qt::AlignLeft | Qt::AlignVCenter,
                      metrics.elidedText(index.data(kPathsRole).toString(), Qt::ElideMiddle,
                                         pathsRect.width()));

    painter->restore();
  }
};

HistoryPanel::HistoryPanel(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("historyPanel"));
  setAttribute(Qt::WA_StyledBackground, true);
  setMinimumWidth(260);
  setMaximumWidth(440);
  setStyleSheet(
      QStringLiteral(
          "QWidget#historyPanel { background: %1; border-left: 1px solid %2; }"
          "QWidget#historyHeader, QWidget#historyEmptyPage, "
          "QStackedWidget#historyStack { background: transparent; }"
          "QListWidget#historyList { background: transparent; border: none; outline: none; }"
          "QListWidget#historyList::item { background: transparent; }"
          "QListWidget#historyList::item:hover { background: transparent; }"
          "QListWidget#historyList::item:selected { background: transparent; }")
          .arg(QLatin1String(tokens::kSurfaceSunken), QLatin1String(tokens::kBorder)));

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  // --- header ---------------------------------------------------------------
  auto* header = new QWidget(this);
  header->setObjectName(QStringLiteral("historyHeader"));
  auto* headerLayout = new QHBoxLayout(header);
  headerLayout->setContentsMargins(14, 10, 8, 8);
  headerLayout->setSpacing(8);

  auto* title = new QLabel(QStringLiteral("历史对比"), header);
  QFont titleFont = title->font();
  titleFont.setPixelSize(14);
  titleFont.setWeight(QFont::DemiBold);
  title->setFont(titleFont);
  headerLayout->addWidget(title);

  countLabel_ = new QLabel(header);
  countLabel_->setObjectName(QStringLiteral("historyCount"));
  countLabel_->setProperty("dim", true);
  QFont countFont = countLabel_->font();
  countFont.setPixelSize(12);
  countLabel_->setFont(countFont);
  headerLayout->addWidget(countLabel_);
  headerLayout->addStretch(1);

  auto* closeButton = new QToolButton(header);
  closeButton->setObjectName(QStringLiteral("historyClose"));
  closeButton->setText(QStringLiteral("✕"));
  closeButton->setAutoRaise(true);
  closeButton->setFixedSize(24, 24);
  closeButton->setToolTip(QStringLiteral("关闭历史对比"));
  closeButton->setCursor(Qt::PointingHandCursor);
  QFont closeFont = closeButton->font();
  closeFont.setPixelSize(13);
  closeButton->setFont(closeFont);
  headerLayout->addWidget(closeButton);
  connect(closeButton, &QToolButton::clicked, this, &HistoryPanel::closeRequested);

  auto* separator = new QFrame(this);
  separator->setObjectName(QStringLiteral("historySeparator"));
  separator->setFixedHeight(1);
  separator->setStyleSheet(
      QStringLiteral("background: %1; border: none;").arg(QLatin1String(tokens::kBorder)));

  layout->addWidget(header);
  layout->addWidget(separator);

  // --- list / empty state ---------------------------------------------------
  stack_ = new QStackedWidget(this);
  stack_->setObjectName(QStringLiteral("historyStack"));

  list_ = new QListWidget(stack_);
  list_->setObjectName(QStringLiteral("historyList"));
  list_->setFrameShape(QFrame::NoFrame);
  list_->setSelectionMode(QAbstractItemView::SingleSelection);
  list_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  list_->setUniformItemSizes(false);
  list_->setAlternatingRowColors(false);
  list_->setMouseTracking(true);
  list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list_->setItemDelegate(new ItemDelegate(list_));
  stack_->addWidget(list_);

  emptyPage_ = new QWidget(stack_);
  emptyPage_->setObjectName(QStringLiteral("historyEmptyPage"));
  auto* emptyLayout = new QVBoxLayout(emptyPage_);
  emptyLayout->setContentsMargins(24, 24, 24, 24);
  emptyLayout->setSpacing(6);
  emptyLayout->addStretch(1);
  auto* emptyTitle = new QLabel(QStringLiteral("还没有历史对比"), emptyPage_);
  QFont emptyFont = emptyTitle->font();
  emptyFont.setPixelSize(14);
  emptyFont.setWeight(QFont::DemiBold);
  emptyTitle->setFont(emptyFont);
  emptyTitle->setAlignment(Qt::AlignCenter);
  emptyLayout->addWidget(emptyTitle);
  auto* emptyHint = new QLabel(QStringLiteral("完成一次对比后会出现在这里"), emptyPage_);
  emptyHint->setProperty("dim", true);
  emptyHint->setWordWrap(true);
  emptyHint->setAlignment(Qt::AlignCenter);
  emptyLayout->addWidget(emptyHint);
  emptyLayout->addStretch(1);
  stack_->addWidget(emptyPage_);

  layout->addWidget(stack_, 1);

  connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    if (item == nullptr || item->data(kHeaderRole).toBool()) return;
    if (item->data(kMissingRole).toBool()) return;
    const int index = item->data(kEntryIndexRole).toInt();
    if (index < 0 || index >= sorted_.size()) return;
    emit entryActivated(sorted_.at(index));
  });

  rebuild();
}

void HistoryPanel::setEntries(const QVector<RecentEntry>& entries) {
  entries_ = entries;
  rebuild();
}

void HistoryPanel::showEvent(QShowEvent* event) {
  // The day headings and clocks age while the panel is closed.
  rebuild();
  QWidget::showEvent(event);
}

void HistoryPanel::rebuild() {
  if (list_ == nullptr) return;
  list_->clear();
  countLabel_->setText(QStringLiteral("共 %1 条").arg(entries_.size()));
  if (entries_.isEmpty()) {
    stack_->setCurrentWidget(emptyPage_);
    return;
  }
  stack_->setCurrentWidget(list_);

  sorted_ = entries_;
  std::stable_sort(sorted_.begin(), sorted_.end(),
                   [](const RecentEntry& left, const RecentEntry& right) {
                     return left.lastUsedMs > right.lastUsedMs;
                   });

  QFileIconProvider provider;
  QString lastGroup;
  for (int index = 0; index < sorted_.size(); ++index) {
    const RecentEntry& entry = sorted_.at(index);
    const QString group = groupText(entry.lastUsedMs);
    if (group != lastGroup) {
      auto* header = new QListWidgetItem(list_);
      header->setText(group);
      header->setData(kHeaderRole, true);
      header->setFlags(Qt::ItemIsEnabled);
      lastGroup = group;
    }

    const bool leftExists = !entry.left.isEmpty() && QFileInfo::exists(entry.left);
    const bool rightExists = !entry.right.isEmpty() && QFileInfo::exists(entry.right);
    const bool missing = !leftExists || !rightExists;

    auto* item = new QListWidgetItem(list_);
    item->setData(kHeaderRole, false);
    item->setData(kEntryIndexRole, index);
    item->setData(kNameRole,
                  QStringLiteral("%1 ⇄ %2")
                      .arg(segmentName(entry.left), segmentName(entry.right)));
    item->setData(kPathsRole, QStringLiteral("%1  ⇄  %2").arg(entry.left, entry.right));
    item->setData(kTimeRole, timeText(entry.lastUsedMs));
    item->setData(kMissingRole, missing);
    item->setData(Qt::DecorationRole,
                  provider.icon(QFileInfo(leftExists ? entry.left : entry.right)));
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    item->setToolTip(missing
                         ? QStringLiteral("路径不存在，请到开始页面移除这条记录")
                         : QStringLiteral("%1\n%2\n点击打开此对比")
                               .arg(entry.left, entry.right));
  }
}

}  // namespace sc::ui
