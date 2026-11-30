// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"
#include "testhelpers.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class SurveyTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void roundTrip()
    {
        Survey survey;
        QImage plan(40, 30, QImage::Format_ARGB32);
        plan.fill(Qt::white);
        survey.setFloorPlan(plan);
        survey.setName(QStringLiteral("Office"));

        BssInfo fresh = makeBss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Lab"), -50, true);
        BssInfo stale = makeBss(QStringLiteral("02:00:00:00:00:02"), QStringLiteral("Lab"), -60);
        stale.seenMsAgo = 20000;
        StationInfo link;
        link.valid = true;
        link.bssid = fresh.bssid;
        link.signalDbm = -51;
        const int id = survey.addPoint(QPointF(10, 12), {fresh, stale}, link);
        QVERIFY(survey.isModified());

        // Stale results are not sampled, but they are catalogued.
        QCOMPARE(survey.point(id)->samples.size(), 1);
        QCOMPARE(survey.catalogue().size(), 2);

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s.ssq"));
        QString error;
        QVERIFY2(survey.save(path, &error), qPrintable(error));

        Survey loaded;
        QVERIFY2(loaded.load(path, &error), qPrintable(error));
        QVERIFY(!loaded.isModified());
        QCOMPARE(loaded.name(), QStringLiteral("Office"));
        QCOMPARE(loaded.floorPlan().size(), QSize(40, 30));
        QCOMPARE(loaded.points().size(), 1);
        const auto &p = loaded.points().first();
        QCOMPARE(p.pos, QPointF(10, 12));
        QCOMPARE(p.linkBssid, fresh.bssid);
        QCOMPARE(p.linkSignalDbm, -51.0);
        QCOMPARE(p.samples.first().signalDbm, -50.0);
        const BssInfo cat = loaded.catalogue().value(fresh.bssid);
        QVERIFY(cat.ft());
        QCOMPARE(cat.mobilityDomain, 0x1234);
        QCOMPARE(loaded.ssids(), QStringList{QStringLiteral("Lab")});

        // New points continue numbering after the loaded ones.
        QVERIFY(loaded.addPoint(QPointF(1, 1), {fresh}, {}) > id);
    }

    void removePoint()
    {
        Survey survey;
        const int a = survey.addPoint(QPointF(1, 1), {}, {});
        const int b = survey.addPoint(QPointF(2, 2), {}, {});
        survey.removePoint(a);
        QCOMPARE(survey.points().size(), 1);
        QCOMPARE(survey.points().first().id, b);
        QVERIFY(!survey.point(a));
    }

    void rejectsForeignAndNewerFiles()
    {
        Survey survey;
        QString error;
        QVERIFY(!survey.loadFromData("not json", &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!survey.loadFromData(R"({"format":"other","version":1})", &error));
        QVERIFY(!survey.loadFromData(R"({"format":"signalsquirrel","version":99})", &error));
        QVERIFY(survey.loadFromData(R"({"format":"signalsquirrel","version":1})", &error));
    }

    void nullSignalsSurvive()
    {
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":1,"points":[{"id":3,"x":1,"y":2,"linkSignal":null,
            "samples":[{"bssid":"a","ssid":"s","freq":2412,"signal":null}]}]})";
        QVERIFY(survey.loadFromData(json, &error));
        QVERIFY(std::isnan(survey.points().first().linkSignalDbm));
        QVERIFY(std::isnan(survey.points().first().samples.first().signalDbm));
        // Saving NaN must produce valid JSON again.
        QVERIFY(!QJsonDocument::fromJson(survey.saveToData()).isNull());
    }
};

QTEST_MAIN(SurveyTest)
#include "surveytest.moc"
