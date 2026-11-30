// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "survey.h"

#include <QColor>
#include <QImage>

namespace Heatmap
{
enum class Metric {
    StrongestSignal, // best BSS of the selected SSID
    SecondSignal, // second best BSS of the SSID: the roaming candidate
    ApOverlap, // number of BSSes of the SSID above the overlap threshold
    BssidSignal, // one specific BSS
    LinkSignal, // the signal of the associated link while measuring
};

enum class BandFilter {
    All,
    Band24,
    Band5,
    Band6
};

struct Settings {
    Metric metric = Metric::StrongestSignal;
    QString ssid;
    QString bssid;
    BandFilter band = BandFilter::All;
    double overlapThresholdDbm = -67.0;
    double radiusFraction = 0.18; // of the floor plan diagonal
};

bool isSignalMetric(Metric metric);

// Value of the metric at one measurement point; NaN when nothing applies.
double valueAt(const MeasurementPoint &point, const Settings &settings);

// Colour scale (Breeze palette): signal in dBm, or AP count.
QColor colorFor(double value, Metric metric);
QString formatValue(double value, Metric metric);
QImage legend(Metric metric, const QSize &size, const QFont &font, const QColor &textColor);

// Inverse distance weighted interpolation over the floor plan.
QImage render(const QSize &planSize, const QList<MeasurementPoint> &points, const Settings &settings);
}
