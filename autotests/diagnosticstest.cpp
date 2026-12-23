// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics.h"
#include "testhelpers.h"

#include <QElapsedTimer>
#include <QTest>

namespace
{
QHash<QString, BssInfo> catalogue(const QList<BssInfo> &list)
{
    QHash<QString, BssInfo> out;
    for (const auto &b : list) {
        out.insert(b.bssid, b);
    }
    return out;
}

bool has(const QList<Finding> &findings, Finding::Severity severity, const QString &needle)
{
    return std::any_of(findings.cbegin(), findings.cend(), [&](const Finding &f) {
        return f.severity == severity && f.title.contains(needle);
    });
}

MeasurementPoint point(int id, std::initializer_list<double> signals)
{
    MeasurementPoint p;
    p.id = id;
    int i = 0;
    for (double s : signals) {
        p.samples << SurveySample{QStringLiteral("02:00:00:00:00:%1").arg(i++, 2, 10, QLatin1Char('0')), QStringLiteral("Lab"), 5180, s};
    }
    return p;
}
} // namespace

class DiagnosticsTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void consistentNetworkIsOk()
    {
        const auto f = Diagnostics::analyse(
            catalogue({makeBss(QStringLiteral("a"), QStringLiteral("Lab"), -50, true), makeBss(QStringLiteral("b"), QStringLiteral("Lab"), -60, true)}),
            {},
            {},
            {},
            -67);
        QVERIFY(has(f, Finding::Ok, QStringLiteral("802.11r advertised by all 2")));
        QVERIFY(has(f, Finding::Ok, QStringLiteral("802.11k")));
        QVERIFY(has(f, Finding::Ok, QStringLiteral("802.11v")));
        QVERIFY(!has(f, Finding::Warning, QString()));
        QVERIFY(!has(f, Finding::Error, QString()));
    }

    void manyNetworksAndPointsStayFast()
    {
        // The work grows with the samples, not with networks times points.
        QHash<QString, BssInfo> all;
        for (int i = 0; i < 5000; ++i) {
            const QString bssid = QStringLiteral("02:00:00:00:%1:%2").arg(i >> 8, 2, 16, QLatin1Char('0')).arg(i & 0xff, 2, 16, QLatin1Char('0'));
            all.insert(bssid, makeBss(bssid, QStringLiteral("Net%1").arg(i), -50));
        }
        QList<MeasurementPoint> points;
        for (int i = 0; i < 5000; ++i) {
            points << point(i + 1, {-50, -80});
        }
        all.insert(QStringLiteral("02:00:00:00:00:00"), makeBss(QStringLiteral("02:00:00:00:00:00"), QStringLiteral("Lab"), -50));
        QElapsedTimer timer;
        timer.start();
        const auto f = Diagnostics::analyse(all, points, {}, {}, -67);
        QVERIFY2(timer.elapsed() < 10000, qPrintable(QString::number(timer.elapsed())));
        // How 5000 is grouped depends on the version of KI18n.
        QVERIFY(has(f, Finding::Ok, QStringLiteral("Coverage above -67 dBm at all")));
    }

    void inconsistentFeatures()
    {
        const auto f = Diagnostics::analyse(catalogue({makeBss(QStringLiteral("a"), QStringLiteral("Lab"), -50, true, true, true),
                                                       makeBss(QStringLiteral("b"), QStringLiteral("Lab"), -60, false, false, false)}),
                                            {},
                                            {},
                                            {},
                                            -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("802.11r inconsistent")));
        QVERIFY(has(f, Finding::Warning, QStringLiteral("802.11k (Radio Resource Measurement) inconsistent")));
        QVERIFY(has(f, Finding::Warning, QStringLiteral("802.11v (BSS Transition Management) inconsistent")));
    }

    void ftMisconfiguration()
    {
        BssInfo mdieOnly = makeBss(QStringLiteral("a"), QStringLiteral("Lab"), -50);
        mdieOnly.mdiePresent = true;
        mdieOnly.mobilityDomain = 1;
        BssInfo akmOnly = makeBss(QStringLiteral("b"), QStringLiteral("Lab"), -50);
        akmOnly.ftAkm = true;
        const auto f = Diagnostics::analyse(catalogue({mdieOnly, akmOnly}), {}, {}, {}, -67);
        QVERIFY(has(f, Finding::Error, QStringLiteral("Mobility Domain present without")));
        QVERIFY(has(f, Finding::Error, QStringLiteral("FT key management without")));
    }

    void multipleMobilityDomains()
    {
        BssInfo a = makeBss(QStringLiteral("a"), QStringLiteral("Lab"), -50, true);
        BssInfo b = makeBss(QStringLiteral("b"), QStringLiteral("Lab"), -50, true);
        b.mobilityDomain = 0x9999;
        const auto f = Diagnostics::analyse(catalogue({a, b}), {}, {}, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("Multiple mobility domains")));
    }

    void enterpriseWithoutFtIsWarning()
    {
        BssInfo a = makeBss(QStringLiteral("a"), QStringLiteral("Corp"), -50);
        a.akms = {QStringLiteral("802.1X")};
        BssInfo b = a;
        b.bssid = QStringLiteral("b");
        auto f = Diagnostics::analyse(catalogue({a, b}), {}, {}, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("802.11r (Fast Transition) not enabled")));

        // The same with PSK is informational.
        f = Diagnostics::analyse(
            catalogue({makeBss(QStringLiteral("a"), QStringLiteral("Home"), -50), makeBss(QStringLiteral("b"), QStringLiteral("Home"), -50)}),
            {},
            {},
            {},
            -67);
        QVERIFY(has(f, Finding::Info, QStringLiteral("802.11r (Fast Transition) not enabled")));
    }

    void noPingPongWhenSlowOrForward()
    {
        auto roam = [](const QString &from, const QString &to, qint64 t) {
            RoamRecord r;
            r.fromBssid = from;
            r.toBssid = to;
            r.timestampMs = t;
            r.monotonicMs = t;
            r.durationMs = 20;
            r.authAlgorithm = 2;
            return r;
        };
        // Back after 60 s is normal movement; a -> b -> c is not ping-pong.
        auto f =
            Diagnostics::analyse({}, {}, {roam(QStringLiteral("a"), QStringLiteral("b"), 0), roam(QStringLiteral("b"), QStringLiteral("a"), 60000)}, {}, -67);
        QVERIFY(!has(f, Finding::Warning, QStringLiteral("Ping-pong")));
        f = Diagnostics::analyse({}, {}, {roam(QStringLiteral("a"), QStringLiteral("b"), 0), roam(QStringLiteral("b"), QStringLiteral("c"), 5000)}, {}, -67);
        QVERIFY(!has(f, Finding::Warning, QStringLiteral("Ping-pong")));
        // Wall clock jumped back 20 s, monotonic gap is 5 s: still ping-pong.
        // (monotonic 0 means "unknown", so start at 1000)
        RoamRecord back = roam(QStringLiteral("b"), QStringLiteral("a"), 6000);
        back.timestampMs = -20000;
        f = Diagnostics::analyse({}, {}, {roam(QStringLiteral("a"), QStringLiteral("b"), 1000), back}, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("Ping-pong")));
    }

    void highUtilisation()
    {
        BssInfo a = makeBss(QStringLiteral("a"), QStringLiteral("Lab"), -50);
        a.channelUtilization = 85;
        const auto f = Diagnostics::analyse(catalogue({a}), {}, {}, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("High channel utilisation")));
    }

    void coverageFromSurvey()
    {
        const auto cat = catalogue({makeBss(QStringLiteral("02:00:00:00:00:00"), QStringLiteral("Lab"), -50),
                                    makeBss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Lab"), -50)});
        const QList<MeasurementPoint> points{point(1, {-50, -80}), point(2, {-55, -82}), point(3, {-75, -85}), point(4, {-60, -79})};
        const auto f = Diagnostics::analyse(cat, points, {}, {}, -67);
        QVERIFY(has(f, Finding::Error, QStringLiteral("Weak coverage at 1 of 4")));
        QVERIFY(has(f, Finding::Info, QStringLiteral("Little roaming overlap")));
    }

    void coverageCountsPointsWithoutTheNetwork()
    {
        const auto cat = catalogue({makeBss(QStringLiteral("02:00:00:00:00:00"), QStringLiteral("Lab"), -50)});
        QList<MeasurementPoint> points;
        for (int i = 1; i <= 8; ++i) {
            points << point(i, {-50});
        }
        // Two spots where only another network is heard, one where the scan found nothing.
        for (int i = 9; i <= 10; ++i) {
            MeasurementPoint other;
            other.id = i;
            other.samples << SurveySample{QStringLiteral("02:00:00:00:00:99"), QStringLiteral("Other"), 2412, -40};
            points << other;
        }
        MeasurementPoint empty;
        empty.id = 11;
        points << empty;
        const auto f = Diagnostics::analyse(cat, points, {}, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("Weak coverage at 2 of 10")));
        QVERIFY(!has(f, Finding::Ok, QStringLiteral("Coverage above")));
    }

    void coverageTextsUseSingularAndPlural()
    {
        // Review N14: "At 1 point", "At 2 points".
        const auto cat = catalogue({makeBss(QStringLiteral("02:00:00:00:00:00"), QStringLiteral("Lab"), -50)});
        for (const int missing : {1, 2}) {
            QList<MeasurementPoint> points;
            for (int i = 1; i <= 8; ++i) {
                points << point(i, {-50});
            }
            for (int i = 0; i < missing; ++i) {
                MeasurementPoint other;
                other.id = 100 + i;
                other.samples << SurveySample{QStringLiteral("02:00:00:00:00:99"), QStringLiteral("Other"), 2412, -40};
                points << other;
            }
            const auto f = Diagnostics::analyse(cat, points, {}, {}, -67);
            const QString expected = missing == 1 ? QStringLiteral("At 1 point the network") : QStringLiteral("At 2 points the network");
            QVERIFY2(std::any_of(f.cbegin(),
                                 f.cend(),
                                 [&](const Finding &finding) {
                                     return finding.detail.contains(expected);
                                 }),
                     qPrintable(expected));
        }
    }

    void dualBandAccessPointIsNotSeveral()
    {
        // One access point on 2.4 and 5 GHz: nothing to roam to, so no
        // roaming feature findings.
        BssInfo a = makeBss(QStringLiteral("02:11:22:33:44:50"), QStringLiteral("Home"), -45);
        a.rrm = a.rrmNeighborReport = a.btm = false;
        BssInfo b = a;
        b.bssid = QStringLiteral("02:11:22:33:44:40");
        b.freqMhz = 2412;
        b.channel = 1;
        auto f = Diagnostics::analyse(catalogue({a, b}), {}, {}, {}, -67);
        QVERIFY(!has(f, Finding::Info, QStringLiteral("not advertised")));
        QVERIFY(!has(f, Finding::Info, QStringLiteral("802.11r (Fast Transition) not enabled")));

        // A second access point in the same band is.
        BssInfo c = a;
        c.bssid = QStringLiteral("02:11:22:33:55:50");
        c.freqMhz = 5200;
        c.channel = 40;
        f = Diagnostics::analyse(catalogue({a, b, c}), {}, {}, {}, -67);
        QVERIFY(has(f, Finding::Info, QStringLiteral("not advertised")));
    }

    void ftCheckDoesNotDependOnOrder()
    {
        BssInfo open = makeBss(QStringLiteral("a"), QStringLiteral("Mixed"), -50);
        open.rsn = false;
        open.akms.clear();
        const BssInfo secured = makeBss(QStringLiteral("b"), QStringLiteral("Mixed"), -50);
        for (const auto &list : {QList<BssInfo>{open, secured}, QList<BssInfo>{secured, open}}) {
            QHash<QString, BssInfo> cat;
            for (const auto &b : list) {
                cat.insert(b.bssid, b);
            }
            const auto f = Diagnostics::analyse(cat, {}, {}, {}, -67);
            QVERIFY(has(f, Finding::Info, QStringLiteral("802.11r (Fast Transition) not enabled")));
        }
    }

    void noPingPongWithUnknownAccessPoints()
    {
        auto roam = [](const QString &from, const QString &to, qint64 t) {
            RoamRecord r;
            r.fromBssid = from;
            r.toBssid = to;
            r.timestampMs = t;
            r.monotonicMs = t;
            r.durationMs = 20;
            r.authAlgorithm = 2;
            return r;
        };
        const auto f = Diagnostics::analyse({}, {}, {roam(QString(), QStringLiteral("a"), 1000), roam(QStringLiteral("a"), QString(), 5000)}, {}, -67);
        QVERIFY(!has(f, Finding::Warning, QStringLiteral("Ping-pong")));
    }

    void roamFindings()
    {
        auto roam = [](const QString &from, const QString &to, qint64 t, qint64 duration, int alg) {
            RoamRecord r;
            r.fromBssid = from;
            r.toBssid = to;
            r.timestampMs = t;
            r.durationMs = duration;
            r.authAlgorithm = alg;
            return r;
        };
        RoamRecord failed = roam(QStringLiteral("a"), QStringLiteral("c"), 50000, 30, 0);
        failed.success = false;
        const QList<RoamRecord> roams{roam(QStringLiteral("a"), QStringLiteral("b"), 1000, 250, 0),
                                      roam(QStringLiteral("b"), QStringLiteral("a"), 5000, 20, 2),
                                      roam(QStringLiteral("a"), QStringLiteral("b"), 9000, 20, 2),
                                      failed};
        const auto f = Diagnostics::analyse({}, {}, roams, {}, -67);
        QVERIFY(has(f, Finding::Warning, QStringLiteral("Slow roam (250 ms)")));
        QVERIFY(has(f, Finding::Warning, QStringLiteral("Ping-pong")));
        QVERIFY(has(f, Finding::Error, QStringLiteral("Roam to c failed")));
        QVERIFY(has(f, Finding::Info, QStringLiteral("3 roams, average 96 ms")));
        // One warning per AP pair, even though a-b-a-b reverses twice.
        QCOMPARE(std::count_if(f.cbegin(),
                               f.cend(),
                               [](const Finding &x) {
                                   return x.title.startsWith(QStringLiteral("Ping-pong"));
                               }),
                 1);
        // Most severe first.
        QCOMPARE(f.first().severity, Finding::Error);
    }
};

QTEST_GUILESS_MAIN(DiagnosticsTest)
#include "diagnosticstest.moc"
