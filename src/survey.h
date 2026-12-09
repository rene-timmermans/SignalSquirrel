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

    QImage floorPlan() const;
    void setFloorPlan(const QImage &image);

    // Pixels per metre, 0 when not calibrated.
    double scale() const;
    void setScale(double pixelsPerMetre);

    const QList<MeasurementPoint> &points() const;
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
    double m_scale = 0;
    QList<MeasurementPoint> m_points;
    QHash<QString, BssInfo> m_catalogue;
    int m_nextId = 1;
    QList<SignalHistory::Series> m_timeGraph;
    QDateTime m_timeGraphEnd;
    bool m_modified = false;
};
