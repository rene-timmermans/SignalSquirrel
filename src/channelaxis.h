// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QColor>
#include <QList>
#include <QRectF>

class QPainter;

// The frequency axis with channel numbers shared by the spectrum graphs.
namespace ChannelAxis
{
double xFor(double mhz, Band band, const QRectF &plot);
// Ticks and channel numbers below the plot.
void paint(QPainter &p, Band band, const QRectF &plot, const QColor &text);
// Between the colours in the list, evenly spread from 0 to 1.
QColor gradient(const QList<QColor> &stops, double position);
// From dark blue (0) by way of green and yellow to red (100).
QColor heat(double percent);
}
