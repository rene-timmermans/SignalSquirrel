// SPDX-License-Identifier: GPL-3.0-or-later
#include "survey.h"
#include "filenames.h"
#include "pdfplan.h"
#include "testhelpers.h"

#include <QBuffer>
#include <QColor>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

class SurveyTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void timeGraphIsSavedWithTheSurvey()
    {
        // The Time Graph goes with the survey, is no change of its own, and
        // a hostile file cannot put more in it than a live hour holds.
        Survey survey;
        QSignalSpy changed(&survey, &Survey::changed);
        SignalHistory::Series s;
        s.bssid = QStringLiteral("02:00:00:00:00:01");
        s.ssid = QStringLiteral("Office");
        s.channel = 36;
        s.band = Band::Band5;
        s.associated = true;
        s.points = {{-60000, -58}, {-30000, -61.5}, {0, -60}};
        const QDateTime end(QDate(2026, 12, 9), QTime(11, 30), QTimeZone::UTC);
        survey.setTimeGraph({s}, end);
        QVERIFY(!survey.isModified());
        QCOMPARE(changed.size(), 0);

        Survey reopened;
        QVERIFY(reopened.loadFromData(survey.saveToData(), nullptr));
        QCOMPARE(reopened.timeGraph().size(), 1);
        const auto &r = reopened.timeGraph().first();
        QCOMPARE(r.bssid, s.bssid);
        QCOMPARE(r.ssid, s.ssid);
        QCOMPARE(r.channel, 36);
        QCOMPARE(r.band, Band::Band5);
        QVERIFY(r.associated);
        QCOMPARE(r.points.size(), 3);
        QCOMPARE(r.points.at(1).timestampMs, -30000);
        QCOMPARE(r.points.at(1).signalDbm, -61.5);
        QCOMPARE(reopened.timeGraphEnd(), end.toLocalTime());

        // Without one, nothing is written; a cleared survey has none.
        Survey plain;
        QVERIFY(!QJsonDocument::fromJson(plain.saveToData()).object().contains(QStringLiteral("timeGraph")));
        reopened.clear();
        QVERIFY(reopened.timeGraph().isEmpty());

        // Hostile: bad bands, channels, times out of the hour or out of order,
        // implausible signals, and far too many series and points.
        QJsonArray series;
        QJsonArray many;
        for (int i = 0; i < 9000; ++i) {
            many.append(-3600000 + i * 100);
            many.append(-60);
        }
        series.append(QJsonObject{{QStringLiteral("bssid"), QStringLiteral("02:00:00:00:00:02")},
                                  {QStringLiteral("channel"), 1},
                                  {QStringLiteral("band"), QStringLiteral("2.4")},
                                  {QStringLiteral("points"), many}});
        series.append(QJsonObject{{QStringLiteral("bssid"), QStringLiteral("02:00:00:00:00:03")},
                                  {QStringLiteral("channel"), 1},
                                  {QStringLiteral("band"), QStringLiteral("60")},
                                  {QStringLiteral("points"), QJsonArray{0, -50}}});
        series.append(QJsonObject{{QStringLiteral("bssid"), QStringLiteral("02:00:00:00:00:04")},
                                  {QStringLiteral("channel"), 9999},
                                  {QStringLiteral("band"), QStringLiteral("5")},
                                  {QStringLiteral("points"), QJsonArray{0, -50}}});
        series.append(
            QJsonObject{{QStringLiteral("bssid"), QStringLiteral("02:00:00:00:00:05")},
                        {QStringLiteral("channel"), 6},
                        {QStringLiteral("band"), QStringLiteral("2.4")},
                        {QStringLiteral("points"), QJsonArray{5000, -50, -4000000, -50, -2000, 1e300, -3000, -70, -3000, -71, -4000, -72, -1000, -73, 0}}});
        for (int i = 0; i < 1000; ++i) {
            series.append(QJsonObject{
                {QStringLiteral("bssid"), QStringLiteral("02:00:00:01:%1:%2").arg(i >> 8, 2, 16, QLatin1Char('0')).arg(i & 0xff, 2, 16, QLatin1Char('0'))},
                {QStringLiteral("channel"), 1},
                {QStringLiteral("band"), QStringLiteral("2.4")},
                {QStringLiteral("points"), QJsonArray{0, -80}}});
        }
        QJsonObject root = QJsonDocument::fromJson(plain.saveToData()).object();
        root[QStringLiteral("timeGraph")] = QJsonObject{{QStringLiteral("end"), QStringLiteral("garbage")}, {QStringLiteral("series"), series}};
        Survey hostile;
        QVERIFY(hostile.loadFromData(QJsonDocument(root).toJson(), nullptr));
        QCOMPARE(hostile.timeGraph().size(), 3 * SignalHistory::MaxSeriesPerBand);
        QCOMPARE(hostile.timeGraph().at(0).points.size(), 7200);
        const auto &odd = hostile.timeGraph().at(1);
        QCOMPARE(odd.bssid, QStringLiteral("02:00:00:00:00:05"));
        QCOMPARE(odd.points.size(), 2); // -3000 and -1000; the rest is out of range, implausible or out of order
        QCOMPARE(odd.points.at(0).timestampMs, -3000);
        QCOMPARE(odd.points.at(1).timestampMs, -1000);
        QVERIFY(!hostile.timeGraphEnd().isValid());
    }

    void saveNameGetsItsExtension()
    {
        // Review B6 and N13: the extension is added to a name with a dot, and
        // replacing an existing file with the full name needs a confirmation.
        QTemporaryDir tmp;
        const QString base = tmp.filePath(QStringLiteral("survey v1.2"));
        QStringList asked;
        auto answer = [&asked](bool replace) {
            return [&asked, replace](const QString &existing) {
                asked << existing;
                return replace;
            };
        };
        QCOMPARE(FileNames::withSuffix(base, QStringLiteral("ssq"), answer(true)), base + QStringLiteral(".ssq"));
        QVERIFY(asked.isEmpty()); // nothing to replace yet
        QCOMPARE(FileNames::withSuffix(base + QStringLiteral(".SSQ"), QStringLiteral("ssq"), answer(false)), base + QStringLiteral(".SSQ"));
        QCOMPARE(FileNames::withSuffix(QString(), QStringLiteral("ssq"), answer(false)), QString());

        QFile existing(base + QStringLiteral(".ssq"));
        QVERIFY(existing.open(QIODevice::WriteOnly));
        existing.close();
        QCOMPARE(FileNames::withSuffix(base, QStringLiteral("ssq"), answer(false)), QString());
        QCOMPARE(asked, QStringList{existing.fileName()});
        QCOMPARE(FileNames::withSuffix(base, QStringLiteral("ssq"), answer(true)), existing.fileName());
        QCOMPARE(asked.size(), 2);
    }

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
        // PNG decoding may choose RGB32 for an opaque ARGB32 source. Compare
        // pixels in the same format, as the installed-package probe does.
        QCOMPARE(loaded.floorPlan().convertToFormat(plan.format()), plan);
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

    void timesAreSavedInUtc()
    {
        Survey survey;
        const int id = survey.addPoint(QPointF(5, 5), {makeBss(QStringLiteral("02:00:00:00:00:01"), QStringLiteral("Lab"), -50)}, {});
        const QDateTime taken = survey.point(id)->time;
        const QByteArray data = survey.saveToData();
        const auto saved = QJsonDocument::fromJson(data).object().value(QStringLiteral("points")).toArray().first().toObject();
        QVERIFY(saved.value(QStringLiteral("time")).toString().endsWith(u'Z'));

        Survey loaded;
        QString error;
        QVERIFY2(loaded.loadFromData(data, &error), qPrintable(error));
        const QDateTime time = loaded.points().first().time;
        QCOMPARE(time.timeSpec(), Qt::LocalTime);
        QCOMPARE(time.toMSecsSinceEpoch(), taken.toMSecsSinceEpoch());

        // Files from before 0.4.3 have local time without an offset.
        QJsonObject root = QJsonDocument::fromJson(data).object();
        QJsonArray points = root.value(QStringLiteral("points")).toArray();
        QJsonObject old = points.first().toObject();
        old.insert(QStringLiteral("time"), QStringLiteral("2026-06-01T12:30:00.000"));
        points.replace(0, old);
        root.insert(QStringLiteral("points"), points);
        Survey legacy;
        QVERIFY2(legacy.loadFromData(QJsonDocument(root).toJson(), &error), qPrintable(error));
        QCOMPARE(legacy.points().first().time, QDateTime(QDate(2026, 6, 1), QTime(12, 30)));
    }

    void everyPublishedFormatOpens_data()
    {
        QTest::addColumn<QString>("version");
        // The survey written by every published release (data/surveys/README.md).
        const QStringList versions{QStringLiteral("0.2.0"),
                                   QStringLiteral("0.2.1"),
                                   QStringLiteral("0.3.0"),
                                   QStringLiteral("0.3.1"),
                                   QStringLiteral("0.4.0"),
                                   QStringLiteral("0.4.1"),
                                   QStringLiteral("0.4.2"),
                                   QStringLiteral("0.4.3"),
                                   QStringLiteral("0.5.0"),
                                   QStringLiteral("0.5.1"),
                                   QStringLiteral("1.0.0"),
                                   QStringLiteral("1.1.0"),
                                   QStringLiteral("1.2.0"),
                                   QStringLiteral("1.3.0")};
        for (const QString &v : versions) {
            QTest::newRow(qPrintable(v)) << v;
        }
        // Every file in the folder is in the list above.
        const QDir dir(QFINDTESTDATA("data/surveys"));
        for (const QString &file : dir.entryList({QStringLiteral("*.ssq")})) {
            const QString version = file.mid(7).chopped(4);
            QVERIFY2(versions.contains(version), qPrintable(file));
        }
    }

    void everyPublishedFormatOpens()
    {
        // SignalSquirrel 1.x promises that a survey of any earlier version
        // opens with the same content.
        QFETCH(QString, version);
        const QString path = QFINDTESTDATA(QStringLiteral("data/surveys/survey-%1.ssq").arg(version));
        QVERIFY2(!path.isEmpty(), qPrintable(version));
        Survey survey;
        QString error;
        QVERIFY2(survey.load(path, &error), qPrintable(error));
        QCOMPARE(survey.name(), QStringLiteral("Office, second floor"));
        QCOMPARE(survey.scale(), 12.5);
        QCOMPARE(survey.floorPlan().size(), QSize(64, 48));
        QCOMPARE(QColor(survey.floorPlan().pixel(10, 20)), QColor(40, 100, 200));
        QCOMPARE(survey.points().size(), 3);
        const double strongest[] = {-48, -63, -77};
        const double hidden[] = {-71, -80, -66};
        for (int i = 0; i < 3; ++i) {
            const MeasurementPoint &p = survey.points().at(i);
            QCOMPARE(p.pos, QPointF(10 + 20 * i, 12 + 10 * i));
            QCOMPARE(p.samples.size(), 2);
            QCOMPARE(p.linkBssid, QStringLiteral("02:00:00:00:00:01"));
            QCOMPARE(p.linkSignalDbm, strongest[i]);
            QCOMPARE(p.linkTxBitrateMbps, 864.5);
            QVERIFY(p.time.isValid());
            for (const SurveySample &sample : p.samples) {
                QCOMPARE(sample.signalDbm, sample.ssid.isEmpty() ? hidden[i] : strongest[i]);
            }
        }
        const BssInfo office = survey.catalogue().value(QStringLiteral("02:00:00:00:00:01"));
        QCOMPARE(office.ssid, QStringLiteral("Office"));
        QCOMPARE(office.channel, 36);
        QCOMPARE(office.widthMhz, 80);
        QCOMPARE(office.mobilityDomain, 0xa1b2);
        QVERIFY(office.ft());
        QVERIFY(office.rrmNeighborReport && office.btm);
        QCOMPARE(office.akms, (QStringList{QStringLiteral("SAE"), QStringLiteral("FT-SAE")}));
        QCOMPARE(office.stationCount, 7);
        QCOMPARE(office.channelUtilization, 23);
        const BssInfo other = survey.catalogue().value(QStringLiteral("02:00:00:00:00:02"));
        QVERIFY(other.ssid.isEmpty());
        QCOMPARE(other.channel, 6);
        QVERIFY(!survey.isModified());

        // Saved again by this version, it reads back the same.
        Survey again;
        QVERIFY(again.loadFromData(survey.saveToData(), &error));
        QCOMPARE(again.points().size(), 3);
        QCOMPARE(again.catalogue().value(QStringLiteral("02:00:00:00:00:01")).mobilityDomain, 0xa1b2);
    }

    void version1MobilityDomainIsConverted()
    {
        // Version 1 stored the MDID as a little endian integer: octets a1 b2 were 0xb2a1.
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":1,"catalogue":[{"bssid":"02:00:00:00:00:0a","ssid":"s","freq":5180,
            "mdie":true,"mobilityDomain":45729,"akms":["FT-PSK"]}]})";
        QVERIFY(survey.loadFromData(json, &error));
        QCOMPARE(survey.catalogue().value(QStringLiteral("02:00:00:00:00:0a")).mobilityDomain, 0xa1b2);
        QCOMPARE(mobilityDomainText(0xa1b2), QStringLiteral("a1b2"));
        // Saved as version 2 and loaded unchanged.
        Survey again;
        QVERIFY(again.loadFromData(survey.saveToData(), &error));
        QCOMPARE(again.catalogue().value(QStringLiteral("02:00:00:00:00:0a")).mobilityDomain, 0xa1b2);
    }

    void implausibleValuesAreRejected()
    {
        // SSQ-003: values that once reached qRound() unchecked.
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":2,"scale":-5,"points":[
            {"id":1,"x":10,"y":10,"linkSignal":1e30,"linkTxBitrate":-3,
             "samples":[{"bssid":"02:00:00:00:00:0a","ssid":"s","freq":2412,"signal":-1e30},{"bssid":"02:00:00:00:00:0b","ssid":"s","freq":2412,"signal":-60}]},
            {"id":1,"x":20,"y":20,"samples":[]},
            {"id":3,"x":1e300,"y":0,"samples":[]}],
            "catalogue":[{"bssid":"02:00:00:00:00:0a","ssid":"s","freq":2412,"width":12345,"utilization":999}]})";
        QVERIFY(survey.loadFromData(json, &error));
        QCOMPARE(survey.scale(), 0.0);
        // The point with an absurd position is dropped, the duplicate id is renumbered.
        QCOMPARE(survey.points().size(), 2);
        QVERIFY(survey.points().at(0).id != survey.points().at(1).id);
        const auto &p = survey.points().first();
        QVERIFY(std::isnan(p.linkSignalDbm));
        QCOMPARE(p.linkTxBitrateMbps, 0.0);
        QVERIFY(std::isnan(p.samples.at(0).signalDbm));
        QCOMPARE(p.samples.at(1).signalDbm, -60.0);
        const BssInfo b = survey.catalogue().value(QStringLiteral("02:00:00:00:00:0a"));
        QCOMPARE(b.widthMhz, 20);
        QCOMPARE(b.channelUtilization, -1);
        QCOMPARE(boundedRound(1e30), 1000000);
        QCOMPARE(boundedRound(NAN), 0);
    }

    void hugeFloorPlanIsRefused()
    {
        // 60 megapixels; a 1 bit image keeps the test itself small.
        QImage huge(10000, 6000, QImage::Format_Mono);
        huge.fill(0);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(huge.save(&buffer, "PNG"));
        const QByteArray json = "{\"format\":\"signalsquirrel\",\"version\":2,\"name\":\"big\",\"floorPlan\":\"" + png.toBase64() + "\"}";

        Survey survey;
        survey.setName(QStringLiteral("before"));
        QString error;
        QVERIFY(!survey.loadFromData(json, &error));
        // The message holds the size; how the number is grouped depends on the locale.
        QVERIFY(error.contains(QStringLiteral("10")) && error.contains(QStringLiteral("6")));
        QCOMPARE(survey.name(), QStringLiteral("before"));
    }

    void extremeIdsAndCentres()
    {
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":2,"points":[
            {"id":2147483647,"x":1,"y":1,"samples":[]},{"id":5,"x":2,"y":2,"samples":[]}],
            "catalogue":[{"bssid":"02:00:00:00:00:0a","ssid":"s","freq":2412,"center":2147483647},{"bssid":"02:00:00:00:00:0b","ssid":"s","freq":5180,"center":5210}]})";
        QVERIFY(survey.loadFromData(json, &error));
        QCOMPARE(survey.points().at(0).id, 6);
        QCOMPARE(survey.points().at(1).id, 5);
        QCOMPARE(survey.catalogue().value(QStringLiteral("02:00:00:00:00:0a")).centerFreqMhz, 0);
        QCOMPARE(survey.catalogue().value(QStringLiteral("02:00:00:00:00:0b")).centerFreqMhz, 5210);
    }

    void textWhereABssidBelongsIsRefused()
    {
        // A file from someone else: tags or other text never reach a tooltip,
        // list or export by way of the BSSID, AKM or 802.11 generation.
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":2,"points":[
            {"id":1,"x":1,"y":1,"linkBssid":"<b>x</b>","samples":[
                {"bssid":"<img src=x>","ssid":"s","freq":2412,"signal":-50},
                {"bssid":"02:00:00:00:00:01\n","ssid":"s","freq":2412,"signal":-50},
                {"bssid":"02:00:00:00:00:AB","ssid":"s","freq":-5,"signal":-50}]}],
            "catalogue":[{"bssid":"<h1>x</h1>","ssid":"s","freq":2412},
                {"bssid":"02:00:00:00:00:AB","ssid":"s","freq":2147483647,"phy":"<i>ax</i>","stations":-7,"utilization":-3,
                 "akms":["<u>SAE</u>","FT-SAE","00-0f-ac:99"]}],
            "timeGraph":{"end":"2026-12-01T10:00:00Z","series":[
                {"bssid":"<h1>big</h1>","ssid":"s","channel":1,"band":"2.4","points":[0,-50]},
                {"bssid":"02:00:00:00:00:AB","ssid":"s","channel":1,"band":"2.4","points":[0,-50]}]}})";
        QVERIFY2(survey.loadFromData(json, &error), qPrintable(error));
        const QString good = QStringLiteral("02:00:00:00:00:ab");
        const MeasurementPoint &p = survey.points().first();
        QVERIFY(p.linkBssid.isEmpty());
        QCOMPARE(p.samples.size(), 1);
        QCOMPARE(p.samples.first().bssid, good);
        QCOMPARE(p.samples.first().freqMhz, 0);
        QCOMPARE(survey.catalogue().keys(), QStringList{good});
        const BssInfo b = survey.catalogue().value(good);
        QCOMPARE(b.freqMhz, 0);
        QVERIFY(b.phy.isEmpty());
        QCOMPARE(b.stationCount, -1);
        QCOMPARE(b.channelUtilization, -1);
        QCOMPARE(b.akms, QStringList{QStringLiteral("FT-SAE")});
        QCOMPARE(survey.timeGraph().size(), 1);
        QCOMPARE(survey.timeGraph().first().bssid, good);
    }

    void surveyThatIsTooLargeIsRefused()
    {
        const auto file = [](int points, int samples, int catalogue) {
            const auto bssid = [](int i) {
                return QStringLiteral("02:00:00:%1:%2:%3")
                    .arg((i >> 16) & 0xff, 2, 16, QLatin1Char('0'))
                    .arg((i >> 8) & 0xff, 2, 16, QLatin1Char('0'))
                    .arg(i & 0xff, 2, 16, QLatin1Char('0'));
            };
            QJsonArray sampleList;
            for (int i = 0; i < samples; ++i) {
                sampleList.append(QJsonObject{{QStringLiteral("bssid"), bssid(i)}, {QStringLiteral("signal"), -50}});
            }
            QJsonArray pointList;
            for (int i = 0; i < points; ++i) {
                pointList.append(QJsonObject{{QStringLiteral("id"), i + 1},
                                             {QStringLiteral("x"), 1},
                                             {QStringLiteral("y"), 1},
                                             {QStringLiteral("samples"), i == 0 ? sampleList : QJsonArray()}});
            }
            QJsonArray list;
            for (int i = 0; i < catalogue; ++i) {
                list.append(QJsonObject{{QStringLiteral("bssid"), bssid(i)}});
            }
            return QJsonDocument(QJsonObject{{QStringLiteral("format"), QStringLiteral("signalsquirrel")},
                                             {QStringLiteral("version"), 2},
                                             {QStringLiteral("points"), pointList},
                                             {QStringLiteral("catalogue"), list}})
                .toJson(QJsonDocument::Compact);
        };
        Survey survey;
        QString error;
        QVERIFY2(survey.loadFromData(file(Survey::MaxPoints, Survey::MaxSamplesPerPoint, Survey::MaxCatalogue), &error), qPrintable(error));
        QCOMPARE(survey.points().size(), Survey::MaxPoints);
        QCOMPARE(survey.points().first().samples.size(), Survey::MaxSamplesPerPoint);
        QCOMPARE(survey.catalogue().size(), Survey::MaxCatalogue);

        // Full: nothing is added that would make the file one that is refused.
        QCOMPARE(survey.addPoint({1, 1}, {makeBss(QStringLiteral("02:00:01:00:00:01"), QStringLiteral("s"), -50)}, {}), -1);
        QCOMPARE(survey.points().size(), Survey::MaxPoints);
        survey.removePoint(1);
        QList<BssInfo> flood;
        for (int i = 0; i < Survey::MaxSamplesPerPoint + 10; ++i) {
            flood << makeBss(QStringLiteral("02:00:02:00:%1:%2").arg(i >> 8, 2, 16, QLatin1Char('0')).arg(i & 0xff, 2, 16, QLatin1Char('0')),
                             QStringLiteral("s"),
                             -50);
        }
        const int id = survey.addPoint({1, 1}, flood, {});
        QVERIFY(id > 0);
        QCOMPARE(survey.point(id)->samples.size(), Survey::MaxSamplesPerPoint);
        QCOMPARE(survey.catalogue().size(), Survey::MaxCatalogue);
        Survey again;
        QVERIFY2(again.loadFromData(survey.saveToData(), &error), qPrintable(error));

        QVERIFY(!again.loadFromData(file(Survey::MaxPoints + 1, 0, 0), &error));
        QVERIFY(error.contains(QStringLiteral("too large")));
        QVERIFY(!again.loadFromData(file(1, Survey::MaxSamplesPerPoint + 1, 0), &error));
        QVERIFY(!again.loadFromData(file(0, 0, Survey::MaxCatalogue + 1), &error));
        QCOMPARE(again.points().size(), Survey::MaxPoints); // the open survey stays

        // Refused by its size, before anything is read (a sparse file).
        QTemporaryDir tmp;
        QFile huge(tmp.filePath(QStringLiteral("huge.ssq")));
        QVERIFY(huge.open(QIODevice::WriteOnly) && huge.resize(Survey::MaxFileBytes + 1));
        huge.close();
        error.clear();
        QVERIFY(!again.load(huge.fileName(), &error));
        QVERIFY2(error.contains(QStringLiteral("too large")), qPrintable(error));
    }

    void largeFloorPlanIsScaledDown()
    {
        // What is loaded must also open again after saving.
        QTemporaryDir tmp;
        QImage image(400, 100, QImage::Format_RGB32);
        image.fill(Qt::white);
        const QString path = tmp.filePath(QStringLiteral("plan.png"));
        QVERIFY(image.save(path));
        QSize original;
        QString error;
        QCOMPARE(Survey::readFloorPlan(path, &original, &error).size(), QSize(400, 100));
        QVERIFY(!original.isValid());
        const QImage scaled = Survey::readFloorPlan(path, &original, &error, 10000);
        QCOMPARE(scaled.size(), QSize(200, 50));
        QCOMPARE(original, QSize(400, 100));
        QVERIFY(Survey::readFloorPlan(tmp.filePath(QStringLiteral("none.png")), &original, &error).isNull());
        QVERIFY(!error.isEmpty());

        // 60 megapixels, set directly: the survey itself holds the limit too.
        QImage huge(10000, 6000, QImage::Format_Mono);
        huge.fill(0);
        Survey survey;
        survey.setFloorPlan(huge);
        const QSize size = survey.floorPlan().size();
        QVERIFY(qint64(size.width()) * size.height() <= Survey::MaxFloorPlanPixels);
        QVERIFY(std::abs(double(size.width()) / size.height() - 10.0 / 6.0) < 0.01);
    }

    void floorPlanFromPdf()
    {
        QTemporaryDir tmp;
        QString error;
        // Two landscape pages: red, and blue on the left half only.
        const QString path = tmp.filePath(QStringLiteral("plan.data"));
        {
            QPdfWriter writer(path);
            writer.setPageSize(QPageSize(QPageSize::A4));
            writer.setPageOrientation(QPageLayout::Landscape);
            writer.setPageMargins(QMarginsF());
            QPainter painter(&writer);
            painter.fillRect(QRect(0, 0, writer.width(), writer.height()), Qt::red);
            QVERIFY(writer.newPage());
            painter.fillRect(QRect(0, 0, writer.width() / 2, writer.height()), Qt::blue);
        }
        QVERIFY(PdfPlan::isPdf(path)); // by content, not by name
        PdfPlan pdf;
        QVERIFY2(pdf.load(path, &error), qPrintable(error));
        QCOMPARE(pdf.pageCount(), 2);
        const QImage first = pdf.render(0);
        QVERIFY2(std::abs(first.width() - 2339) <= 2 && std::abs(first.height() - 1654) <= 2, "A4 at 200 dpi");
        QCOMPARE(first.pixelColor(first.rect().center()), QColor(Qt::red));
        const QImage second = pdf.render(1, 100);
        QVERIFY(second.width() >= 99 && second.width() <= 101);
        QCOMPARE(second.pixelColor(20, 30), QColor(Qt::blue));
        QCOMPARE(second.pixelColor(80, 30), QColor(Qt::white)); // paper, not transparent
        QVERIFY(pdf.render(2).isNull());
        QVERIFY(pdf.render(-1).isNull());

        // A large sheet stays within what a survey can hold.
        const QString large = tmp.filePath(QStringLiteral("a0.pdf"));
        {
            QPdfWriter writer(large);
            writer.setPageSize(QPageSize(QPageSize::A0));
            QPainter painter(&writer);
            painter.drawLine(0, 0, 100, 100);
        }
        QVERIFY2(pdf.load(large, &error), qPrintable(error));
        const QImage sheet = pdf.render(0);
        QVERIFY(std::abs(sheet.height() - PdfPlan::MaxSide) <= 1);
        QVERIFY(qint64(sheet.width()) * sheet.height() <= Survey::MaxFloorPlanPixels);
    }

    void unreadablePdfIsReported()
    {
        QTemporaryDir tmp;
        QString error;
        PdfPlan pdf;
        const QString damaged = tmp.filePath(QStringLiteral("damaged.pdf"));
        QFile file(damaged);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("%PDF-1.7\nnothing here") > 0);
        file.close();
        QVERIFY(PdfPlan::isPdf(damaged));
        QVERIFY(!pdf.load(damaged, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(pdf.pageCount(), 0);
        QVERIFY(pdf.render(0).isNull());

        error.clear();
        QVERIFY(!pdf.load(QFINDTESTDATA("data/password.pdf"), &error));
        QVERIFY2(error.contains(QStringLiteral("password")), qPrintable(error));

        const QString none = tmp.filePath(QStringLiteral("none.pdf"));
        QVERIFY(!PdfPlan::isPdf(none));
        error.clear();
        QVERIFY(!pdf.load(none, &error));
        QVERIFY(!error.isEmpty());
    }

    void damagedFloorPlanIsReported()
    {
        Survey survey;
        QString error;
        QVERIFY(survey.loadFromData(R"({"format":"signalsquirrel","version":2,"floorPlan":"bm90IGFuIGltYWdl"})", &error));
        QVERIFY(survey.floorPlan().isNull());
        QVERIFY(survey.isFloorPlanDamaged());
        QVERIFY(survey.loadFromData(R"({"format":"signalsquirrel","version":2})", &error));
        QVERIFY(!survey.isFloorPlanDamaged());
    }

    void onlyRecentResultsAreUsable()
    {
        BssInfo recent = makeBss(QStringLiteral("a"), QStringLiteral("s"), -50);
        BssInfo old = makeBss(QStringLiteral("b"), QStringLiteral("s"), -50);
        old.seenMsAgo = 30000;
        BssInfo noSignal = makeBss(QStringLiteral("c"), QStringLiteral("s"), NAN);
        QCOMPARE(Survey::usableSampleCount({recent, old, noSignal}), 1);
        QCOMPARE(Survey::usableSampleCount({old, noSignal}), 0);
    }

    void nullSignalsSurvive()
    {
        Survey survey;
        QString error;
        const QByteArray json = R"({"format":"signalsquirrel","version":1,"points":[{"id":3,"x":1,"y":2,"linkSignal":null,
            "samples":[{"bssid":"02:00:00:00:00:0a","ssid":"s","freq":2412,"signal":null}]}]})";
        QVERIFY(survey.loadFromData(json, &error));
        QVERIFY(std::isnan(survey.points().first().linkSignalDbm));
        QVERIFY(std::isnan(survey.points().first().samples.first().signalDbm));
        // Saving NaN must produce valid JSON again.
        QVERIFY(!QJsonDocument::fromJson(survey.saveToData()).isNull());
    }
};

QTEST_MAIN(SurveyTest)
#include "surveytest.moc"
