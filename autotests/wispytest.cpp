// SPDX-License-Identifier: GPL-3.0-or-later
// The Wi-Spy protocol, the reader thread with a made-up device and the
// statistics of the sweeps.
#include "analyzerreader.h"
#include "fakeanalyzer.h"
#include "signalshapes.h"
#include "sweephistory.h"

#include <QSignalSpy>
#include <QTest>
#include <QtEndian>

using namespace Qt::StringLiterals;
using WiSpy::Decoder;
using WiSpy::Protocol;

namespace
{
const WiSpy::Device DBx{u"dbx"_s, 0x1dd5, 0x5000};
const WiSpy::Device DBx2{u"dbx2"_s, 0x1dd5, 0x5001};
const WiSpy::Device Old24x{u"24x"_s, 0x1781, 0x083f};
const WiSpy::Device First{u"first"_s, 0x1781, 0x083e};
}

class WiSpyTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void models()
    {
        QVERIFY(WiSpy::isWiSpy(0x1dd5, 0x5002));
        QVERIFY(WiSpy::isWiSpy(0x1dd5, 0x7777)); // a model that does not exist yet
        QVERIFY(!WiSpy::isWiSpy(0x1781, 0x0001)); // shared by many makers
        QCOMPARE(WiSpy::nameOf(DBx2), u"Wi-Spy DBx2"_s);
        const WiSpy::Device unknown{u"x"_s, 0x1dd5, 0x7777};
        QCOMPARE(WiSpy::nameOf(unknown), u"Wi-Spy (1dd5:7777)"_s);
        QVERIFY(WiSpy::bandsOf(unknown).isEmpty());
        QCOMPARE(WiSpy::bandsOf(DBx), (QList<Band>{Band::Band24, Band::Band5}));
        QCOMPARE(WiSpy::bandsOf(Old24x), QList<Band>{Band::Band24});
        QVERIFY(!WiSpy::profileFor(Old24x, Band::Band5).isValid());
        QVERIFY(!WiSpy::profileFor(DBx, Band::Band6).isValid());
    }

    void commandsForTheDevice()
    {
        // The bytes that spectools sends for the same settings.
        const auto v1 = WiSpy::commands(Protocol::V1, WiSpy::profileFor(DBx, Band::Band24));
        QCOMPARE(v1.size(), 2);
        QCOMPARE(v1.at(0).toHex(), QByteArray("538900"));
        QCOMPARE(v1.at(1).toHex(), QByteArray("53102f009f2400f4150500400d03001d0104"));
        const auto v2 = WiSpy::commands(Protocol::V2, WiSpy::profileFor(DBx2, Band::Band5));
        QCOMPARE(v2.at(1).size(), 20);
        QCOMPARE(v2.at(1).toHex(), QByteArray("531031") + "30954e00eed71600e0870600ca01640100");
        const auto old = WiSpy::commands(Protocol::Classic24x, WiSpy::profileFor(Old24x, Band::Band24));
        QCOMPARE(old.size(), 1);
        QCOMPARE(old.at(0).toHex(), QByteArray("02f8e2588e030501ff06c29e2400060105"));
        QVERIFY(WiSpy::commands(Protocol::Original, WiSpy::profileFor(First, Band::Band24)).isEmpty());
    }

    void decodesEveryModel_data()
    {
        QTest::addColumn<WiSpy::Device>("device");
        QTest::addColumn<int>("band");
        QTest::newRow("DBx") << DBx << int(Band::Band24);
        QTest::newRow("DBx 5 GHz") << DBx << int(Band::Band5);
        QTest::newRow("DBx2") << DBx2 << int(Band::Band24);
        QTest::newRow("24x") << Old24x << int(Band::Band24);
        QTest::newRow("first") << First << int(Band::Band24);
    }

    void decodesEveryModel()
    {
        QFETCH(WiSpy::Device, device);
        QFETCH(int, band);
        const auto profile = WiSpy::profileFor(device, Band(band));
        const auto protocol = WiSpy::protocolOf(device);
        QList<quint8> raw(profile.samples);
        for (qsizetype i = 0; i < raw.size(); ++i) {
            raw[i] = quint8(i % 30);
        }
        const auto reports = FakeAnalyzer::reports(protocol, profile, raw);
        Decoder decoder(protocol, profile);
        // Joining halfway a sweep: nothing until the next one starts.
        for (qsizetype i = 1; i < reports.size(); ++i) {
            QVERIFY(!decoder.add(reports.at(i)));
        }
        for (int sweep = 0; sweep < 2; ++sweep) {
            for (qsizetype i = 0; i < reports.size(); ++i) {
                QCOMPARE(decoder.add(reports.at(i)), i == reports.size() - 1);
            }
        }
        const Sweep &s = decoder.sweep();
        QCOMPARE(s.dbm.size(), profile.samples);
        const bool first = protocol == Protocol::Original;
        QCOMPARE(s.dbm.at(0), first ? -97.0f : -134.0f);
        QCOMPARE(s.dbm.at(29), first ? -53.5f : -119.5f);
        QCOMPARE(s.dbm.last(), (first ? -97.0f : -134.0f) + (first ? 1.5f : 0.5f) * ((profile.samples - 1) % 30));
        QVERIFY(s.mhzAt(0) >= 2399);
    }

    void damagedReportsAreHarmless()
    {
        for (const auto &device : {DBx, DBx2, Old24x, First}) {
            const auto protocol = WiSpy::protocolOf(device);
            const auto profile = WiSpy::profileFor(device, Band::Band24);
            Decoder decoder(protocol, profile);
            QVERIFY(!decoder.add({}));
            auto reports = FakeAnalyzer::reports(protocol, profile, QList<quint8>(profile.samples, 255));
            QVERIFY(!decoder.add(reports.first().left(5)));
            QVERIFY(!decoder.add(reports.first()));
            // Far too much, and a count beyond the end of the report.
            for (int i = 0; i < 50; ++i) {
                decoder.add(QByteArray(64, '\xff'));
                decoder.add(QByteArray(9, '\xff'));
            }
            QCOMPARE(decoder.sweep().dbm.size(), profile.samples);
        }
        QVERIFY(!Decoder().add(QByteArray(64, '\0')));
    }

    void readerDeliversSweeps()
    {
        FakeAnalyzer fake;
        fake.devices = {DBx2};
        AnalyzerReader reader(fake.backend(), DBx2, Band::Band24);
        QSignalSpy sweeps(&reader, &AnalyzerReader::sweepReady);
        QSignalSpy failed(&reader, &AnalyzerReader::failed);
        reader.start();
        // More than may be on their way at once.
        QTRY_VERIFY(sweeps.size() >= 15);
        reader.stop();
        QVERIFY(failed.isEmpty());
        QCOMPARE(fake.state->commands, WiSpy::commands(Protocol::V2, WiSpy::profileFor(DBx2, Band::Band24)));
        QCOMPARE(sweeps.first().first().value<Sweep>().dbm.size(), 285);
        QCOMPARE(int(fake.state->open), 0);
    }

    void readerReportsProblems()
    {
        FakeAnalyzer fake;
        {
            fake.state->openError = u"no access"_s;
            AnalyzerReader reader(fake.backend(), DBx2, Band::Band24);
            QSignalSpy failed(&reader, &AnalyzerReader::failed);
            reader.start();
            QTRY_COMPARE(failed.size(), 1);
            QCOMPARE(failed.first().first().toString(), u"no access"_s);
            fake.state->openError.clear();
        }
        {
            fake.state->silent = true;
            AnalyzerReader reader(fake.backend(), DBx2, Band::Band24);
            reader.setSilenceTimeout(50);
            QSignalSpy failed(&reader, &AnalyzerReader::failed);
            reader.start();
            QTRY_COMPARE(failed.size(), 1);
            QVERIFY(!failed.first().first().toString().isEmpty());
            fake.state->silent = false;
        }
        {
            AnalyzerReader reader(fake.backend(), First, Band::Band24);
            QSignalSpy sweeps(&reader, &AnalyzerReader::sweepReady);
            QSignalSpy failed(&reader, &AnalyzerReader::failed);
            reader.start();
            QTRY_VERIFY(!sweeps.isEmpty());
            fake.state->unplugged = true;
            QTRY_COMPARE(failed.size(), 1);
        }
        QCOMPARE(int(fake.state->open), 0);
    }

    void statistics()
    {
        SweepHistory h;
        QVERIFY(h.channels(Band::Band24, {}).isEmpty());
        Sweep s{2400000, 1000000, QList<float>(95, -100)};
        h.add(s);
        s.dbm[37] = -40; // channel 6
        h.add(s);
        QCOMPARE(h.average().at(37), -70.0f);
        QCOMPARE(h.maximum().at(37), -40.0f);
        QCOMPARE(h.activePercent(37), 50.0);
        QCOMPARE(h.activePercent(1), 0.0);
        // What is dropped no longer counts, not in the maximum either.
        s.dbm[37] = -70;
        h.add(s);
        h.dropOldest();
        QCOMPARE(h.maximum().at(37), -40.0f);
        h.dropOldest();
        QCOMPARE(h.sweeps().size(), 1);
        QCOMPARE(h.average().at(37), -70.0f);
        QCOMPARE(h.maximum().at(37), -70.0f);
        s.dbm[37] = -100;
        h.add(s);
        h.dropOldest();
        QCOMPARE(h.activePercent(37), 0.0);
        // Another band starts again.
        h.add({5150000, 1000000, QList<float>(686, -95)});
        QCOMPARE(h.sweeps().size(), 1);
        h.add({});
        QCOMPARE(h.sweeps().size(), 1);
    }

    void density()
    {
        SweepHistory h;
        QCOMPARE(h.densityPercent(0, 0), 0.0);
        Sweep s{2400000, 1000000, QList<float>(95, -100)};
        h.add(s);
        s.dbm[37] = -40.5f; // between two levels: belongs to -41
        s.dbm[38] = 10; // beyond both ends
        s.dbm[39] = -134;
        h.add(s);
        const auto level = [](int dbm) {
            return dbm - SweepHistory::DensityFloorDbm;
        };
        QCOMPARE(h.densityPercent(1, level(-100)), 100.0);
        QCOMPARE(h.densityPercent(37, level(-100)), 50.0);
        QCOMPARE(h.densityPercent(37, level(-41)), 50.0);
        QCOMPARE(h.densityPercent(37, level(-40)), 0.0);
        QCOMPARE(h.highestLevel(37), level(-41));
        QCOMPARE(h.highestLevel(38), SweepHistory::DensityLevels - 1);
        QCOMPARE(h.densityPercent(39, 0), 50.0);
        QCOMPARE(h.densityPercent(37, -1), 0.0);
        QCOMPARE(h.densityPercent(37, SweepHistory::DensityLevels), 0.0);
        // What is no longer kept no longer counts.
        s.dbm.fill(-100);
        h.add(s);
        h.dropOldest();
        h.dropOldest();
        for (int step = 37; step <= 39; ++step) {
            QCOMPARE(h.highestLevel(step), level(-100));
            QCOMPARE(h.densityPercent(step, level(-100)), 100.0);
        }
        s.dbm[37] = -60;
        h.add(s);
        QCOMPARE(h.percentFrom(37, -60), 50.0); // from the threshold on
        QCOMPARE(h.percentFrom(37, -59), 0.0);
        QCOMPARE(h.percentFrom(37, -100), 100.0);
        QCOMPARE(h.percentFrom(95, -100), 0.0);
        QCOMPARE(h.percentFrom(-1, -100), 0.0);
        // The threshold is for the reading, the remark keeps its own.
        const auto channel6 = h.channels(Band::Band24, {}, -105).at(5);
        QCOMPARE(channel6.utilizationPercent, 100.0);
        QVERIFY(channel6.activePercent < 10 && !channel6.isUnexplained());
        h.dropOldest();
        h.dropOldest();
        QVERIFY(h.isEmpty());
        QCOMPARE(h.highestLevel(37), -1);
        h.dropOldest(); // nothing left
        QVERIFY(h.isEmpty());
    }

    void recording()
    {
        SweepRecording r;
        QVERIFY(r.isEmpty());
        QCOMPARE(r.newestMs(), 0);
        const Sweep s{2400000, 1000000, QList<float>(95, -100)};
        QVERIFY(!r.add(s, 1000000));
        QVERIFY(r.add(s, 1001000));
        QVERIFY(r.add(s, 1002000));
        QCOMPARE(r.firstAfter(0), 0);
        QCOMPARE(r.firstAfter(1000000), 1);
        QCOMPARE(r.firstAfter(1002000), 3);
        QCOMPARE(r.sweepAt(1).startKhz, 2400000);
        QCOMPARE(r.sweepAt(1).dbm, s.dbm);
        // A small correction of the clock keeps the order, a large one starts again.
        QVERIFY(r.add(s, 1001500));
        QCOMPARE(r.newestMs(), 1002000);
        QVERIFY(!r.add(s, 500000));
        QCOMPARE(r.entries().size(), 1);
        // An hour, and never too many.
        QVERIFY(r.add(s, 500000 + SweepRecording::MaxMs + 1));
        QCOMPARE(r.entries().size(), 1);
        for (int i = 0; i < SweepRecording::MaxSweeps + 10; ++i) {
            r.add(s, r.newestMs() + 1);
        }
        QCOMPARE(r.entries().size(), SweepRecording::MaxSweeps);
        // Another band is another recording.
        QVERIFY(!r.add({5150000, 1000000, QList<float>(686, -95)}, r.newestMs() + 1));
        QCOMPARE(r.entries().size(), 1);
    }

    void shapes()
    {
        QSet<QString> ids;
        const auto all = SignalShapes::all();
        for (const auto &shape : all) {
            QVERIFY(!shape.id.isEmpty() && !ids.contains(shape.id));
            ids << shape.id;
            QVERIFY(!shape.name.isEmpty() && !shape.description.isEmpty());
            QCOMPARE(shape.centersMhz.size(), shape.bands.size());
            double x = -1e9;
            double top = -1e9;
            for (const auto &point : shape.outline) {
                QVERIFY2(point.x() >= x, qPrintable(shape.id));
                x = point.x();
                top = std::max(top, point.y());
            }
            QCOMPARE(top, 0.0);
        }
        QVERIFY(SignalShapes::in(Band::Band24).size() > SignalShapes::in(Band::Band5).size());
        QVERIFY(!SignalShapes::in(Band::Band5).isEmpty());
        QVERIFY(SignalShapes::in(Band::Band6).isEmpty());
    }

    void ownShapes()
    {
        Sweep s{2400000, 1000000, QList<float>(95, -100)};
        s.dbm[50] = -60;
        s.dbm[51] = -50;
        s.dbm[52] = -60;
        // The order of the frequencies does not matter.
        SignalShape shape = SignalShapes::fromMeasurement(s, Band::Band24, 2456, 2446);
        QVERIFY(shape.own);
        QCOMPARE(shape.outline.size(), 10);
        QCOMPARE(shape.centerIn(Band::Band24), 2451.0);
        QCOMPARE(shape.outline.at(5), QPointF(0.5, 0));
        QCOMPARE(shape.outline.at(4).y(), -10.0);
        QCOMPARE(shape.outline.first().y(), -50.0);
        // Only noise, too narrow or outside the measurement.
        QVERIFY(SignalShapes::fromMeasurement(s, Band::Band24, 2410, 2430).outline.isEmpty());
        QVERIFY(SignalShapes::fromMeasurement(s, Band::Band24, 2451, 2452).outline.isEmpty());
        QVERIFY(SignalShapes::fromMeasurement(s, Band::Band24, 5000, 5100).outline.isEmpty());

        shape.name = u"Caf\u00e9 <b>camera</b>"_s;
        shape.description = u"In the hall"_s;
        const QByteArray json = SignalShapes::toJson({shape});
        QList<SignalShape> read;
        QVERIFY(SignalShapes::fromJson(json, &read));
        QCOMPARE(read.size(), 1);
        QCOMPARE(read.first().id, shape.id);
        QCOMPARE(read.first().name, shape.name);
        QCOMPARE(read.first().description, shape.description);
        QCOMPARE(read.first().bands, shape.bands);
        QCOMPARE(read.first().centersMhz, shape.centersMhz);
        QCOMPARE(read.first().outline, shape.outline);

        // What is not a list of shapes, and shapes that make no sense.
        QVERIFY(!SignalShapes::fromJson("{", &read));
        QVERIFY(!SignalShapes::fromJson("[]", &read));
        QVERIFY(!SignalShapes::fromJson(R"({"version":2,"shapes":[]})", &read));
        const auto accepted = [&](const QByteArray &from, const QByteArray &to) {
            QByteArray changed = json;
            changed.replace(from, to);
            return changed != json && SignalShapes::fromJson(changed, &read) && !read.isEmpty();
        };
        QVERIFY(!accepted("\"id\": \"own-", "\"id\": \"wifi-"));
        QVERIFY(!accepted("2451", "5180"));
        QVERIFY(!accepted("2451", "1e300"));
        QVERIFY(!accepted("-50", "-500"));
        QVERIFY(!accepted("-50", "\"x\""));
        QVERIFY(!accepted("-4.5", "900"));
        // Twice the same, and too many.
        QVERIFY(SignalShapes::fromJson(SignalShapes::toJson({shape, shape}), &read));
        QCOMPARE(read.size(), 1);
        QList<SignalShape> many;
        for (int i = 0; i < SignalShapes::MaxOwn + 5; ++i) {
            shape.id = u"own-%1"_s.arg(i);
            many << shape;
        }
        QVERIFY(SignalShapes::fromJson(SignalShapes::toJson(many), &read));
        QCOMPARE(read.size(), SignalShapes::MaxOwn);
    }

    void channelsWithAndWithoutNetworks()
    {
        SweepHistory h;
        Sweep s{2400000, 1000000, QList<float>(95, -100)};
        for (int i = 53; i <= 71; ++i) {
            s.dbm[i] = -60; // channel 11, 2462 MHz
        }
        h.add(s);
        auto list = h.channels(Band::Band24, {});
        QCOMPARE(list.size(), 14);
        QCOMPARE(list.at(0).channel, 1);
        QVERIFY(!list.at(0).isUnexplained());
        QCOMPARE(list.at(10).channel, 11);
        QCOMPARE(list.at(10).averageDbm, -60.0);
        QCOMPARE(list.at(10).activePercent, 100.0);
        QVERIFY(list.at(10).isUnexplained());
        BssInfo b;
        b.freqMhz = 2462;
        b.channel = 11;
        list = h.channels(Band::Band24, {b});
        QCOMPARE(list.at(10).networks, 1);
        QVERIFY(!list.at(10).isUnexplained());
        // The part that a device does not sweep is left out.
        h.add({5150000, 1497070, QList<float>(458, -100)});
        list = h.channels(Band::Band5, {});
        QCOMPARE(list.first().channel, 36);
        QCOMPARE(list.last().channel, 165);
    }
};

QTEST_GUILESS_MAIN(WiSpyTest)

#include "wispytest.moc"
