// SPDX-License-Identifier: GPL-3.0-or-later
#include "utilizationgraph.h"
#include "sweepgraph.h"
#include "waterfall.h"

#include <KLocalizedString>

#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>

using namespace Qt::StringLiterals;

UtilizationGraph::UtilizationGraph(SweepGraph *graph, QWidget *parent)
    : QWidget(parent)
    , m_graph(graph)
    , m_threshold(SweepHistory::ActiveDbm)
{
    setObjectName(u"utilizationGraph"_s);
    setAccessibleName(i18nc("@info:accessible", "Utilization per frequency"));
    connect(graph, &SweepGraph::periodChanged, this, qOverload<>(&QWidget::update));
}

void UtilizationGraph::setThreshold(int dbm)
{
    m_threshold = dbm;
    update();
}

int UtilizationGraph::threshold() const
{
    return m_threshold;
}

QSize UtilizationGraph::sizeHint() const
{
    return {900, 150};
}

QSize UtilizationGraph::minimumSizeHint() const
{
    return {200, 60};
}

QRectF UtilizationGraph::plot() const
{
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"100%"_s) + 12;
    return QRectF(left, fm.height() * 0.6, width() - left - 14, height() - fm.height() * 2.2);
}

void UtilizationGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRectF area = plot();
    if (area.width() < 50 || area.height() < 15) {
        return;
    }
    const QFontMetrics fm(font());
    const QColor text = Waterfall::withAlpha(palette().color(QPalette::Text), 0.75f);
    const QPen grid(Waterfall::withAlpha(Waterfall::Foreground, 0.25f), 1, Qt::DotLine);
    p.fillRect(area, Waterfall::Background);
    const int step = area.height() > fm.height() * 5.5 ? 25 : 50;
    for (int percent = 0; percent <= 100; percent += step) {
        const double y = area.bottom() - area.height() * percent / 100;
        p.setPen(grid);
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, area.left() - 6, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter,
                   i18nc("@item percentage", "%1%", percent));
    }
    const double low = m_graph->lowMhz();
    const double perMhz = area.width() / (m_graph->highMhz() - low);
    const auto ticks = m_graph->frequencyTicks(int(area.width() / (fm.horizontalAdvance(u"0000"_s) * 2.0)));
    double lastRight = -1e9;
    for (const auto &tick : ticks) {
        const double x = area.left() + (tick.position - low) * perMhz;
        p.setPen(grid);
        p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
        const double w = fm.horizontalAdvance(tick.label);
        if (x - w / 2 > lastRight + 3) {
            p.setPen(text);
            p.drawText(QRectF(x - w / 2 - 2, area.bottom() + 3, w + 4, fm.height()), Qt::AlignCenter, tick.label);
            lastRight = x + w / 2;
        }
    }
    const auto &history = m_graph->history();
    const auto steps = history.latest().dbm.size();
    if (history.isEmpty() || steps == 0) {
        return;
    }
    p.setPen(Qt::NoPen);
    const double width = area.width() / double(steps);
    for (qsizetype i = 0; i < steps; ++i) {
        const double percent = history.percentFrom(i, m_threshold);
        const double high = area.height() * percent / 100;
        p.fillRect(QRectF(area.left() + double(i) * width, area.bottom() - high, width + 0.5, high), SweepGraph::densityColor(std::max(percent, 5.0)));
    }
}

bool UtilizationGraph::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip) {
        return QWidget::event(event);
    }
    const auto *help = static_cast<QHelpEvent *>(event);
    const QRectF area = plot();
    const auto &history = m_graph->history();
    if (history.isEmpty() || !area.contains(help->pos())) {
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    const auto steps = history.latest().dbm.size();
    const auto i = std::clamp<qsizetype>(qsizetype((help->pos().x() - area.left()) / area.width() * double(steps)), 0, steps - 1);
    const QStringList lines{
        i18nc("@info:tooltip frequency", "<b>%1 MHz</b>", QString::number(history.latest().mhzAt(double(i)), 'f', 1)),
        i18nc("@info:tooltip percentage of the time, signal",
              "%1% of the time at %2 dBm or more",
              boundedRound(history.percentFrom(i, m_threshold)),
              m_threshold),
    };
    QToolTip::showText(help->globalPos(), lines.join(u"<br/>"_s), this);
    return true;
}
