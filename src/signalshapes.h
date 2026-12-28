// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wispy.h"

#include <QList>
#include <QPointF>
#include <QString>

// What well-known transmitters look like on a spectrum analyser. Drawn from
// the published properties of the signals: bandwidth, channels and hopping.
struct SignalShape {
    QString id;
    QString name;
    // How to recognise it and what to do about it.
    QString description;
    QList<Band> bands;
    // The signal is always in the same place, so only its strength moves.
    bool fixed = false;
    // Where it starts, per band in the order of the bands.
    QList<double> centersMhz;
    // MHz from the centre and dB from the top, from left to right.
    QList<QPointF> outline;
    // Made by the user from a measurement.
    bool own = false;

    double centerIn(Band band) const
    {
        return centersMhz.value(bands.indexOf(band));
    }
    double lowMhz(Band band) const
    {
        return centerIn(band) + (outline.isEmpty() ? 0 : outline.first().x());
    }
    double highMhz(Band band) const
    {
        return centerIn(band) + (outline.isEmpty() ? 0 : outline.last().x());
    }
};

namespace SignalShapes
{
QList<SignalShape> all();
QList<SignalShape> in(Band band);

constexpr int MaxOwn = 200;
constexpr int MaxNameLength = 60;
constexpr int MaxTextLength = 1000;
// The part between two frequencies of a line in the graph, given per step of
// the sweep. Without an outline when nothing of it stands out.
SignalShape fromMeasurement(const Sweep &sweep, Band band, double fromMhz, double toMhz);

QByteArray toJson(const QList<SignalShape> &shapes);
// Leaves out what is not a shape; false when it is no list of shapes at all.
bool fromJson(const QByteArray &json, QList<SignalShape> *shapes);
}
