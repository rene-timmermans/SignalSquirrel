// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweepview.h"
#include "channelaxis.h"
#include "channelplan.h"
#include "numberitem.h"

#include <KLocalizedString>

#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSplitter>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr double TopDbm = -20;
constexpr double BottomDbm = -110;
// The colours of the waterfall run over the range where signals are.
constexpr double ColdDbm = -100;
constexpr double HotDbm = -40;
const QColor AverageColor(0x3d, 0xae, 0xe9);
const QColor MaximumColor(0xf6, 0x74, 0x00);

QString dbmText(double dbm)
{
    return i18nc("@item signal", "%1 dBm", boundedRound(dbm));
}
}

SweepGraph::SweepGraph(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(u"sweepGraph"_s);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setAccessibleName(i18nc("@info:accessible", "Spectrum"));
}

void SweepGraph::setBand(Band band)
{
    if (band != m_band) {
        m_band = band;
        clear();
    }
}

void SweepGraph::clear()
{
    m_history.clear();
    m_waterfall = {};
    m_line = 0;
    m_lines = 0;
    update();
}

void SweepGraph::add(const Sweep &sweep)
{
    if (sweep.dbm.isEmpty()) {
        return;
    }
    m_history.add(sweep);
    if (m_waterfall.width() != sweep.dbm.size()) {
        m_waterfall = QImage(int(sweep.dbm.size()), SweepHistory::MaxSweeps, QImage::Format_RGB32);
        m_line = 0;
        m_lines = 0;
    }
    auto *line = reinterpret_cast<QRgb *>(m_waterfall.scanLine(m_line));
    for (float dbm : sweep.dbm) {
        *line++ = ChannelAxis::heat((dbm - ColdDbm) / (HotDbm - ColdDbm) * 100).rgb();
    }
    m_line = (m_line + 1) % m_waterfall.height();
    m_lines = std::min(m_lines + 1, m_waterfall.height());
    update();
}

void SweepGraph::setNetworks(const QList<BssInfo> &networks)
{
    m_networks = networks;
    update();
}

void SweepGraph::setNetworksShown(bool shown)
{
    m_networksShown = shown;
    update();
}

void SweepGraph::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    update();
}

const SweepHistory &SweepGraph::history() const
{
    return m_history;
}

QSize SweepGraph::sizeHint() const
{
    return {900, 420};
}

QSize SweepGraph::minimumSizeHint() const
{
    return {320, 240};
}

QRectF SweepGraph::levelPlot() const
{
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"-100"_s) + 12;
    return QRectF(left, fm.height() * 2.0, width() - left - 12, (height() - fm.height() * 6.0) * 0.55);
}

QRectF SweepGraph::timePlot() const
{
    const QFontMetrics fm(font());
    const QRectF levels = levelPlot();
    const double top = levels.bottom() + fm.height() * 2.8;
    return QRectF(levels.left(), top, levels.width(), height() - top - fm.height() * 0.6);
}

double SweepGraph::yFor(double dbm, const QRectF &plot) const
{
    return plot.top() + plot.height() * (TopDbm - std::clamp(dbm, BottomDbm, TopDbm)) / (TopDbm - BottomDbm);
}

void SweepGraph::paintNetworks(QPainter &p, const QRectF &plot) const
{
    const QFontMetrics fm(font());
    QColor line = palette().color(QPalette::Text);
    line.setAlphaF(0.45f);
    QColor fill = line;
    fill.setAlphaF(0.06f);
    QList<QRectF> labels;
    // Strongest first: its name gets a place.
    QList<BssInfo> networks;
    for (const auto &b : m_networks) {
        if (b.band() == m_band && b.freqMhz > 0 && !std::isnan(b.signalDbm)) {
            networks << b;
        }
    }
    std::sort(networks.begin(), networks.end(), [](const BssInfo &a, const BssInfo &b) {
        return a.signalDbm > b.signalDbm;
    });
    for (const auto &b : std::as_const(networks)) {
        const auto span = ChannelPlan::spanOf(b);
        const double left = ChannelAxis::xFor(span.lowMhz(), m_band, plot);
        const double right = ChannelAxis::xFor(span.highMhz(), m_band, plot);
        const double top = yFor(b.signalDbm, plot);
        const double slope = std::min((right - left) * 0.08, 8.0);
        QPainterPath shape(QPointF(left, plot.bottom()));
        shape.lineTo(left + slope, top);
        shape.lineTo(right - slope, top);
        shape.lineTo(right, plot.bottom());
        p.setPen(QPen(line, 1, Qt::DashLine));
        p.setBrush(fill);
        p.drawPath(shape);
        const QString name = cleanSsid(b.ssid);
        if (name.isEmpty()) {
            continue;
        }
        const QString text = fm.elidedText(name, Qt::ElideRight, int(std::max(60.0, right - left)));
        const double w = fm.horizontalAdvance(text) + 4;
        QRectF box((left + right - w) / 2, top - fm.height(), w, fm.height());
        box.moveLeft(std::clamp(box.left(), plot.left(), std::max(plot.left(), plot.right() - w)));
        if (box.top() < plot.top() || std::any_of(labels.cbegin(), labels.cend(), [&box](const QRectF &other) {
                return other.intersects(box);
            })) {
            continue;
        }
        labels << box;
        p.setPen(line);
        p.drawText(box, Qt::AlignCenter, text);
    }
}

void SweepGraph::paintLevels(QPainter &p, const QRectF &plot) const
{
    const Sweep &latest = m_history.latest();
    const auto path = [&](const QList<float> &values) {
        QPolygonF line;
        line.reserve(values.size());
        for (qsizetype i = 0; i < values.size(); ++i) {
            line << QPointF(ChannelAxis::xFor(latest.mhzAt(i), m_band, plot), yFor(values.at(i), plot));
        }
        return line;
    };
    p.save();
    p.setClipRect(plot);
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF average = path(m_history.average());
    QPolygonF area = average;
    area << QPointF(average.last().x(), plot.bottom()) << QPointF(average.first().x(), plot.bottom());
    QColor fill = AverageColor;
    fill.setAlphaF(0.35f);
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawPolygon(area);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(AverageColor, 1.5));
    p.drawPolyline(average);
    p.setPen(QPen(palette().color(QPalette::Text), 1));
    p.drawPolyline(path(latest.dbm));
    p.setPen(QPen(MaximumColor, 1.5));
    p.drawPolyline(path(m_history.maximum()));
    p.restore();
}

void SweepGraph::paintWaterfall(QPainter &p, const QRectF &plot) const
{
    const Sweep &latest = m_history.latest();
    const double left = ChannelAxis::xFor(latest.mhzAt(0), m_band, plot);
    const double right = ChannelAxis::xFor(latest.mhzAt(latest.dbm.size()), m_band, plot);
    const double lineHeight = std::max(1.0, plot.height() / m_waterfall.height());
    p.save();
    p.setClipRect(plot);
    double y = plot.top();
    for (int i = 0; i < m_lines && y < plot.bottom(); ++i) {
        const int line = (m_line - 1 - i + m_waterfall.height()) % m_waterfall.height();
        p.drawImage(QRectF(left, y, right - left, lineHeight), m_waterfall, QRectF(0, line, m_waterfall.width(), 1));
        y += lineHeight;
    }
    p.restore();
}

void SweepGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRectF levels = levelPlot();
    const QRectF time = timePlot();
    if (levels.width() < 50 || levels.height() < 40) {
        return;
    }
    const QFontMetrics fm(font());
    QColor text = palette().color(QPalette::Text);
    text.setAlphaF(0.75f);
    QColor grid = text;
    grid.setAlphaF(0.15f);

    double x = levels.left();
    const auto legend = [&](const QColor &color, const QString &label) {
        const double middle = fm.height() * 0.9;
        p.setPen(QPen(color, 2));
        p.drawLine(QPointF(x, middle), QPointF(x + 16, middle));
        p.setPen(text);
        const double w = fm.horizontalAdvance(label);
        p.drawText(QRectF(x + 21, fm.height() * 0.4, w + 4, fm.height()), Qt::AlignVCenter | Qt::AlignLeft, label);
        x += w + 40;
    };
    legend(palette().color(QPalette::Text), i18nc("@label legend", "Current"));
    legend(AverageColor, i18nc("@label legend", "Average"));
    legend(MaximumColor, i18nc("@label legend", "Maximum"));

    for (int dbm = -100; dbm <= int(TopDbm); dbm += 20) {
        const double y = yFor(dbm, levels);
        p.setPen(QPen(grid, 1, Qt::DashLine));
        p.drawLine(QPointF(levels.left(), y), QPointF(levels.right(), y));
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, levels.left() - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, QString::number(dbm));
    }
    if (m_networksShown) {
        paintNetworks(p, levels);
    }
    ChannelAxis::paint(p, m_band, levels, text);
    p.setPen(text);
    p.drawText(QRectF(levels.left(), time.top() - fm.height() * 1.15, levels.width(), fm.height()),
               Qt::AlignLeft | Qt::AlignVCenter,
               i18nc("@label above the lower part of the graph", "Over time, newest on top"));
    if (m_history.isEmpty()) {
        p.drawText(levels, Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
    } else {
        paintLevels(p, levels);
        if (time.height() > 5) {
            paintWaterfall(p, time);
        }
    }
    p.setPen(grid);
    p.setBrush(Qt::NoBrush);
    p.drawRect(levels);
    p.drawRect(time);
}

bool SweepGraph::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip) {
        return QWidget::event(event);
    }
    const auto *help = static_cast<QHelpEvent *>(event);
    const QRectF plot = levelPlot();
    const auto range = ChannelPlan::axisRange(m_band);
    const double mhz = range.lowMhz() + (help->pos().x() - plot.left()) / plot.width() * range.widthMhz;
    const Sweep &latest = m_history.latest();
    const qsizetype i = m_history.isEmpty() ? -1 : qRound((mhz * 1000 - latest.startKhz) * 1000 / latest.resolutionHz);
    if (i < 0 || i >= latest.dbm.size() || help->pos().y() < plot.top() || help->pos().y() > plot.bottom()) {
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    const QStringList lines{
        i18nc("@info:tooltip frequency", "<b>%1 MHz</b>", QString::number(latest.mhzAt(i), 'f', 1)),
        i18nc("@info:tooltip", "Current: %1", dbmText(latest.dbm.at(i))),
        i18nc("@info:tooltip", "Average: %1", dbmText(m_history.average().at(i))),
        i18nc("@info:tooltip", "Maximum: %1", dbmText(m_history.maximum().at(i))),
        i18nc("@info:tooltip percentage of the time", "In use: %1%", boundedRound(m_history.activePercent(i))),
    };
    QToolTip::showText(help->globalPos(), lines.join(u"<br/>"_s), this);
    return true;
}

// ---------------------------------------------------------------------------

SweepView::SweepView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter(Qt::Vertical, this);
    m_graph = new SweepGraph(split);
    m_table = new QTreeWidget(split);
    m_table->setObjectName(u"sweepTable"_s);
    m_table->setAccessibleName(i18nc("@info:accessible", "Spectrum per channel, as a table"));
    m_table->setRootIsDecorated(false);
    m_table->setAlternatingRowColors(true);
    m_table->setUniformRowHeights(true);
    m_table->setHeaderLabels({i18nc("@title:column", "Channel"),
                              i18nc("@title:column signal", "Average"),
                              i18nc("@title:column signal", "Maximum"),
                              i18nc("@title:column part of the time", "In Use"),
                              i18nc("@title:column", "Networks"),
                              i18nc("@title:column", "Remarks")});
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ChannelColumn, Qt::AscendingOrder);
    split->addWidget(m_graph);
    split->addWidget(m_table);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    layout->addWidget(split);
    refreshTable();
}

SweepGraph *SweepView::graph() const
{
    return m_graph;
}

void SweepView::setBand(Band band)
{
    m_band = band;
    m_graph->setBand(band);
    refreshTable();
}

void SweepView::clear()
{
    m_graph->clear();
    refreshTable();
}

void SweepView::add(const Sweep &sweep)
{
    const bool first = m_graph->history().isEmpty();
    m_graph->add(sweep);
    if (first) {
        refreshTable();
    }
}

void SweepView::setNetworks(const QList<BssInfo> &networks)
{
    m_networks = networks;
    m_graph->setNetworks(networks);
    refreshTable();
}

void SweepView::refreshTable()
{
    const auto channels = m_graph->history().channels(m_band, m_networks);
    const QTreeWidgetItem *current = m_table->currentItem();
    const int selected = current ? current->data(ChannelColumn, Qt::UserRole).toInt() : 0;
    QTreeWidgetItem *reselect = nullptr;
    QStringList description;
    m_table->setSortingEnabled(false);
    // The rows stay when the channels do, so that scrolling and reading are
    // not interrupted.
    QHash<int, NumberItem *> rows;
    for (int i = 0; i < m_table->topLevelItemCount(); ++i) {
        auto *item = static_cast<NumberItem *>(m_table->topLevelItem(i));
        rows.insert(item->data(ChannelColumn, Qt::UserRole).toInt(), item);
    }
    for (const auto &c : channels) {
        NumberItem *item = rows.take(c.channel);
        if (!item) {
            item = new NumberItem(m_table);
        }
        item->setNumber(ChannelColumn, QString::number(c.channel), c.channel);
        item->setTextAlignment(ChannelColumn, Qt::AlignLeft | Qt::AlignVCenter);
        item->setNumber(AverageColumn, dbmText(c.averageDbm), c.averageDbm);
        item->setNumber(MaximumColumn, dbmText(c.maximumDbm), c.maximumDbm);
        item->setNumber(ActiveColumn, i18nc("@item percentage", "%1%", boundedRound(c.activePercent)), c.activePercent);
        item->setNumber(NetworksColumn, QString::number(c.networks), c.networks);
        const QString remark = c.isUnexplained() ? i18nc("@info remark on a channel", "Signals without a network in sight: possible interference.") : QString();
        item->setText(RemarkColumn, remark);
        item->setToolTip(RemarkColumn, remark);
        item->setIcon(RemarkColumn, remark.isEmpty() ? QIcon() : QIcon::fromTheme(u"data-warning"_s));
        if (c.channel == selected) {
            reselect = item;
        }
        if (c.activePercent >= 10) {
            description << i18nc("@info:accessible channel, percentage of the time, signal",
                                 "Channel %1: in use %2% of the time, at most %3 dBm.",
                                 c.channel,
                                 boundedRound(c.activePercent),
                                 boundedRound(c.maximumDbm));
        }
        if (!remark.isEmpty()) {
            description << remark;
        }
    }
    qDeleteAll(rows);
    m_table->setSortingEnabled(true);
    if (reselect && m_table->currentItem() != reselect) {
        m_table->setCurrentItem(reselect);
    }
    for (int i = 0; i < RemarkColumn; ++i) {
        m_table->resizeColumnToContents(i);
    }
    if (description.isEmpty()) {
        description << (channels.isEmpty() ? i18nc("@info:accessible", "Nothing measured yet.") : i18nc("@info:accessible", "No signals in this band."));
    }
    const QString text = description.join(u' ');
    if (m_graph->accessibleDescription() != text) {
        m_graph->setAccessibleDescription(text);
    }
}
