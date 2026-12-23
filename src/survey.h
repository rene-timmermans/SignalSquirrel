// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "signalhistory.h"
#include "wifitypes.h"

#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointF>

struct SurveySample {
    QString bssid;
    QString ssid;
    int freqMhz = 0;
    double signalDbm = NAN;
};

struct MeasurementPoint {
    int id = 0;
    QPointF pos; // floor plan pixel coordinates
    QDateTime time;
    QList<SurveySample> samples;
    QString linkBssid;
    double linkSignalDbm = NAN;
    double linkTxBitrateMbps = 0;
};

// A site survey project: floor plan, measurement points and the BSS catalogue.
class Survey : public QObject
{
    Q_OBJECT
public:
    explicit Survey(QObject *parent = nullptr);

    void clear();

    QString name() const;
    void setName(const QString &name);

    // What a survey can hold. Saving stays below these limits, so a saved
    // survey always opens; loading refuses a file that exceeds them.
    static constexpr qint64 MaxFloorPlanPixels = 50'000'000;
    static constexpr int MaxPoints = 10'000;
    static constexpr int MaxSamplesPerPoint = 4096;
    static constexpr int MaxCatalogue = 20'000;
    static constexpr qint64 MaxFileBytes = qint64(512) * 1024 * 1024;

    QImage floorPlan() const;
    // An image above MaxFloorPlanPixels is scaled down to fit.
    void setFloorPlan(const QImage &image);
    // Reads an image file for setFloorPlan(), scaled down when it has more than
    // maxPixels; *originalSize is then the size in the file. Null with *error
    // when it cannot be read.
    static QImage readFloorPlan(const QString &path, QSize *originalSize, QString *error, qint64 maxPixels = MaxFloorPlanPixels);
    // The file that was loaded has a floor plan that cannot be read.
    bool isFloorPlanDamaged() const;

    // Pixels per metre, 0 when not calibrated.
    double scale() const;
    void setScale(double pixelsPerMetre);

    const QList<MeasurementPoint> &points() const;
    // The id of the new point, or -1 when the survey is full (MaxPoints).
    int addPoint(const QPointF &pos, const QList<BssInfo> &scan, const StationInfo &link);
    // Scan results recent enough to become samples of a measurement point.
    static int usableSampleCount(const QList<BssInfo> &scan);
    void removePoint(int id);
    const MeasurementPoint *point(int id) const;

    // Everything ever seen, keyed by BSSID (latest information wins).
    const QHash<QString, BssInfo> &catalogue() const;
    void updateCatalogue(const QList<BssInfo> &scan);
    QStringList ssids() const;

    // The Time Graph saved with the survey: series with point times relative
    // to timeGraphEnd() (0 or less). Not a change of the survey itself.
    const QList<SignalHistory::Series> &timeGraph() const;
    QDateTime timeGraphEnd() const;
    void setTimeGraph(const QList<SignalHistory::Series> &relative, const QDateTime &end);

    bool isModified() const;
    void setModified(bool modified);

    bool save(const QString &path, QString *error) const;
    bool load(const QString &path, QString *error);
    QByteArray saveToData() const;
    bool loadFromData(const QByteArray &data, QString *error);

Q_SIGNALS:
    void changed();
    void floorPlanChanged();
    void modifiedChanged(bool modified);

private:
    void touch();

    QString m_name;
    QImage m_floorPlan;
    bool m_floorPlanDamaged = false;
    double m_scale = 0;
    QList<MeasurementPoint> m_points;
    QHash<QString, BssInfo> m_catalogue;
    int m_nextId = 1;
    QList<SignalHistory::Series> m_timeGraph;
    QDateTime m_timeGraphEnd;
    bool m_modified = false;
};
