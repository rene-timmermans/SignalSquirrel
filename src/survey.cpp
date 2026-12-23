// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"

#include <KLocalizedString>

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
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
constexpr int MaxFreqMhz = 100'000; // 60 GHz Wi-Fi included
constexpr int MaxAkms = 32;
// Point ids above this are reassigned, so m_nextId cannot overflow.
constexpr int MaxPointId = 1 << 30;

// The saved Time Graph: at most the series and samples a live hour can hold.
constexpr int MaxTimeGraphSeries = 3 * SignalHistory::MaxSeriesPerBand;
constexpr int MaxTimeGraphPoints = 7200; // one per half second for an hour

QString bandKey(Band band)
{
    switch (band) {
    case Band::Band24:
        return u"2.4"_s;
    case Band::Band5:
        return u"5"_s;
    case Band::Band6:
        return u"6"_s;
    case Band::Unknown:
        break;
    }
    return QString();
}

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

// A BSSID, or empty for anything that is not one. It ends up in tooltips,
// lists and exports, so no other text gets in.
QString bssidOrEmpty(const QJsonValue &v)
{
    const QString text = v.toString().toLower();
    return isMacAddress(text) ? text : QString();
}

// A short technical name ("ax", "FT-SAE", "802.1X-SHA256"), or empty. By form
// and not from a list, so a name a later version adds survives.
QString nameOrEmpty(const QJsonValue &v)
{
    static const QRegularExpression form(u"\\A[A-Za-z0-9./+_ -]{1,32}\\z"_s);
    const QString text = v.toString();
    return form.match(text).hasMatch() ? text : QString();
}

int intInRange(const QJsonValue &v, int low, int high, int otherwise)
{
    const int i = v.toInt(otherwise);
    return i >= low && i <= high ? i : otherwise;
}

// The largest size with the same shape that has at most maxPixels.
QSize fittingSize(QSize size, qint64 maxPixels)
{
    const double pixels = double(size.width()) * size.height();
    if (pixels <= double(maxPixels)) {
        return size;
    }
    const double factor = std::sqrt(double(maxPixels) / pixels);
    return {std::max(1, int(size.width() * factor)), std::max(1, int(size.height() * factor))};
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
    m_floorPlanDamaged = false;
    m_scale = 0;
    m_points.clear();
    m_catalogue.clear();
    m_nextId = 1;
    m_timeGraph.clear();
    m_timeGraphEnd = QDateTime();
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
    // Scaled before the conversion to 32 bit, which would need the most memory.
    const QSize size = fittingSize(image.size(), MaxFloorPlanPixels);
    m_floorPlan = (size == image.size() ? image : image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation))
                      .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    m_floorPlanDamaged = false;
    Q_EMIT floorPlanChanged();
    touch();
}

QImage Survey::readFloorPlan(const QString &path, QSize *originalSize, QString *error, qint64 maxPixels)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize stored = reader.size(); // invalid when the format does not tell
    const QSize wanted = stored.isValid() ? fittingSize(stored, maxPixels) : stored;
    if (wanted != stored) {
        reader.setScaledSize(wanted);
    }
    QImage image = reader.read();
    if (image.isNull()) {
        *error = reader.errorString();
        return {};
    }
    if (wanted != stored) {
        *originalSize = stored;
    } else if (const QSize fitting = fittingSize(image.size(), maxPixels); fitting != image.size()) {
        *originalSize = image.size();
        image = image.scaled(fitting, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

bool Survey::isFloorPlanDamaged() const
{
    return m_floorPlanDamaged;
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
    if (m_points.size() >= MaxPoints) {
        return -1;
    }
    MeasurementPoint p;
    p.id = m_nextId++;
    p.pos = pos;
    p.time = QDateTime::currentDateTime();
    for (const auto &bss : scan) {
        if (bss.seenMsAgo > MaxSampleAgeMs || std::isnan(bss.signalDbm)) {
            continue;
        }
        if (p.samples.size() >= MaxSamplesPerPoint) {
            break;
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
        // Full only after a flood of made-up access points; known ones are still updated.
        if (m_catalogue.size() < MaxCatalogue || m_catalogue.contains(bss.bssid)) {
            m_catalogue.insert(bss.bssid, bss);
        }
    }
}

QStringList Survey::ssids() const
{
    QSet<QString> names;
    for (const auto &bss : m_catalogue) {
        if (!bss.ssid.isEmpty()) {
            names.insert(bss.ssid);
        }
    }
    QStringList result(names.cbegin(), names.cend());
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

    if (!m_timeGraph.isEmpty()) {
        QJsonArray series;
        for (const auto &s : m_timeGraph) {
            QJsonArray points; // time and signal after each other, to keep the file small
            for (const auto &p : s.points) {
                points.append(p.timestampMs);
                points.append(p.signalDbm);
            }
            series.append(QJsonObject{
                {u"bssid"_s, s.bssid},
                {u"ssid"_s, s.ssid},
                {u"channel"_s, s.channel},
                {u"band"_s, bandKey(s.band)},
                {u"associated"_s, s.associated},
                {u"points"_s, points},
            });
        }
        root[u"timeGraph"_s] = QJsonObject{
            {u"end"_s, m_timeGraphEnd.toUTC().toString(Qt::ISODateWithMs)},
            {u"series"_s, series},
        };
    }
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
    if (file.size() > MaxFileBytes) {
        if (error) {
            *error = i18n("This survey is too large to open.");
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

    const auto points = root[u"points"_s].toArray();
    const auto catalogue = root[u"catalogue"_s].toArray();
    const bool tooManySamples = std::any_of(points.begin(), points.end(), [](const QJsonValue &p) {
        return p[u"samples"_s].toArray().size() > MaxSamplesPerPoint;
    });
    if (points.size() > MaxPoints || catalogue.size() > MaxCatalogue || tooManySamples) {
        if (error) {
            *error = i18n("This survey is too large to open.");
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

    m_name = root[u"name"_s].toString().left(1000);
    m_scale = root[u"scale"_s].toDouble();
    if (!std::isfinite(m_scale) || m_scale < 0) {
        m_scale = 0;
    }
    m_floorPlan = plan;
    m_floorPlanDamaged = plan.isNull() && !root[u"floorPlan"_s].toString().isEmpty();

    m_points.clear();
    m_nextId = 1;
    QSet<int> usedIds;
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
        p.linkBssid = bssidOrEmpty(o[u"linkBssid"_s]);
        p.linkSignalDbm = signalOrNan(o[u"linkSignal"_s]);
        p.linkTxBitrateMbps = o[u"linkTxBitrate"_s].toDouble();
        if (!std::isfinite(p.linkTxBitrateMbps) || p.linkTxBitrateMbps < 0 || p.linkTxBitrateMbps > 1e6) {
            p.linkTxBitrateMbps = 0;
        }
        const auto samples = o[u"samples"_s].toArray();
        for (const auto &sv : samples) {
            const auto so = sv.toObject();
            const QString bssid = bssidOrEmpty(so[u"bssid"_s]);
            if (!bssid.isEmpty()) {
                p.samples << SurveySample{bssid,
                                          cleanSsid(so[u"ssid"_s].toString()),
                                          intInRange(so[u"freq"_s], 0, MaxFreqMhz, 0),
                                          signalOrNan(so[u"signal"_s])};
            }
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
    for (const auto &v : catalogue) {
        const auto o = v.toObject();
        BssInfo b;
        b.bssid = bssidOrEmpty(o[u"bssid"_s]);
        if (b.bssid.isEmpty()) {
            continue;
        }
        b.ssid = cleanSsid(o[u"ssid"_s].toString());
        b.freqMhz = intInRange(o[u"freq"_s], 0, MaxFreqMhz, 0);
        b.channel = channelFromFrequency(b.freqMhz);
        b.widthMhz = o[u"width"_s].toInt(20);
        if (b.widthMhz != 20 && b.widthMhz != 40 && b.widthMhz != 80 && b.widthMhz != 160 && b.widthMhz != 320) {
            b.widthMhz = 20;
        }
        b.centerFreqMhz = o[u"center"_s].toInt(0);
        if (b.centerFreqMhz < 2400 || b.centerFreqMhz > 7200) {
            b.centerFreqMhz = 0; // unknown; also keeps the span arithmetic in range
        }
        b.phy = nameOrEmpty(o[u"phy"_s]);
        b.privacy = o[u"privacy"_s].toBool();
        b.rsn = o[u"rsn"_s].toBool();
        b.wpa1 = o[u"wpa1"_s].toBool();
        const auto akms = o[u"akms"_s].toArray();
        for (const auto &a : akms) {
            const QString akm = nameOrEmpty(a);
            if (akm.isEmpty() || b.akms.size() >= MaxAkms) {
                continue;
            }
            b.akms << akm;
            if (akm.startsWith(u"FT-"_s)) {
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
        b.stationCount = intInRange(o[u"stations"_s], 0, 0xFFFF, -1);
        b.channelUtilization = intInRange(o[u"utilization"_s], 0, 100, -1);
        m_catalogue.insert(b.bssid, b);
    }

    // Since 1.0; older versions ignore it.
    m_timeGraph.clear();
    m_timeGraphEnd = QDateTime();
    const auto timeGraph = root[u"timeGraph"_s].toObject();
    const auto series = timeGraph[u"series"_s].toArray();
    for (const auto &v : series) {
        if (m_timeGraph.size() >= MaxTimeGraphSeries) {
            break;
        }
        const auto o = v.toObject();
        SignalHistory::Series s;
        s.bssid = bssidOrEmpty(o[u"bssid"_s]);
        s.ssid = cleanSsid(o[u"ssid"_s].toString());
        s.channel = o[u"channel"_s].toInt();
        s.associated = o[u"associated"_s].toBool();
        const QString band = o[u"band"_s].toString();
        for (const Band b : {Band::Band24, Band::Band5, Band::Band6}) {
            if (band == bandKey(b)) {
                s.band = b;
            }
        }
        if (s.bssid.isEmpty() || band != bandKey(s.band) || s.channel <= 0 || s.channel > 255) {
            continue;
        }
        const auto points = o[u"points"_s].toArray();
        for (qsizetype i = 0; i + 1 < points.size() && s.points.size() < MaxTimeGraphPoints; i += 2) {
            const double t = points.at(i).toDouble(NAN);
            const double dbm = signalOrNan(points.at(i + 1));
            // Within the saved hour, in order, with a plausible signal.
            if (!std::isfinite(t) || t > 0 || t < -double(SignalHistory::MaxAgeMs) || std::isnan(dbm)
                || (!s.points.isEmpty() && qint64(t) <= s.points.constLast().timestampMs)) {
                continue;
            }
            s.points.append({qint64(t), dbm});
        }
        if (!s.points.isEmpty()) {
            m_timeGraph << s;
        }
    }
    if (!m_timeGraph.isEmpty()) {
        m_timeGraphEnd = QDateTime::fromString(timeGraph[u"end"_s].toString(), Qt::ISODateWithMs).toLocalTime();
    }

    Q_EMIT floorPlanChanged();
    Q_EMIT changed();
    setModified(false);
    return true;
}

const QList<SignalHistory::Series> &Survey::timeGraph() const
{
    return m_timeGraph;
}

QDateTime Survey::timeGraphEnd() const
{
    return m_timeGraphEnd;
}

void Survey::setTimeGraph(const QList<SignalHistory::Series> &relative, const QDateTime &end)
{
    m_timeGraph = relative;
    m_timeGraphEnd = end;
}
