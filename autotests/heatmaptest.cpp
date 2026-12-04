// SPDX-License-Identifier: GPL-3.0-or-later
#include "heatmap.h"

#include <QFont>
#include <QTest>

namespace
{
MeasurementPoint point(QPointF pos, QList<SurveySample> samples, double link = NAN)
{
    MeasurementPoint p;
    p.pos = pos;
    p.samples = samples;
    p.linkSignalDbm = link;
    return p;
}
const QString A = QStringLiteral("02:00:00:00:00:0a");
const QString B = QStringLiteral("02:00:00:00:00:0b");
const QString C = QStringLiteral("02:00:00:00:00:0c");
}

class HeatmapTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void metrics()
    {
        const auto p =
            point(QPointF(0, 0), {{A, QStringLiteral("Lab"), 5180, -50}, {B, QStringLiteral("Lab"), 5200, -66}, {C, QStringLiteral("Guest"), 2412, -40}}, -52);
        Heatmap::Settings s;
        s.ssid = QStringLiteral("Lab");
        QCOMPARE(Heatmap::valueAt(p, s), -50.0);
        s.metric = Heatmap::Metric::SecondSignal;
        QCOMPARE(Heatmap::valueAt(p, s), -66.0);
        s.metric = Heatmap::Metric::ApOverlap;
        QCOMPARE(Heatmap::valueAt(p, s), 2.0);
        s.overlapThresholdDbm = -60;
        QCOMPARE(Heatmap::valueAt(p, s), 1.0);
        s.metric = Heatmap::Metric::LinkSignal;
        QCOMPARE(Heatmap::valueAt(p, s), -52.0);
        s.metric = Heatmap::Metric::BssidSignal;
        s.bssid = C;
        QCOMPARE(Heatmap::valueAt(p, s), -40.0);
        s.bssid = QStringLiteral("missing");
        QVERIFY(std::isnan(Heatmap::valueAt(p, s)));

        // All networks, 2.4 GHz only.
        s = {};
        s.band = Heatmap::BandFilter::Band24;
        QCOMPARE(Heatmap::valueAt(p, s), -40.0);
        // Single AP: no roaming candidate.
        s.metric = Heatmap::Metric::SecondSignal;
        QCOMPARE(Heatmap::valueAt(p, s), -100.0);
    }

    void oneAccessPointIsCountedOnce()
    {
        // One dual band access point with two SSIDs per radio: four BSSIDs.
        const QString radio5a = QStringLiteral("02:11:22:33:44:50");
        const QString radio5b = QStringLiteral("06:11:22:33:44:50");
        const QString radio24a = QStringLiteral("02:11:22:33:44:40");
        const QString radio24b = QStringLiteral("06:11:22:33:44:40");
        const auto single = point(QPointF(0, 0),
                                  {{radio5a, QStringLiteral("Lab"), 5180, -45},
                                   {radio5b, QStringLiteral("Guest"), 5180, -45},
                                   {radio24a, QStringLiteral("Lab"), 2412, -40},
                                   {radio24b, QStringLiteral("Guest"), 2412, -40}});
        Heatmap::Settings s;
        s.metric = Heatmap::Metric::SecondSignal;
        QCOMPARE(Heatmap::valueAt(single, s), -100.0);
        s.ssid = QStringLiteral("Lab");
        QCOMPARE(Heatmap::valueAt(single, s), -100.0);
        s.metric = Heatmap::Metric::ApOverlap;
        QCOMPARE(Heatmap::valueAt(single, s), 1.0);
        s.ssid.clear();
        QCOMPARE(Heatmap::valueAt(single, s), 1.0);

        // A second access point in the same band is a real candidate.
        auto two = single;
        two.samples << SurveySample{QStringLiteral("02:11:22:33:55:50"), QStringLiteral("Lab"), 5200, -62};
        s.metric = Heatmap::Metric::SecondSignal;
        QCOMPARE(Heatmap::valueAt(two, s), -100.0); // strongest is 2.4 GHz, no second 2.4 GHz radio
        s.band = Heatmap::BandFilter::Band5;
        QCOMPARE(Heatmap::valueAt(two, s), -62.0);
        s.metric = Heatmap::Metric::ApOverlap;
        QCOMPARE(Heatmap::valueAt(two, s), 2.0);
    }

    void colours()
    {
        QCOMPARE(Heatmap::colorFor(-120, Heatmap::Metric::StrongestSignal), Heatmap::colorFor(-90, Heatmap::Metric::StrongestSignal));
        QCOMPARE(Heatmap::colorFor(-10, Heatmap::Metric::StrongestSignal), Heatmap::colorFor(-45, Heatmap::Metric::StrongestSignal));
        QVERIFY(Heatmap::colorFor(-85, Heatmap::Metric::StrongestSignal) != Heatmap::colorFor(-55, Heatmap::Metric::StrongestSignal));
        QCOMPARE(Heatmap::formatValue(NAN, Heatmap::Metric::StrongestSignal), QStringLiteral("–"));
        QCOMPARE(Heatmap::formatValue(-61.6, Heatmap::Metric::StrongestSignal), QStringLiteral("-62 dBm"));
        QCOMPARE(Heatmap::formatValue(3, Heatmap::Metric::ApOverlap), QStringLiteral("3"));
    }

    void renderCoversMeasuredArea()
    {
        const QSize size(300, 200);
        Heatmap::Settings s;
        s.radiusFraction = 0.1; // about 36 px
        const QImage img = Heatmap::render(size, {point(QPointF(50, 50), {{A, QStringLiteral("Lab"), 5180, -50}})}, s);
        QCOMPARE(img.size(), size);
        QVERIFY(qAlpha(img.pixel(50, 50)) > 200);
        QCOMPARE(qAlpha(img.pixel(250, 150)), 0);
    }

    void legendNarrowerThanItsLabels()
    {
        // Labels wider than the legend once made std::clamp's upper bound
        // fall below the lower bound (undefined behaviour).
        QFont font;
        font.setPixelSize(40);
        const QImage legend = Heatmap::legend(Heatmap::Metric::StrongestSignal, QSize(12, 60), font, Qt::black);
        QVERIFY(!legend.isNull());
    }

    void renderWithoutPointsIsTransparent()
    {
        const QImage img = Heatmap::render(QSize(10, 10), {}, {});
        QCOMPARE(img.size(), QSize(10, 10));
        QCOMPARE(qAlpha(img.pixel(5, 5)), 0);
        QVERIFY(Heatmap::render(QSize(), {}, {}).isNull());
    }
};

QTEST_MAIN(HeatmapTest)
#include "heatmaptest.moc"
