// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedtest.h"
#include "loopback.h"
#include "testhttpserver.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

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
        // After the warm-up: 1 250 000 bytes in the second second.
        QCOMPARE(SpeedTest::phaseMbps(2500000, 2000, 1250000, 1000), 10.0);
        // Warm-up and end in the same sample, 1 ms apart: the whole phase.
        QCOMPARE(SpeedTest::phaseMbps(2500000, 201, 2500000, 200), SpeedTest::mbps(2500000, 201));
        // No warm-up yet.
        QCOMPARE(SpeedTest::phaseMbps(1250000, 1000, -1, 0), 10.0);
        QCOMPARE(SpeedTest::median({5, 1, 3}), 3.0);
        QCOMPARE(SpeedTest::median({4, 1, 3, 2}), 2.5);
        QVERIFY(std::isnan(SpeedTest::median({})));
        QCOMPARE(SpeedTest::jitter({10, 14, 12}), 3.0);
        QVERIFY(std::isnan(SpeedTest::jitter({10})));
        QCOMPARE(SpeedTest::serverTimingMs("cfSpeedEdge;dur=7, cfSpeedWorker;dur=20.5"), 27.5);
        QCOMPARE(SpeedTest::serverTimingMs("cfL4;desc=\"?proto=TCP\""), 0.0);
        QCOMPARE(SpeedTest::serverTimingMs(""), 0.0);
        // Review R12: only the dur parameters of metrics count, never quoted text.
        QCOMPARE(SpeedTest::serverTimingMs("app;desc=\"a;dur=5, b;dur=9\""), 0.0);
        QCOMPARE(SpeedTest::serverTimingMs("a;dur=5;desc=\"x,dur=9\", b;DUR=2"), 7.0);
        QCOMPARE(SpeedTest::serverTimingMs("a;dur=-5, b;dur=1e9, c;dur=abc"), 0.0);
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

    // Run weekly by .github/workflows/cloudflare.yml: the Cloudflare
    // endpoints are not an official API and may change. Skipped otherwise, so
    // the normal tests never reach the internet.
    void cloudflareStillAnswers()
    {
        if (qEnvironmentVariable("SIGNALSQUIRREL_LIVE_CLOUDFLARE") != u"1"_s) {
            QSKIP("set SIGNALSQUIRREL_LIVE_CLOUDFLARE=1 to measure against Cloudflare");
        }
        SpeedTest test;
        test.setPhaseDurationMs(3000);
        test.setPingCount(3);
        test.setStreams(2);
        QSignalSpy done(&test, &SpeedTest::finished);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::cloudflare());
        QVERIFY(done.wait(60000) || !failed.isEmpty());
        QVERIFY2(failed.isEmpty(), failed.isEmpty() ? "" : qPrintable(failed.at(0).at(0).toString()));
        const auto r = done.at(0).at(0).value<SpeedTestResult>();
        qInfo("Cloudflare: ping %.1f ms, down %.1f Mbps, up %.1f Mbps", r.pingMs, r.downloadMbps, r.uploadMbps);
        QVERIFY(r.pingMs > 0);
        QVERIFY(r.downloadMbps > 0);
        QVERIFY(r.uploadMbps > 0);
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
        // Review R10: the interface that really carries the traffic, not the default route.
        QCOMPARE(result.routeInterface, loopbackName());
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

    void dataPerDirectionIsLimited()
    {
        // A fast connection ends the phase on the data limit, long before the
        // time is up, and still reports a speed measured after the warm-up.
        TestHttpServer server;
        SpeedTest test;
        test.setPhaseDurationMs(20000);
        test.setPingCount(2);
        test.setStreams(2);
        test.setChunkBytes(1048576, 262144);
        test.setPhaseByteLimit(30 * 1048576, 10 * 1048576);
        QSignalSpy done(&test, &SpeedTest::finished);
        QElapsedTimer clock;
        clock.start();
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(done.wait(30000));
        QVERIFY2(clock.elapsed() < 15000, qPrintable(QString::number(clock.elapsed())));
        const auto r = done.at(0).at(0).value<SpeedTestResult>();
        QVERIFY(r.downloadMbps > 0);
        QVERIFY(r.uploadMbps > 0);
        // What crossed the wire stays near the limits: a few chunks in flight
        // at the moment the limit is noticed at most.
        QVERIFY2(server.bytesSent < qint64(60) * 1048576, qPrintable(QString::number(server.bytesSent)));
        QVERIFY2(server.bytesReceived < qint64(30) * 1048576, qPrintable(QString::number(server.bytesReceived)));
    }

    void limitReachedWithinTheWarmUp()
    {
        // Loopback moves the whole limit before the first sample: the warm-up
        // and the end fall in the same sample. The result must still be a
        // speed, measured over the whole phase, not 0 from an empty window.
        TestHttpServer server;
        SpeedTest test;
        test.setPhaseDurationMs(5000);
        test.setPingCount(2);
        test.setStreams(2);
        test.setChunkBytes(1048576, 262144);
        test.setPhaseByteLimit(2 * 1048576, 262144);
        QSignalSpy done(&test, &SpeedTest::finished);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(done.wait(15000));
        const auto r = done.at(0).at(0).value<SpeedTestResult>();
        QVERIFY2(r.downloadMbps > 0, qPrintable(QString::number(r.downloadMbps)));
        QVERIFY2(r.uploadMbps > 0, qPrintable(QString::number(r.uploadMbps)));
    }

    void defaultLimitsStayModest()
    {
        // About 300 MB per test at most, whatever the speed.
        QVERIFY(SpeedTest::DefaultDownloadLimit + SpeedTest::DefaultUploadLimit <= 300'000'000);
    }

    void rateLimitIsExplained()
    {
        TestHttpServer server;
        server.status = 429;
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        const QString message = failed.at(0).at(0).toString();
        QVERIFY2(message.contains(u"429"_s) && message.contains(u"limits"_s), qPrintable(message));
        // The server answered, so it was reached.
        QVERIFY2(!message.contains(u"reach"_s) && message.contains(u"refused"_s), qPrintable(message));
    }

    void rateLimitReportsRetryAfter()
    {
        // A 429 tells how long to wait; the page counts that down. Without
        // the header the default wait applies, and nothing is reported for
        // other errors.
        TestHttpServer server;
        server.status = 429;
        server.retryAfter = "3500";
        SpeedTest test;
        quick(test);
        QSignalSpy limited(&test, &SpeedTest::rateLimited);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QCOMPARE(limited.count(), 1);
        QCOMPARE(limited.at(0).at(0).toLongLong(), qint64(3500000));

        server.retryAfter.clear();
        limited.clear();
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QCOMPARE(limited.count(), 1);
        QCOMPARE(limited.at(0).at(0).toLongLong(), SpeedTest::DefaultRetryAfterMs);

        server.status = 503;
        limited.clear();
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QCOMPARE(limited.count(), 0);
    }

    void retryAfterIsParsed_data()
    {
        QTest::addColumn<QByteArray>("header");
        QTest::addColumn<qint64>("expected");
        QTest::newRow("seconds") << QByteArray("120") << qint64(120000);
        QTest::newRow("spaces") << QByteArray(" 60 ") << qint64(60000);
        QTest::newRow("http date") << QByteArray("Wed, 09 Dec 2026 10:30:00 GMT") << qint64(30 * 60 * 1000);
        QTest::newRow("date in the past") << QByteArray("Wed, 09 Dec 2026 09:00:00 GMT") << qint64(1000);
        QTest::newRow("zero") << QByteArray("0") << qint64(1000);
        QTest::newRow("capped") << QByteArray("999999") << SpeedTest::MaxRetryAfterMs;
        QTest::newRow("missing") << QByteArray() << SpeedTest::DefaultRetryAfterMs;
        QTest::newRow("negative") << QByteArray("-5") << SpeedTest::DefaultRetryAfterMs;
        QTest::newRow("garbage") << QByteArray("soon") << SpeedTest::DefaultRetryAfterMs;
    }

    void retryAfterIsParsed()
    {
        QFETCH(QByteArray, header);
        QFETCH(qint64, expected);
        const QDateTime now(QDate(2026, 12, 9), QTime(10, 0), QTimeZone::UTC);
        QCOMPARE(SpeedTest::retryAfterMs(header, now), expected);
    }

    void noCookiesBetweenTests()
    {
        // Cookies from one test must not reach the server in the next one,
        // and every test opens new connections.
        TestHttpServer server;
        SpeedTest test;
        quick(test);
        for (int run = 0; run < 2; ++run) {
            QSignalSpy done(&test, &SpeedTest::finished);
            test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
            QVERIFY(done.wait(15000));
        }
        QVERIFY(server.requests > 4);
        QCOMPARE(server.requestsWithCookie, 0);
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

    // Review R1: an answer to a ping that never ends is refused, not buffered.
    void endlessPingBodyFails()
    {
        TestHttpServer server;
        server.misbehaviour = TestHttpServer::EndlessPingBody;
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        QElapsedTimer clock;
        clock.start();
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QVERIFY(clock.elapsed() < 5000);
        QVERIFY(!test.isRunning());
        // Only socket buffers fill up before the client gives up.
        QVERIFY2(server.bytesSent < 64 * 1048576, qPrintable(QString::number(server.bytesSent)));
    }

    // Review R1: a slow trickle keeps the transfer time-out away; the phase deadline still ends it.
    void slowPingHitsTheDeadline()
    {
        TestHttpServer server;
        server.misbehaviour = TestHttpServer::DripPingBody;
        SpeedTest test;
        quick(test);
        test.setPingDeadlineMs(1500);
        QSignalSpy failed(&test, &SpeedTest::failed);
        QSignalSpy done(&test, &SpeedTest::finished);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(5000));
        QVERIFY(done.isEmpty());
        QCOMPARE(test.phase(), SpeedTest::Idle);
    }

    // Review R1: the same for the answer to an upload.
    void endlessUploadAnswerFails()
    {
        TestHttpServer server;
        server.misbehaviour = TestHttpServer::EndlessUploadAnswer;
        SpeedTest test;
        quick(test);
        test.setPhaseDurationMs(3000);
        QSignalSpy failed(&test, &SpeedTest::failed);
        QSignalSpy done(&test, &SpeedTest::finished);
        qint64 sentBeforeUpload = -1;
        connect(&test, &SpeedTest::phaseChanged, this, [&](SpeedTest::Phase phase) {
            if (phase == SpeedTest::Upload) {
                sentBeforeUpload = server.bytesSent;
            }
        });
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(15000));
        QVERIFY(done.isEmpty());
        QVERIFY(sentBeforeUpload >= 0);
        const qint64 answer = server.bytesSent - sentBeforeUpload;
        QVERIFY2(answer < 64 * 1048576, qPrintable(QString::number(answer)));
    }

    // Review R3: compressed answers are counted as the bytes on the wire.
    void compressionIsNotRequested()
    {
        TestHttpServer server;
        SpeedTest test;
        quick(test);
        QSignalSpy done(&test, &SpeedTest::finished);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(done.wait(10000));
        const QByteArray headers = server.lastRequestHeaders.toLower();
        QVERIFY2(headers.contains("accept-encoding: identity"), headers.constData());
        QVERIFY(!headers.contains("gzip"));
        QVERIFY(headers.contains("accept-language: en"));
    }

    void gzipAnswerIsNotInflated()
    {
        // A server that compresses anyway: Qt must not decompress it, so the
        // result follows what was sent, not 1000 times more.
        TestHttpServer server;
        server.misbehaviour = TestHttpServer::GzipDownload;
        SpeedTest test;
        quick(test);
        QSignalSpy done(&test, &SpeedTest::finished);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QTRY_VERIFY_WITH_TIMEOUT(!done.isEmpty() || !failed.isEmpty(), 10000);
        if (!done.isEmpty()) {
            const auto result = done.at(0).at(0).value<SpeedTestResult>();
            const double wireMbps = SpeedTest::mbps(server.bytesSent, test.phaseDurationMs());
            QVERIFY2(result.downloadMbps <= wireMbps * 3, qPrintable(u"%1 > %2"_s.arg(result.downloadMbps).arg(wireMbps)));
        }
    }

    // Review R4: every upload refused: a failure, never a number.
    void rejectedUploadFails()
    {
        TestHttpServer server;
        server.postStatus = 413;
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        QSignalSpy done(&test, &SpeedTest::finished);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QVERIFY(done.isEmpty());
        QCOMPARE(failed.size(), 1);
        QVERIFY2(failed.at(0).at(0).toString().contains(u"413"_s), qPrintable(failed.at(0).at(0).toString()));
    }

    // Review R11: empty answers do not make the streams spin.
    void emptyDownloadsDoNotLoop()
    {
        TestHttpServer server;
        server.misbehaviour = TestHttpServer::EmptyDownload;
        SpeedTest test;
        quick(test);
        test.setPhaseDurationMs(2000);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QVERIFY2(server.requests < 20, qPrintable(QString::number(server.requests)));
    }

    // Redirects are not followed: they would add a hop or move the traffic elsewhere.
    void redirectFails()
    {
        TestHttpServer server;
        TestHttpServer other;
        server.status = 302;
        server.location = other.baseUrl().toEncoded() + "backend/empty.php";
        SpeedTest test;
        quick(test);
        QSignalSpy failed(&test, &SpeedTest::failed);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QVERIFY(failed.wait(10000));
        QCOMPARE(other.requests, 0);
    }

    void cancelInEveryPhase_data()
    {
        QTest::addColumn<int>("phase");
        QTest::newRow("ping") << int(SpeedTest::Ping);
        QTest::newRow("download") << int(SpeedTest::Download);
        QTest::newRow("upload") << int(SpeedTest::Upload);
    }

    void cancelInEveryPhase()
    {
        QFETCH(int, phase);
        TestHttpServer server;
        SpeedTest test;
        quick(test);
        test.setPhaseDurationMs(3000);
        test.setPingCount(50);
        QSignalSpy done(&test, &SpeedTest::finished);
        QSignalSpy failed(&test, &SpeedTest::failed);
        if (phase == SpeedTest::Ping) {
            server.misbehaviour = TestHttpServer::DripPingBody; // stays in Ping
        }
        test.setPingCount(phase == SpeedTest::Ping ? 50 : 2);
        test.start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QTRY_COMPARE_WITH_TIMEOUT(int(test.phase()), phase, 10000);
        test.cancel();
        QCOMPARE(test.phase(), SpeedTest::Idle);
        QTest::qWait(300);
        QVERIFY(done.isEmpty());
        QVERIFY(failed.isEmpty());
    }

    void destroyWhileRunning()
    {
        // Under ASan: no slot may run on a destroyed SpeedTest.
        TestHttpServer server;
        auto *test = new SpeedTest;
        quick(*test);
        test->setPhaseDurationMs(3000);
        test->start(SpeedTestServer::libreSpeed(server.baseUrl()));
        QTRY_COMPARE_WITH_TIMEOUT(test->phase(), SpeedTest::Download, 10000);
        delete test;
        QTest::qWait(300);
    }

    void routeToLoopbackIsLo()
    {
        // Review R10: the interface comes from the route to the server itself.
        QCOMPARE(SpeedTest::interfaceForPeer(QHostAddress(QHostAddress::LocalHost)), loopbackName());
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
