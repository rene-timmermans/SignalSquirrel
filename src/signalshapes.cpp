// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalshapes.h"

#include <KLocalizedString>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr int MaxPoints = 2000;
constexpr double DeepestDb = -60;

// Carriers with steep sides, this wide at the top.
QList<QPointF> carriers(const QList<double> &offsets, double halfTop, double halfFoot)
{
    QList<QPointF> line;
    for (double x : offsets) {
        line << QPointF(x - halfFoot, -60) << QPointF(x - halfTop, 0) << QPointF(x + halfTop, 0) << QPointF(x + halfFoot, -60);
    }
    return line;
}

// OFDM: a flat top with steep sides and low shoulders.
QList<QPointF> ofdm(double occupiedMhz, double channelMhz)
{
    const double half = occupiedMhz / 2;
    return {{-channelMhz * 0.85, -45}, {-channelMhz * 0.55, -25}, {-half, 0}, {half, 0}, {channelMhz * 0.55, -25}, {channelMhz * 0.85, -45}};
}
}

QList<SignalShape> SignalShapes::all()
{
    const QList<Band> low{Band::Band24};
    const QList<Band> both{Band::Band24, Band::Band5};
    QList<SignalShape> result;
    result << SignalShape{
        u"wifi-b"_s,
        i18nc("@item signal shape", "Wi-Fi, 802.11b"),
        i18n("A round hill of 22 MHz. Old and slow devices send like this, and many access points still send their beacons this way. Switching off the "
             "802.11b rates on the access point frees air time."),
        low,
        false,
        {2437},
        {{-22, -50}, {-15, -40}, {-12, -30}, {-11, -22}, {-8, -9}, {-5, -3}, {-2, 0}, {2, 0}, {5, -3}, {8, -9}, {11, -22}, {12, -30}, {15, -40}, {22, -50}}};
    result << SignalShape{u"wifi-20"_s,
                          i18nc("@item signal shape", "Wi-Fi, 20 MHz"),
                          i18n("A flat top with steep sides, about 17 MHz wide: every Wi-Fi generation after 802.11b. Put it on a channel with a network and "
                               "see whether the network explains the signal."),
                          both,
                          false,
                          {2437, 5180},
                          ofdm(17, 20)};
    result << SignalShape{u"wifi-40"_s,
                          i18nc("@item signal shape", "Wi-Fi, 40 MHz"),
                          i18n("Two channels together, a flat top of about 36 MHz. In 2.4 GHz that is nearly half of the band: set the access point to 20 MHz "
                               "there."),
                          both,
                          false,
                          {2447, 5190},
                          ofdm(36, 40)};
    result << SignalShape{u"wifi-80"_s,
                          i18nc("@item signal shape", "Wi-Fi, 80 MHz"),
                          i18n("Four channels together, a flat top of about 76 MHz. Fast, but where many access points are close together, narrower channels "
                               "leave more room."),
                          {Band::Band5},
                          false,
                          {5210},
                          ofdm(76, 80)};
    QList<double> hops;
    for (int mhz = 2402; mhz <= 2480; mhz += 3) {
        hops << mhz - 2441;
    }
    result << SignalShape{u"bluetooth"_s,
                          i18nc("@item signal shape", "Bluetooth"),
                          i18n("Narrow peaks that jump over the whole band, 1600 times per second: loose dots in the lower graph. Bluetooth avoids busy "
                               "channels itself and rarely causes trouble, unless there are many devices close by."),
                          low,
                          true,
                          {2441},
                          carriers(hops, 0.2, 0.9)};
    result << SignalShape{u"bluetooth-le"_s,
                          i18nc("@item signal shape", "Bluetooth LE beacons"),
                          i18n("Three fixed peaks, at 2402, 2426 and 2480 MHz: phones, watches, tags and sensors that make themselves known. They lie outside "
                               "channels 1, 6 and 11 for the most part and do no harm."),
                          low,
                          true,
                          {2426},
                          carriers({-24, 0, 54}, 0.5, 1.6)};
    result << SignalShape{
        u"zigbee"_s,
        i18nc("@item signal shape", "Zigbee or Thread"),
        i18n("A narrow hill of 2 MHz on one channel: smart lamps, sensors and thermostats. Short messages, so seldom a problem for Wi-Fi; the "
             "other way round, Wi-Fi does disturb Zigbee. Choose the Zigbee channels as axis to see which channel it is."),
        low,
        false,
        {2425},
        {{-3.5, -45}, {-2.5, -25}, {-1.5, -22}, {-1, -5}, {-0.5, 0}, {0.5, 0}, {1, -5}, {1.5, -22}, {2.5, -25}, {3.5, -45}}};
    result << SignalShape{u"microwave"_s,
                          i18nc("@item signal shape", "Microwave oven"),
                          i18n("A broad, ragged hill around 2450 to 2470 MHz, only while the oven is on, usually for a few minutes. It disturbs the higher "
                               "channels most: use channel 1 near a kitchen, or 5 GHz."),
                          low,
                          false,
                          {2458},
                          {{-40, -50}, {-28, -36}, {-18, -26}, {-10, -14}, {-5, -7}, {-2, -1}, {0, 0}, {3, -4}, {7, -9}, {12, -24}, {20, -42}, {24, -50}}};
    result << SignalShape{
        u"video"_s,
        i18nc("@item signal shape", "Analogue camera or video sender"),
        i18n("A high peak with lower ones about 6 MHz beside it, always on. It fills its part of the band completely, so Wi-Fi hardly gets a "
             "turn there. Replace the device or choose a channel far away from it."),
        both,
        false,
        {2432, 5800},
        {{-10, -50}, {-7, -30}, {-6, -18}, {-5, -30}, {-3, -20}, {-1, -5}, {0, 0}, {1, -5}, {3, -20}, {5, -30}, {6, -18}, {7, -30}, {10, -50}}};
    result << SignalShape{
        u"carrier"_s,
        i18nc("@item signal shape", "Continuous carrier"),
        i18n("One narrow peak that never stops: a straight vertical line in the lower graph. Often a defective device or a simple sender, such "
             "as an old baby monitor. Even a weak one can keep access points from sending."),
        both,
        false,
        {2450, 5500},
        carriers({0}, 0.2, 1)};
    return result;
}

QList<SignalShape> SignalShapes::in(Band band)
{
    QList<SignalShape> result;
    const auto shapes = all();
    for (const auto &shape : shapes) {
        if (shape.bands.contains(band)) {
            result << shape;
        }
    }
    return result;
}

SignalShape SignalShapes::fromMeasurement(const Sweep &sweep, Band band, double fromMhz, double toMhz)
{
    SignalShape shape;
    shape.own = true;
    shape.id = u"own-"_s + QUuid::createUuid().toString(QUuid::WithoutBraces);
    shape.bands = {band};
    if (fromMhz > toMhz) {
        std::swap(fromMhz, toMhz);
    }
    const double center = (fromMhz + toMhz) / 2;
    shape.centersMhz = {center};
    double top = -1000;
    double bottom = 1000;
    for (qsizetype i = 0; i < sweep.dbm.size() && shape.outline.size() < MaxPoints; ++i) {
        const double mhz = sweep.mhzAt(double(i) + 0.5);
        if (mhz >= fromMhz && mhz <= toMhz) {
            const double dbm = sweep.dbm.at(i);
            shape.outline << QPointF(mhz - center, dbm);
            top = std::max(top, dbm);
            bottom = std::min(bottom, dbm);
        }
    }
    constexpr double LeastDb = 3;
    if (shape.outline.size() < 3 || top - bottom < LeastDb) {
        shape.outline.clear();
        return shape;
    }
    for (QPointF &point : shape.outline) {
        point.setY(std::max(DeepestDb, point.y() - top));
    }
    return shape;
}

QByteArray SignalShapes::toJson(const QList<SignalShape> &shapes)
{
    QJsonArray list;
    for (const auto &shape : shapes) {
        QJsonArray outline;
        for (const QPointF &point : shape.outline) {
            outline << QJsonArray{point.x(), point.y()};
        }
        list << QJsonObject{{u"id"_s, shape.id},
                            {u"name"_s, shape.name},
                            {u"description"_s, shape.description},
                            {u"band"_s, int(shape.bands.value(0, Band::Unknown))},
                            {u"centerMhz"_s, shape.centersMhz.value(0)},
                            {u"outline"_s, outline}};
    }
    return QJsonDocument(QJsonObject{{u"version"_s, 1}, {u"shapes"_s, list}}).toJson();
}

bool SignalShapes::fromJson(const QByteArray &json, QList<SignalShape> *shapes)
{
    shapes->clear();
    const auto root = QJsonDocument::fromJson(json).object();
    if (root.value(u"version"_s).toInt() != 1 || !root.value(u"shapes"_s).isArray()) {
        return false;
    }
    const auto list = root.value(u"shapes"_s).toArray();
    for (const auto &value : list) {
        const auto object = value.toObject();
        SignalShape shape;
        shape.own = true;
        shape.id = object.value(u"id"_s).toString().left(MaxNameLength);
        shape.name = object.value(u"name"_s).toString().left(MaxNameLength).simplified();
        shape.description = object.value(u"description"_s).toString().left(MaxTextLength);
        const auto band = Band(object.value(u"band"_s).toInt());
        const double center = object.value(u"centerMhz"_s).toDouble();
        const auto outline = object.value(u"outline"_s).toArray();
        const bool known = std::any_of(shapes->cbegin(), shapes->cend(), [&shape](const SignalShape &other) {
            return other.id == shape.id;
        });
        if (known || !shape.id.startsWith("own-"_L1) || shape.name.isEmpty() || (band != Band::Band24 && band != Band::Band5)
            || bandFromFrequency(int(std::clamp(center, 0.0, 10000.0))) != band || outline.size() < 3 || outline.size() > MaxPoints) {
            continue;
        }
        shape.bands = {band};
        shape.centersMhz = {center};
        double before = -1000;
        for (const auto &item : outline) {
            const QPointF point(item.toArray().at(0).toDouble(before), item.toArray().at(1).toDouble(1));
            // From left to right, and nothing above the top.
            if (point.x() < before || point.x() > 1000 || point.y() > 0 || point.y() < DeepestDb) {
                shape.outline.clear();
                break;
            }
            before = point.x();
            shape.outline << point;
        }
        if (!shape.outline.isEmpty() && shape.outline.last().x() > shape.outline.first().x()) {
            *shapes << shape;
        }
        if (shapes->size() >= MaxOwn) {
            break;
        }
    }
    return true;
}
