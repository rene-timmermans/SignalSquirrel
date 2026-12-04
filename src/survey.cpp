// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"

#include <KLocalizedString>

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
// Version 2: mobilityDomain in wire order (SSQ-008); version 1 files are converted on load.
constexpr int FormatVersion = 2;
constexpr int MaxSampleAgeMs = 10000;

QJsonValue numberOrNull(double v)
{
    return std::isnan(v) ? QJsonValue() : QJsonValue(v);
}

double numberOrNan(const QJsonValue &v)
{
    return v.isDouble() ? v.toDouble() : NAN;
}

// Survey files come from other people: every number is checked before use (SSQ-003).
constexpr double MinSignalDbm = -150;
constexpr double MaxSignalDbm = 30;
constexpr double MaxCoordinate = 1e6;
// A floor plan is held several times (survey, view, heatmap, export); a file
// must not be able to make that run into gigabytes.
constexpr qint64 MaxFloorPlanPixels = 50'000'000;
// Point ids above this are reassigned, so m_nextId cannot overflow.
constexpr int MaxPointId = 1 << 30;

// A signal in dBm, NaN when missing or not plausible.
double signalOrNan(const QJsonValue &v)
{
    const double d = numberOrNan(v);
    return (std::isfinite(d) && d >= MinSignalDbm && d <= MaxSignalDbm) ? d : NAN;
}

bool plausibleCoordinate(double v)
{
    return std::isfinite(v) && std::fabs(v) <= MaxCoordinate;
}
} // namespace

Survey::Survey(QObject *parent)
    : QObject(parent)
{
}

void Survey::clear()
{
    m_name.clear();
    m_floorPlan = QImage();
    m_scale = 0;
    m_points.clear();
    m_catalogue.clear();
    m_nextId = 1;
    Q_EMIT floorPlanChanged();
    Q_EMIT changed();
    setModified(false);
}

QString Survey::name() const
{
    return m_name;
}

void Survey::setName(const QString &name)
{
    m_name = name;
    touch();
}

QImage Survey::floorPlan() const
{
    return m_floorPlan;
}

void Survey::setFloorPlan(const QImage &image)
{
    m_floorPlan = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    Q_EMIT floorPlanChanged();
    touch();
}

double Survey::scale() const
{
    return m_scale;
}

void Survey::setScale(double pixelsPerMetre)
{
    m_scale = pixelsPerMetre;
    touch();
}

const QList<MeasurementPoint> &Survey::points() const
{
    return m_points;
}

int Survey::usableSampleCount(const QList<BssInfo> &scan)
{
    return int(std::count_if(scan.cbegin(), scan.cend(), [](const BssInfo &bss) {
        return bss.seenMsAgo <= MaxSampleAgeMs && !std::isnan(bss.signalDbm);
    }));
}

int Survey::addPoint(const QPointF &pos, const QList<BssInfo> &scan, const StationInfo &link)
{
    MeasurementPoint p;
    p.id = m_nextId++;
    p.pos = pos;
    p.time = QDateTime::currentDateTime();
    for (const auto &bss : scan) {
        if (bss.seenMsAgo > MaxSampleAgeMs || std::isnan(bss.signalDbm)) {
            continue;
        }
        p.samples << SurveySample{bss.bssid, bss.ssid, bss.freqMhz, bss.signalDbm};
    }
    if (link.valid) {
        p.linkBssid = link.bssid;
        p.linkSignalDbm = link.signalDbm;
        p.linkTxBitrateMbps = link.txBitrateMbps;
    }
    updateCatalogue(scan);
    m_points << p;
    touch();
    return p.id;
}

void Survey::removePoint(int id)
{
    const auto removed = m_points.removeIf([id](const MeasurementPoint &p) {
        return p.id == id;
    });
    if (removed) {
        touch();
    }
}

const MeasurementPoint *Survey::point(int id) const
{
    for (const auto &p : m_points) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

const QHash<QString, BssInfo> &Survey::catalogue() const
{
    return m_catalogue;
}

void Survey::updateCatalogue(const QList<BssInfo> &scan)
{
    for (const auto &bss : scan) {
        m_catalogue.insert(bss.bssid, bss);
    }
}

QStringList Survey::ssids() const
{
    QStringList result;
    for (const auto &bss : m_catalogue) {
        if (!bss.ssid.isEmpty() && !result.contains(bss.ssid)) {
            result << bss.ssid;
        }
    }
    result.sort(Qt::CaseInsensitive);
    return result;
}

bool Survey::isModified() const
{
    return m_modified;
}

void Survey::setModified(bool modified)
{
    if (m_modified != modified) {
        m_modified = modified;
        Q_EMIT modifiedChanged(modified);
    }
}

void Survey::touch()
{
    Q_EMIT changed();
    setModified(true);
}

bool Survey::save(const QString &path, QString *error) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    file.write(saveToData());
    if (!file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

QByteArray Survey::saveToData() const
{
    QJsonObject root;
    root[u"format"_s] = u"signalsquirrel"_s;
    root[u"version"_s] = FormatVersion;
    root[u"name"_s] = m_name;
    root[u"scale"_s] = m_scale;

    if (!m_floorPlan.isNull()) {
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        m_floorPlan.save(&buffer, "PNG");
        root[u"floorPlan"_s] = QString::fromLatin1(png.toBase64());
    }

    QJsonArray points;
    for (const auto &p : m_points) {
        QJsonArray samples;
        for (const auto &s : p.samples) {
            samples.append(QJsonObject{
                {u"bssid"_s, s.bssid},
                {u"ssid"_s, s.ssid},
                {u"freq"_s, s.freqMhz},
                {u"signal"_s, numberOrNull(s.signalDbm)},
            });
        }
        points.append(QJsonObject{
            {u"id"_s, p.id},
            {u"x"_s, p.pos.x()},
            {u"y"_s, p.pos.y()},
            {u"time"_s, p.time.toUTC().toString(Qt::ISODateWithMs)}, // with "Z": unambiguous in any time zone
            {u"linkBssid"_s, p.linkBssid},
            {u"linkSignal"_s, numberOrNull(p.linkSignalDbm)},
            {u"linkTxBitrate"_s, p.linkTxBitrateMbps},
            {u"samples"_s, samples},
        });
    }
    root[u"points"_s] = points;

    QJsonArray catalogue;
    for (const auto &b : m_catalogue) {
        catalogue.append(QJsonObject{
            {u"bssid"_s, b.bssid},
            {u"ssid"_s, b.ssid},
            {u"freq"_s, b.freqMhz},
            {u"width"_s, b.widthMhz},
            {u"center"_s, b.centerFreqMhz},
            {u"phy"_s, b.phy},
            {u"privacy"_s, b.privacy},
            {u"rsn"_s, b.rsn},
            {u"wpa1"_s, b.wpa1},
            {u"akms"_s, QJsonArray::fromStringList(b.akms)},
            {u"rrm"_s, b.rrm},
            {u"rrmNeighborReport"_s, b.rrmNeighborReport},
            {u"rrmBeaconReport"_s, b.rrmBeaconReport},
            {u"btm"_s, b.btm},
            {u"mdie"_s, b.mdiePresent},
            {u"mobilityDomain"_s, b.mobilityDomain},
            {u"ftOverDs"_s, b.ftOverDs},
            {u"stations"_s, b.stationCount},
            {u"utilization"_s, b.channelUtilization},
        });
    }
    root[u"catalogue"_s] = catalogue;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool Survey::load(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return loadFromData(file.readAll(), error);
}

bool Survey::loadFromData(const QByteArray &data, QString *error)
{
    QJsonParseError parseError;
    const auto doc = QJsonDocument::fromJson(data, &parseError);
    if (doc.isNull()) {
        if (error) {
            *error = parseError.errorString();
        }
        return false;
    }
    const auto root = doc.object();
    if (root[u"format"_s].toString() != u"signalsquirrel"_s) {
        if (error) {
            *error = i18n("This is not a SignalSquirrel survey.");
        }
        return false;
    }
    const int version = root[u"version"_s].toInt();
    if (version > FormatVersion) {
        if (error) {
            *error = i18n("This survey was saved by a newer version of SignalSquirrel.");
        }
        return false;
    }

    QImage plan;
    QByteArray planData = QByteArray::fromBase64(root[u"floorPlan"_s].toString().toLatin1());
    if (!planData.isEmpty()) {
        QBuffer buffer(&planData);
        QImageReader reader(&buffer, "PNG");
        const QSize size = reader.size();
        if (size.isValid() && qint64(size.width()) * size.height() > MaxFloorPlanPixels) {
            if (error) {
                *error = i18n("The floor plan in this survey is too large (%1 × %2 pixels).", size.width(), size.height());
            }
            return false;
        }
        plan = reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    }

    m_name = root[u"name"_s].toString();
    m_scale = root[u"scale"_s].toDouble();
    if (!std::isfinite(m_scale) || m_scale < 0) {
        m_scale = 0;
    }
    m_floorPlan = plan;

    m_points.clear();
    m_nextId = 1;
    QSet<int> usedIds;
    const auto points = root[u"points"_s].toArray();
    for (const auto &v : points) {
        const auto o = v.toObject();
        MeasurementPoint p;
        p.id = o[u"id"_s].toInt();
        const double x = o[u"x"_s].toDouble(NAN);
        const double y = o[u"y"_s].toDouble(NAN);
        if (!plausibleCoordinate(x) || !plausibleCoordinate(y)) {
            continue; // a point without a usable position cannot be drawn
        }
        p.pos = QPointF(x, y);
        // Ids must be unique and positive, removePoint() relies on it.
        if (p.id <= 0 || p.id >= MaxPointId || usedIds.contains(p.id)) {
            p.id = 0;
        }
        // UTC since 0.4.3; older files have local time without an offset, which stays local.
        p.time = QDateTime::fromString(o[u"time"_s].toString(), Qt::ISODateWithMs).toLocalTime();
        p.linkBssid = o[u"linkBssid"_s].toString();
        p.linkSignalDbm = signalOrNan(o[u"linkSignal"_s]);
        p.linkTxBitrateMbps = o[u"linkTxBitrate"_s].toDouble();
        if (!std::isfinite(p.linkTxBitrateMbps) || p.linkTxBitrateMbps < 0 || p.linkTxBitrateMbps > 1e6) {
            p.linkTxBitrateMbps = 0;
        }
        const auto samples = o[u"samples"_s].toArray();
        for (const auto &sv : samples) {
            const auto so = sv.toObject();
            p.samples << SurveySample{so[u"bssid"_s].toString(), cleanSsid(so[u"ssid"_s].toString()), so[u"freq"_s].toInt(), signalOrNan(so[u"signal"_s])};
        }
        if (p.id != 0) {
            usedIds.insert(p.id);
            m_nextId = std::max(m_nextId, p.id + 1);
        }
        m_points << p;
    }

    for (auto &p : m_points) {
        if (p.id == 0) {
            p.id = m_nextId++;
        }
    }

    m_catalogue.clear();
    const auto catalogue = root[u"catalogue"_s].toArray();
    for (const auto &v : catalogue) {
        const auto o = v.toObject();
        BssInfo b;
        b.bssid = o[u"bssid"_s].toString();
        b.ssid = cleanSsid(o[u"ssid"_s].toString());
        b.freqMhz = o[u"freq"_s].toInt();
        b.channel = channelFromFrequency(b.freqMhz);
        b.widthMhz = o[u"width"_s].toInt(20);
        if (b.widthMhz != 20 && b.widthMhz != 40 && b.widthMhz != 80 && b.widthMhz != 160 && b.widthMhz != 320) {
            b.widthMhz = 20;
        }
        b.centerFreqMhz = o[u"center"_s].toInt(0);
        if (b.centerFreqMhz < 2400 || b.centerFreqMhz > 7200) {
            b.centerFreqMhz = 0; // unknown; also keeps the span arithmetic in range
        }
        b.phy = o[u"phy"_s].toString();
        b.privacy = o[u"privacy"_s].toBool();
        b.rsn = o[u"rsn"_s].toBool();
        b.wpa1 = o[u"wpa1"_s].toBool();
        const auto akms = o[u"akms"_s].toArray();
        for (const auto &a : akms) {
            b.akms << a.toString();
            if (a.toString().startsWith(u"FT-"_s)) {
                b.ftAkm = true;
            }
        }
        b.rrm = o[u"rrm"_s].toBool();
        b.rrmNeighborReport = o[u"rrmNeighborReport"_s].toBool();
        b.rrmBeaconReport = o[u"rrmBeaconReport"_s].toBool();
        b.btm = o[u"btm"_s].toBool();
        b.mdiePresent = o[u"mdie"_s].toBool();
        b.mobilityDomain = o[u"mobilityDomain"_s].toInt(-1);
        if (version < 2 && b.mobilityDomain >= 0) {
            b.mobilityDomain = ((b.mobilityDomain & 0xff) << 8) | ((b.mobilityDomain >> 8) & 0xff);
        }
        b.ftOverDs = o[u"ftOverDs"_s].toBool();
        b.stationCount = o[u"stations"_s].toInt(-1);
        b.channelUtilization = o[u"utilization"_s].toInt(-1);
        if (b.channelUtilization > 100) {
            b.channelUtilization = -1;
        }
        m_catalogue.insert(b.bssid, b);
    }

    Q_EMIT floorPlanChanged();
    Q_EMIT changed();
    setModified(false);
    return true;
}
