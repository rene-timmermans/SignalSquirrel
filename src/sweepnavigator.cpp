// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweepnavigator.h"
#include "sweepgraph.h"
#include "waterfall.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include <algorithm>

using namespace Qt::StringLiterals;

SweepNavigator::SweepNavigator(SweepGraph *graph, QWidget *parent)
    : QWidget(parent)
    , m_graph(graph)
{
    setObjectName(u"sweepNavigator"_s);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    setAccessibleName(i18nc("@info:accessible", "Look back in time"));
    setToolTip(
        i18n("Everything measured in the last hour, the newest on top. Click or drag to look back; measuring goes on. With the keyboard: the arrow "
             "keys, Page Up and Page Down, and Home for the present."));
    connect(graph, &SweepGraph::periodChanged, this, qOverload<>(&QWidget::update));
}

qint64 SweepNavigator::range() const
{
    const auto &recording = m_graph->recording();
    const qint64 needed = std::max(recording.newestMs() - recording.oldestMs(), m_graph->span());
    for (int minutes : {5, 10, 15, 30}) {
        if (needed <= minutes * 60000LL) {
            return minutes * 60000LL;
        }
    }
    return SweepRecording::MaxMs;
}

QSize SweepNavigator::sizeHint() const
{
    return {130, 300};
}

QSize SweepNavigator::minimumSizeHint() const
{
    return {90, 120};
}

QRectF SweepNavigator::plot() const
{
    // As high as the graphs beside it.
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"00:00"_s) + 10;
    return QRectF(left, fm.height() * 0.7, width() - left - 4, height() - fm.height() * 2.4);
}

void SweepNavigator::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRectF area = plot();
    if (area.width() < 10 || area.height() < 20) {
        return;
    }
    p.fillRect(area, Waterfall::Background);
    const auto &recording = m_graph->recording();
    if (!recording.isEmpty()) {
        const QFontMetrics fm(font());
        const qint64 newest = recording.newestMs();
        const qint64 total = range();
        const auto yFor = [&](qint64 timeMs) {
            return area.top() + area.height() * double(newest - timeMs) / double(total);
        };
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(area, Waterfall::image(recording, newest, newest - total, int(area.height())));
        const qint64 step = total / 5;
        const QColor text = Waterfall::withAlpha(palette().color(QPalette::Text), 0.75f);
        for (qint64 moment = newest / step * step; moment > newest - total; moment -= step) {
            const double y = yFor(moment);
            p.setPen(QPen(Waterfall::withAlpha(Waterfall::Foreground, 0.3f), 1, Qt::DotLine));
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            p.setPen(text);
            p.drawText(QRectF(0, y - fm.height() / 2.0, area.left() - 5, fm.height()),
                       Qt::AlignRight | Qt::AlignVCenter,
                       QDateTime::fromMSecsSinceEpoch(moment).toString(u"HH:mm"_s));
        }
        // What is not shown is dimmed.
        const double top = std::max(area.top(), yFor(m_graph->end()));
        const double bottom = std::min(area.bottom(), yFor(m_graph->end() - m_graph->span()));
        const QColor dim = Waterfall::withAlpha(Waterfall::Background, 0.55f);
        p.fillRect(QRectF(area.topLeft(), QPointF(area.right(), top)), dim);
        p.fillRect(QRectF(QPointF(area.left(), bottom), area.bottomRight()), dim);
        p.setPen(QPen(m_graph->isLive() ? QColor(0x2e, 0xcc, 0x71) : QColor(0xf6, 0x74, 0x00), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(QPointF(area.left(), top), QPointF(area.right(), bottom)));
    }
    if (hasFocus()) {
        p.setPen(QPen(palette().color(QPalette::Highlight), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));
    }
}

void SweepNavigator::moveBy(double spans)
{
    m_graph->setEnd(m_graph->end() - qint64(spans * double(m_graph->span())));
}

void SweepNavigator::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        mouseMoveEvent(event);
    }
}

void SweepNavigator::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton) {
        // The middle of the period follows the pointer.
        const QRectF area = plot();
        const double age = (event->position().y() - area.top()) / area.height() * double(range());
        m_graph->setEnd(m_graph->recording().newestMs() - qint64(age) + m_graph->span() / 2);
    }
}

void SweepNavigator::wheelEvent(QWheelEvent *event)
{
    moveBy(-event->angleDelta().y() / 120.0 / 4);
    event->accept();
}

void SweepNavigator::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Up:
        moveBy(-0.1);
        break;
    case Qt::Key_Down:
        moveBy(0.1);
        break;
    case Qt::Key_PageUp:
        moveBy(-1);
        break;
    case Qt::Key_PageDown:
        moveBy(1);
        break;
    case Qt::Key_Home:
        m_graph->setEnd(m_graph->recording().newestMs());
        break;
    case Qt::Key_End:
        m_graph->setEnd(m_graph->recording().oldestMs());
        break;
    default:
        QWidget::keyPressEvent(event);
    }
}
