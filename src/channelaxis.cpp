// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelaxis.h"
#include "channelplan.h"

#include <QFontMetrics>
#include <QPainter>

#include <algorithm>
#include <array>

double ChannelAxis::xFor(double mhz, Band band, const QRectF &plot)
{
    const auto range = ChannelPlan::axisRange(band);
    return plot.left() + plot.width() * (mhz - range.lowMhz()) / double(range.widthMhz);
}

void ChannelAxis::paint(QPainter &p, Band band, const QRectF &plot, const QColor &text)
{
    const QFontMetrics fm(p.font());
    double lastRight = -1e9;
    const auto channels = ChannelPlan::axisChannels(band);
    p.setPen(QPen(text, 1));
    for (int channel : channels) {
        const double center = xFor(ChannelPlan::frequencyOf(band, channel), band, plot);
        const QString label = QString::number(channel);
        const double w = fm.horizontalAdvance(label);
        p.drawLine(QPointF(center, plot.bottom()), QPointF(center, plot.bottom() + 4));
        if (center - w / 2 > lastRight + 3) {
            p.drawText(QRectF(center - w / 2 - 2, plot.bottom() + 5, w + 4, fm.height()), Qt::AlignCenter, label);
            lastRight = center + w / 2;
        }
    }
}

QColor ChannelAxis::heat(double percent)
{
    static const std::array<QColor, 5> stops{QColor(0x1b, 0x2a, 0x49),
                                             QColor(0x1f, 0x78, 0xb4),
                                             QColor(0x2e, 0xcc, 0x71),
                                             QColor(0xf1, 0xc4, 0x0f),
                                             QColor(0xe7, 0x4c, 0x3c)};
    const double position = std::clamp(percent, 0.0, 100.0) / 100 * double(stops.size() - 1);
    const auto index = std::min(size_t(position), stops.size() - 2);
    const double t = position - double(index);
    const QColor &a = stops.at(index);
    const QColor &b = stops.at(index + 1);
    return QColor(qRound(a.red() + t * (b.red() - a.red())), qRound(a.green() + t * (b.green() - a.green())), qRound(a.blue() + t * (b.blue() - a.blue())));
}
