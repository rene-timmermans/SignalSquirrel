// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelrating.h"

#include <KLocalizedString>

#include <QHeaderView>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>

#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr int StarCount = 10;

QPainterPath starPath(const QRectF &r)
{
    QPainterPath path;
    const QPointF c = r.center();
    const double outer = std::min(r.width(), r.height()) / 2.0;
    const double inner = outer * 0.45;
    for (int i = 0; i < 10; ++i) {
        const double angle = -M_PI / 2 + i * M_PI / 5;
        const double radius = i % 2 == 0 ? outer : inner;
        const QPointF pt(c.x() + radius * std::cos(angle), c.y() + radius * std::sin(angle));
        if (i == 0) {
            path.moveTo(pt);
        } else {
            path.lineTo(pt);
        }
    }
    path.closeSubpath();
    return path;
}

// Ten stars, filled up to the score; green for recommended channels.
class StarDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        opt.text.clear();
        opt.widget->style()->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        const double stars = index.data(ChannelRatingView::StarsRole).toDouble();
        const bool recommended = index.data(ChannelRatingView::RecommendedRole).toBool();
        const QColor filled = recommended ? QColor(0x27, 0xae, 0x60) : QColor(0xf6, 0xb2, 0x1b);
        QColor empty = opt.palette.color(QPalette::Text);
        empty.setAlphaF(0.18f);

        const double size = std::min<double>(opt.rect.height() - 6, 16);
        const double step = size + 2;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        for (int i = 0; i < StarCount; ++i) {
            const QRectF r(opt.rect.left() + 4 + i * step, opt.rect.center().y() - size / 2, size, size);
            const QPainterPath star = starPath(r);
            painter->setBrush(empty);
            painter->drawPath(star);
            const double fill = std::clamp(stars - i, 0.0, 1.0);
            if (fill > 0) {
                painter->save();
                painter->setClipRect(QRectF(r.left(), r.top(), r.width() * fill, r.height()));
                painter->setBrush(filled);
                painter->drawPath(star);
                painter->restore();
            }
        }
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QSize base = QStyledItemDelegate::sizeHint(option, index);
        const int h = std::max(base.height(), 20);
        return {8 + StarCount * (std::min(h - 6, 16) + 2), h};
    }
};

// Sorts on the number behind the text.
class RatingItem : public QTreeWidgetItem
{
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &other) const override
    {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        return data(column, Qt::UserRole + 2).toDouble() < other.data(column, Qt::UserRole + 2).toDouble();
    }
};
}

ChannelRatingView::ChannelRatingView(QWidget *parent)
    : QTreeWidget(parent)
{
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setSelectionMode(QAbstractItemView::NoSelection);
    // Reachable with Tab, so the rows can be read with the arrow keys.
    setHeaderLabels({i18nc("@title:column", "Channel Rating"),
                     i18nc("@title:column", "Channel"),
                     i18nc("@title:column", "Access Points"),
                     i18nc("@title:column", "Interference")});
    headerItem()->setToolTip(RatingColumn, i18n("Ten stars is a free channel; green marks the recommended channels"));
    headerItem()->setToolTip(CountColumn, i18n("Access points that overlap this channel, including weak ones"));
    headerItem()->setToolTip(InterferenceColumn, i18n("Signal of the overlapping access points added up, weighted by how much they overlap"));
    setItemDelegateForColumn(RatingColumn, new StarDelegate(this));
    header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    header()->setStretchLastSection(false);
    setSortingEnabled(true);
    sortByColumn(ChannelColumn, Qt::AscendingOrder);
}

QSize ChannelRatingView::sizeHint() const
{
    // Wide enough for every column when there is room; in a narrow window
    // the table scrolls instead of keeping the window wide.
    return {std::max(420, m_columnsWidth), 300};
}

void ChannelRatingView::setCandidates(const QList<ChannelPlan::Candidate> &ranked, Band band, int widthMhz)
{
    clear();
    for (qsizetype i = 0; i < ranked.size(); ++i) {
        const auto &c = ranked.at(i);
        auto *item = new RatingItem(this);
        const double stars = ChannelPlan::stars(c);
        item->setData(RatingColumn, StarsRole, stars);
        item->setData(RatingColumn, RecommendedRole, ChannelPlan::isRecommended(ranked, i));
        item->setData(RatingColumn, Qt::UserRole + 2, stars);
        item->setToolTip(RatingColumn, i18nc("@info:tooltip star rating", "%1 of 10 stars", QLocale().toString(stars, 'g', 3)));
        // The stars are drawn; a screen reader reads the rating as text.
        item->setData(RatingColumn,
                      Qt::AccessibleTextRole,
                      ChannelPlan::isRecommended(ranked, i)
                          ? i18nc("@info:accessible star rating", "%1 of 10 stars, recommended", QLocale().toString(stars, 'g', 3))
                          : item->toolTip(RatingColumn));

        // Wide blocks: the primary channel and the last 20 MHz channel of the block.
        QString channel = QString::number(c.channel);
        if (band != Band::Band24 && widthMhz > 20) {
            channel = i18nc("@item channel block, first and last channel", "%1–%2", c.channel, c.channel + 4 * (widthMhz / 20 - 1));
        }
        if (c.dfs) {
            channel += i18nc("@info suffix for radar channels", " DFS");
        }
        item->setText(ChannelColumn, channel);
        item->setData(ChannelColumn, Qt::UserRole + 2, c.channel);
        item->setText(CountColumn, QString::number(c.overlapping));
        item->setData(CountColumn, Qt::UserRole + 2, c.overlapping);
        item->setText(InterferenceColumn, c.overlapping == 0 ? i18n("free") : i18n("%1 dBm", boundedRound(c.interferenceDbm)));
        item->setData(InterferenceColumn, Qt::UserRole + 2, c.interferenceDbm);
        for (int col : {ChannelColumn, CountColumn, InterferenceColumn}) {
            item->setTextAlignment(col, Qt::AlignRight | Qt::AlignVCenter);
        }
    }
    int columns = 0;
    for (int col = 0; col < columnCount(); ++col) {
        columns += std::max(sizeHintForColumn(col), header()->sectionSizeHint(col));
    }
    const int wanted = columns + 2 * frameWidth() + verticalScrollBar()->sizeHint().width();
    if (wanted != m_columnsWidth) {
        m_columnsWidth = wanted;
        updateGeometry();
    }
}
