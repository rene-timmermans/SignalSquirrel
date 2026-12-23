// SPDX-License-Identifier: GPL-3.0-or-later
// The USB access of the spectrum analyser against fake-wispy, in a VM: see
// wispy-guest.sh, which sets SSQ_ITEST_ACCESS to 0 when it took the rights away.
#include "analyzerreader.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTest>

class WiSpyITest : public QObject
{
    Q_OBJECT
    AnalyzerBackend m_backend = AnalyzerBackend::system();

    WiSpy::Device device()
    {
        const auto devices = m_backend.devices();
        return devices.value(0);
    }

    static QString driver()
    {
        const QDir root(QStringLiteral("/sys/bus/usb/devices"));
        const auto names = root.entryList({QStringLiteral("*-1:1.0")});
        return names.isEmpty() ? QString() : QFileInfo(QFileInfo(root.filePath(names.first() + QStringLiteral("/driver"))).symLinkTarget()).fileName();
    }

private Q_SLOTS:
    void init()
    {
        QTRY_VERIFY_WITH_TIMEOUT(!device().path.isEmpty(), 10000);
    }

    void accessDenied()
    {
        if (qEnvironmentVariable("SSQ_ITEST_ACCESS") != QLatin1String("0")) {
            QSKIP("has access");
        }
        AnalyzerReader reader(m_backend, device(), Band::Band24);
        QSignalSpy failed(&reader, &AnalyzerReader::failed);
        reader.start();
        QTRY_COMPARE(failed.size(), 1);
        QVERIFY2(failed.first().first().toString().contains(QStringLiteral("permission")), qPrintable(failed.first().first().toString()));
    }

    void sweeps_data()
    {
        QTest::addColumn<int>("band");
        QTest::addColumn<int>("size");
        QTest::newRow("2.4 GHz") << int(Band::Band24) << 285;
        QTest::newRow("5 GHz") << int(Band::Band5) << 458;
        QTest::newRow("2.4 GHz again") << int(Band::Band24) << 285;
    }

    void sweeps()
    {
        if (qEnvironmentVariable("SSQ_ITEST_ACCESS") == QLatin1String("0")) {
            QSKIP("no access");
        }
        QFETCH(int, band);
        QFETCH(int, size);
        AnalyzerReader reader(m_backend, device(), Band(band));
        QSignalSpy sweeps(&reader, &AnalyzerReader::sweepReady);
        QSignalSpy failed(&reader, &AnalyzerReader::failed);
        reader.start();
        QTRY_VERIFY2(sweeps.size() >= 20 || !failed.isEmpty(), "sweeps arrive");
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.first().first().toString()));
        // The first ones can still be those of the previous band.
        const auto sweep = sweeps.last().first().value<Sweep>();
        QCOMPARE(sweep.dbm.size(), size);
        for (qsizetype i = 0; i < sweep.dbm.size(); ++i) {
            QCOMPARE(sweep.dbm.at(i), -134.0f + 0.5f * (i % 200)); // nothing lost or shifted
        }
        AnalyzerReader other(m_backend, device(), Band(band));
        QSignalSpy busy(&other, &AnalyzerReader::failed);
        other.start();
        QTRY_COMPARE(busy.size(), 1);
        QVERIFY2(busy.first().first().toString().contains(QStringLiteral("Another program")), qPrintable(busy.first().first().toString()));
        const auto before = sweeps.size();
        QTRY_VERIFY(sweeps.size() > before); // the first one goes on
        QElapsedTimer timer;
        timer.start();
        reader.stop();
        QVERIFY(timer.elapsed() < 1000);
        QTRY_COMPARE(driver(), QStringLiteral("usbhid")); // given back
    }

    void unplugged()
    {
        if (qEnvironmentVariable("SSQ_ITEST_ACCESS") == QLatin1String("0")) {
            QSKIP("no access");
        }
        AnalyzerReader reader(m_backend, device(), Band::Band24);
        QSignalSpy failed(&reader, &AnalyzerReader::failed);
        reader.start();
        QTRY_COMPARE_WITH_TIMEOUT(failed.size(), 1, 20000);
        QVERIFY2(failed.first().first().toString().contains(QStringLiteral("unplugged")), qPrintable(failed.first().first().toString()));
        QTRY_VERIFY(m_backend.devices().isEmpty());
    }
};

QTEST_GUILESS_MAIN(WiSpyITest)

#include "wispyitest.moc"
