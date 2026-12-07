// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedtest.h"
#include "testhttpserver.h"

#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

class SpeedTestTest : public QObject
{
    Q_OBJECT

    static void quick(SpeedTest &test)
    {
        test.setPhaseDurationMs(600);
        test.setPingCount(3);
        test.setStreams(2);
        test.setChunkBytes(1048576, 262144);
    }

private Q_SLOTS:
    void cloudflareUrls()
    {
        const auto cf = SpeedTestServer::cloudflare();
        QCOMPARE(cf.pingUrl(), QUrl(u"https://speed.cloudflare.com/__down?bytes=0"_s));
        QCOMPARE(cf.downloadUrl(25000000), QUrl(u"https://speed.cloudflare.com/__down?bytes=25000000"_s));
        QCOMPARE(cf.uploadUrl(), QUrl(u"https://speed.cloudflare.com/__up"_s));
        QCOMPARE(cf.displayName(), u"Cloudflare"_s);
    }

    void libreSpeedUrls()
    {
        // With or without the trailing slash, the backend is below the page.
        for (const auto &base : {u"http://speed.example/test"_s, u"http://speed.example/test/"_s, u"http://speed.example/test/?x=1"_s}) {
            const auto ls = SpeedTestServer::libreSpeed(QUrl(base));
            QCOMPARE(ls.pingUrl(), QUrl(u"http://speed.example/test/backend/empty.php"_s));
            QCOMPARE(ls.downloadUrl(25 * 1048576), QUrl(u"http://speed.example/test/backend/garbage.php?ckSize=25"_s));
            QCOMPARE(ls.downloadUrl(10), QUrl(u"http://speed.example/test/backend/garbage.php?ckSize=1"_s));
            QCOMPARE(ls.uploadUrl(), QUrl(u"http://speed.example/test/backend/empty.php"_s));
            QCOMPARE(ls.displayName(), u"speed.example"_s);
        }
    }

    void arithmetic()
    {
        QCOMPARE(SpeedTest::mbps(1250000, 1000), 10.0);
        QCOMPARE(SpeedTest::mbps(100, 0), 0.0);
        QCOMPARE(SpeedTest::median({5, 1, 3}), 3.0);
        QCOMPARE(SpeedTest::median({4, 1, 3, 2}), 2.5);
        QVERIFY(std::isnan(SpeedTest::median({})));
        QCOMPARE(SpeedTest::jitter({10, 14, 12}), 3.0);
        QVERIFY(std::isnan(SpeedTest::jitter({10})));
        QCOMPARE(SpeedTest::serverTimingMs("cfSpeedEdge;dur=7, cfSpeedWorker;dur=20.5"), 27.5);
        QCOMPARE(SpeedTest::serverTimingMs("cfL4;desc=\"?proto=TCP\""), 0.0);
        QCOMPARE(SpeedTest::serverTimingMs(""), 0.0);
    }

    void defaultRoutes()
    {
        const QByteArray v4 =
            "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n"
            "wlan0\t00000000\t0101A8C0\t0003\t0\t0\t600\t00000000\t0\t0\t0\n"
            "eth0\t00000000\t0101A8C0\t0003\t0\t0\t100\t00000000\t0\t0\t0\n"
            "eth0\t0001A8C0\t00000000\t0001\t0\t0\t100\t00FFFFFF\t0\t0\t0\n"
            "wg0\t00000000\t00000000\t0000\t0\t0\t50\t00000000\t0\t0\t0\n"; // not up
        const QByteArray v6 =
            "00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 00000400 00000001 00000000 00000003 "
            "wlan1\n"
            "00000000000000000000000000000000 00 00000000000000000000000000000000 00 00000000000000000000000000000000 ffffffff 00000001 00000000 00200200 lo\n"
            "20010db8000000000000000000000000 40 00000000000000000000000000000000 00 00000000000000000000000000000000 00000100 00000001 00000000 00000001 "
            "wlan0\n";
        QCOMPARE(SpeedTest::defaultRouteInterfaces(v4, v6), (QStringList{u"eth0"_s, u"wlan0"_s, u"wlan1"_s}));
        QVERIFY(SpeedTest::defaultRouteInterfaces({}, {}).isEmpty());
    }

    void measuresAgainstLocalServer()
    {
        TestHttpServer server;
        SpeedTest test;
        quick(test);
        QSignalSpy phases(&test, &SpeedTest::phaseChanged);
        QSignalSpy done(&test, &SpeedTest::finished);
        QSignalSpy failed(&test, &SpeedTest::failed);
        SpeedTestResult context;
        context.ssid = u"Example"_s;
        context.routeInterface = u"wlfake0"_s;
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()), context);
        QVERIFY(test.isRunning());
        QVERIFY(done.wait(10000));
        QVERIFY(failed.isEmpty());
        QVERIFY(!test.isRunning());
        QCOMPARE(phases.size(), 4);
        QCOMPARE(phases.at(0).at(0).value<SpeedTest::Phase>(), SpeedTest::Ping);
        QCOMPARE(phases.at(1).at(0).value<SpeedTest::Phase>(), SpeedTest::Download);
        QCOMPARE(phases.at(2).at(0).value<SpeedTest::Phase>(), SpeedTest::Upload);
        QCOMPARE(phases.at(3).at(0).value<SpeedTest::Phase>(), SpeedTest::Idle);

        const auto result = done.at(0).at(0).value<SpeedTestResult>();
        QVERIFY(result.downloadMbps > 0);
        QVERIFY(result.uploadMbps > 0);
        QVERIFY(result.pingMs >= 0);
        QVERIFY(!std::isnan(result.jitterMs));
        QCOMPARE(result.ssid, u"Example"_s); // context is kept
        QCOMPARE(result.routeInterface, u"wlfake0"_s);
        QCOMPARE(result.server, u"127.0.0.1"_s);
        QVERIFY(server.bytesReceived > 0);
    }

    void serverErrorFails()
    {
        TestHttpServer server;
        server.status = 404;
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QVERIFY(!test.isRunning());
        QVERIFY(failed.at(0).at(0).toString().contains(u"127.0.0.1"_s));
    }

    void unreachableServerFails()
    {
        quint16 port = 0;
        {
            QTcpServer closed;
            QVERIFY(closed.listen(QHostAddress::LocalHost));
            port = closed.serverPort();
        }
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(QUrl(u"http://127.0.0.1:%1/"_s.arg(port))));
        QVERIFY(failed.wait(10000));
        QVERIFY(!test.isRunning());
    }

    void cancelStops()
    {
        TestHttpServer server;
        SpeedTest test;
        quick(test);
        test.setPhaseDurationMs(5000);
        QSignalSpy done(&test, &SpeedTest::finished);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QTRY_COMPARE(test.phase(), SpeedTest::Download);
        test.cancel();
        QCOMPARE(test.phase(), SpeedTest::Idle);
        QTest::qWait(300);
        QVERIFY(done.isEmpty());
        QVERIFY(failed.isEmpty());
        // And it can run again.
        test.setPhaseDurationMs(400);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(done.wait(10000));
    }
};

QTEST_GUILESS_MAIN(SpeedTestTest)
#include "speedtesttest.moc"
