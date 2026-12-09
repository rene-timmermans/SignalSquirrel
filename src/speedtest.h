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

class QDateTime;
class QHostAddress;
class QHostInfo;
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
    // A direction also ends once this much has been transferred, so a fast
    // connection does not move gigabytes: servers such as Cloudflare limit
    // the volume per address.
    void setPhaseByteLimit(qint64 download, qint64 upload);
    static constexpr qint64 DefaultDownloadLimit = 200'000'000;
    static constexpr qint64 DefaultUploadLimit = 100'000'000;
    // Size of one download request and of one upload body.
    void setChunkBytes(qint64 download, qint64 upload);
    // The ping phase as a whole ends with an error after this long.
    void setPingDeadlineMs(int ms);

    // Largest body accepted in answer to a ping or an upload.
    static constexpr qint64 MaxSmallBody = qint64(64) * 1024;

    // Fields other than the measurements are copied into the result.
    void start(const SpeedTestServer &server, const SpeedTestResult &context = {});
    void cancel();
    bool isRunning() const;
    Phase phase() const;

    // Throughput in Mbit/s from bytes moved during elapsedMs.
    static double mbps(qint64 bytes, qint64 elapsedMs);
    // Speed of a phase: after the warm-up when that leaves a usable window,
    // otherwise over the whole phase (a fast link can reach the data limit
    // in the same sample that ends the warm-up).
    static double phaseMbps(qint64 bytes, qint64 elapsedMs, qint64 bytesAtWarmup, qint64 warmupMs);
    // The time the server reports to have spent on a request, in milliseconds:
    // the "dur" parameters of the Server-Timing metrics added up (Cloudflare
    // reports its edge and its worker separately), quoted text ignored; 0 when
    // absent or not a sensible number.
    static double serverTimingMs(const QByteArray &header);
    // How long a "429 Too Many Requests" asks to wait, from its Retry-After
    // header: seconds or an HTTP date. Without a usable header the wait is
    // DefaultRetryAfterMs; it never exceeds MaxRetryAfterMs.
    static qint64 retryAfterMs(const QByteArray &header, const QDateTime &now);
    static constexpr qint64 DefaultRetryAfterMs = qint64(5) * 60 * 1000;
    static constexpr qint64 MaxRetryAfterMs = qint64(2) * 60 * 60 * 1000;
    // Median of the round trips, and the mean difference between consecutive ones.
    static double median(QList<double> values);
    static double jitter(const QList<double> &values);

    // Interfaces with a default route, best (lowest metric) first, from the
    // contents of /proc/net/route and /proc/net/ipv6_route.
    static QStringList defaultRouteInterfaces(const QByteArray &ipv4Routes, const QByteArray &ipv6Routes);
    static QStringList defaultRouteInterfaces();
    // The interface whose address the kernel picks to reach peer; empty when unknown.
    static QString interfaceForPeer(const QHostAddress &peer);

Q_SIGNALS:
    void phaseChanged(SpeedTest::Phase phase);
    // value: Mbit/s, or milliseconds during Ping; fraction: of the phase.
    void progress(SpeedTest::Phase phase, double value, double fraction);
    void finished(const SpeedTestResult &result);
    void failed(const QString &message);
    // The server refused with 429; emitted just before failed().
    void rateLimited(qint64 retryAfterMs);
    // The interface the traffic to the server actually uses, once the name is resolved.
    void routeResolved(const QString &interfaceName);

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
    // Whether a finished reply was a 2xx answer; otherwise the reason.
    bool succeeded(QNetworkReply *reply, QString *error) const;
    // Discards a body that should be (nearly) empty; aborts it when it is not.
    void limitSmallBody(QNetworkReply *reply);
    void resolveRoute();

    QNetworkAccessManager *m_nam;
    SpeedTestServer m_server;
    SpeedTestResult m_result;
    Phase m_phase = Idle;
    int m_durationMs = 10000;
    qint64 m_downloadLimit = DefaultDownloadLimit;
    qint64 m_uploadLimit = DefaultUploadLimit;
    qint64 phaseLimit() const;
    int m_streams = 4;
    int m_pingDeadlineMs = 20000;
    QTimer m_pingDeadline;
    int m_failedStreams = 0;
    QHash<QNetworkReply *, qint64> m_received; // body bytes per running reply
    int m_lookupId = -1;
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
    mutable qint64 m_retryAfterMs = 0; // set by succeeded() on a 429
    QHash<QNetworkReply *, qint64> m_progress; // bytes counted per running upload
    QList<QPointer<QNetworkReply>> m_replies;
};
