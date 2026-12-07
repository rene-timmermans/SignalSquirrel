// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <cmath>

class QNetworkAccessManager;
class QNetworkReply;

// Where a speed test runs against: Cloudflare's public speed test, or a
// LibreSpeed server of your own (for example on the LAN, to measure only the
// Wi-Fi link).
struct SpeedTestServer {
    enum Kind {
        Cloudflare,
        LibreSpeed
    };
    Kind kind = Cloudflare;
    QUrl base;

    static SpeedTestServer cloudflare();
    // base is the address the LibreSpeed web page is served from; the backend
    // scripts are expected below it, in backend/.
    static SpeedTestServer libreSpeed(const QUrl &base);

    QString displayName() const;
    QUrl pingUrl() const;
    QUrl downloadUrl(qint64 bytes) const;
    QUrl uploadUrl() const;
};

struct SpeedTestResult {
    qint64 timestampMs = 0;
    QString server;
    double downloadMbps = NAN;
    double uploadMbps = NAN;
    double pingMs = NAN;
    double jitterMs = NAN;
    // The Wi-Fi connection at the start of the test.
    QString interfaceName;
    QString ssid;
    QString bssid;
    int channel = 0;
    double signalDbm = NAN;
    QString routeInterface; // where the default route went; empty when unknown
};
Q_DECLARE_METATYPE(SpeedTestResult)

class SpeedTest : public QObject
{
    Q_OBJECT
public:
    enum Phase {
        Idle,
        Ping,
        Download,
        Upload
    };
    Q_ENUM(Phase)

    explicit SpeedTest(QObject *parent = nullptr);
    ~SpeedTest() override;

    // Measuring time per direction, and parallel connections.
    void setPhaseDurationMs(int ms);
    int phaseDurationMs() const;
    void setStreams(int streams);
    void setPingCount(int count);
    // Size of one download request and of one upload body.
    void setChunkBytes(qint64 download, qint64 upload);

    // Fields other than the measurements are copied into the result.
    void start(const SpeedTestServer &server, const SpeedTestResult &context = {});
    void cancel();
    bool isRunning() const;
    Phase phase() const;

    // Throughput in Mbit/s from bytes moved during elapsedMs.
    static double mbps(qint64 bytes, qint64 elapsedMs);
    // The time the server reports to have spent on a request (all "dur="
    // values of the Server-Timing header added up), in milliseconds; 0 when absent.
    static double serverTimingMs(const QByteArray &header);
    // Median of the round trips, and the mean difference between consecutive ones.
    static double median(QList<double> values);
    static double jitter(const QList<double> &values);

    // Interfaces with a default route, best (lowest metric) first, from the
    // contents of /proc/net/route and /proc/net/ipv6_route.
    static QStringList defaultRouteInterfaces(const QByteArray &ipv4Routes, const QByteArray &ipv6Routes);
    static QStringList defaultRouteInterfaces();

Q_SIGNALS:
    void phaseChanged(SpeedTest::Phase phase);
    // value: Mbit/s, or milliseconds during Ping; fraction: of the phase.
    void progress(SpeedTest::Phase phase, double value, double fraction);
    void finished(const SpeedTestResult &result);
    void failed(const QString &message);

private:
    void setPhase(Phase phase);
    void startPing();
    void sendPing();
    void startTransfer(Phase phase);
    void startStream();
    void sample();
    void endTransfer();
    void fail(const QString &message);
    void abortAll();
    QNetworkReply *track(QNetworkReply *reply);

    QNetworkAccessManager *m_nam;
    SpeedTestServer m_server;
    SpeedTestResult m_result;
    Phase m_phase = Idle;
    int m_durationMs = 10000;
    int m_streams = 4;
    int m_pingCount = 10;
    qint64 m_downloadChunk = 25'000'000;
    qint64 m_uploadChunk = 8'000'000;
    QByteArray m_uploadBody;

    // Ping
    QList<double> m_rtts;
    int m_pingsSent = 0;
    QElapsedTimer m_pingClock;

    // Transfer
    QElapsedTimer m_clock;
    QTimer m_sampler;
    qint64 m_bytes = 0;
    qint64 m_bytesAtWarmup = -1;
    qint64 m_warmupMs = 0;
    QString m_lastError;
    QHash<QNetworkReply *, qint64> m_progress; // bytes counted per running upload
    QList<QPointer<QNetworkReply>> m_replies;
};
