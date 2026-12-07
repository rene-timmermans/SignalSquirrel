// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedtest.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUrlQuery>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
constexpr int PingTimeoutMs = 5000;
constexpr int SampleIntervalMs = 200;

QUrl withCacheBuster(QUrl url)
{
    QUrlQuery query(url);
    query.addQueryItem(u"r"_s, QString::number(QRandomGenerator::global()->generate64(), 36));
    url.setQuery(query);
    return url;
}

QNetworkRequest makeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    // Separate connections per stream; HTTP/2 would put them on one.
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setHeader(QNetworkRequest::UserAgentHeader, u"SignalSquirrel/%1"_s.arg(QCoreApplication::applicationVersion()));
    return request;
}
}

SpeedTestServer SpeedTestServer::cloudflare()
{
    return {Cloudflare, QUrl(u"https://speed.cloudflare.com/"_s)};
}

SpeedTestServer SpeedTestServer::libreSpeed(const QUrl &base)
{
    QUrl url = base;
    if (!url.path().endsWith(QLatin1Char('/'))) {
        url.setPath(url.path() + QLatin1Char('/'));
    }
    url.setQuery(QString());
    url.setFragment(QString());
    return {LibreSpeed, url};
}

QString SpeedTestServer::displayName() const
{
    return kind == Cloudflare ? u"Cloudflare"_s : base.host();
}

QUrl SpeedTestServer::pingUrl() const
{
    return kind == Cloudflare ? base.resolved(QUrl(u"__down?bytes=0"_s)) : base.resolved(QUrl(u"backend/empty.php"_s));
}

QUrl SpeedTestServer::downloadUrl(qint64 bytes) const
{
    if (kind == Cloudflare) {
        return base.resolved(QUrl(u"__down?bytes=%1"_s.arg(bytes)));
    }
    // LibreSpeed sends ckSize chunks of 1 MiB.
    return base.resolved(QUrl(u"backend/garbage.php?ckSize=%1"_s.arg(std::max<qint64>(1, bytes / 1048576))));
}

QUrl SpeedTestServer::uploadUrl() const
{
    return kind == Cloudflare ? base.resolved(QUrl(u"__up"_s)) : base.resolved(QUrl(u"backend/empty.php"_s));
}

SpeedTest::SpeedTest(QObject *parent)
    : QObject(parent)
    , m_nam(new QNetworkAccessManager(this))
{
    m_sampler.setInterval(SampleIntervalMs);
    connect(&m_sampler, &QTimer::timeout, this, &SpeedTest::sample);
}

SpeedTest::~SpeedTest()
{
    abortAll();
}

void SpeedTest::setPhaseDurationMs(int ms)
{
    m_durationMs = std::max(100, ms);
}

int SpeedTest::phaseDurationMs() const
{
    return m_durationMs;
}

void SpeedTest::setStreams(int streams)
{
    m_streams = std::clamp(streams, 1, 6); // Qt opens at most six connections per host
}

void SpeedTest::setPingCount(int count)
{
    m_pingCount = std::max(1, count);
}

void SpeedTest::setChunkBytes(qint64 download, qint64 upload)
{
    m_downloadChunk = std::max<qint64>(1, download);
    if (upload != m_uploadChunk) {
        m_uploadBody.clear();
    }
    m_uploadChunk = std::max<qint64>(1, upload);
}

bool SpeedTest::isRunning() const
{
    return m_phase != Idle;
}

SpeedTest::Phase SpeedTest::phase() const
{
    return m_phase;
}

double SpeedTest::mbps(qint64 bytes, qint64 elapsedMs)
{
    if (elapsedMs <= 0) {
        return 0;
    }
    return double(bytes) * 8.0 / 1000.0 / double(elapsedMs);
}

double SpeedTest::serverTimingMs(const QByteArray &header)
{
    // Cloudflare reports its edge and its worker separately; both are time
    // spent on the server, not on the way there and back.
    static const QRegularExpression dur(u"dur=([0-9]+(?:\\.[0-9]+)?)"_s);
    double total = 0;
    auto it = dur.globalMatch(QString::fromLatin1(header));
    while (it.hasNext()) {
        total += it.next().captured(1).toDouble();
    }
    return total;
}

double SpeedTest::median(QList<double> values)
{
    if (values.isEmpty()) {
        return NAN;
    }
    std::sort(values.begin(), values.end());
    const qsizetype n = values.size();
    return n % 2 == 1 ? values.at(n / 2) : (values.at(n / 2 - 1) + values.at(n / 2)) / 2.0;
}

double SpeedTest::jitter(const QList<double> &values)
{
    if (values.size() < 2) {
        return NAN;
    }
    double sum = 0;
    for (qsizetype i = 1; i < values.size(); ++i) {
        sum += std::abs(values.at(i) - values.at(i - 1));
    }
    return sum / double(values.size() - 1);
}

QStringList SpeedTest::defaultRouteInterfaces(const QByteArray &ipv4Routes, const QByteArray &ipv6Routes)
{
    struct Route {
        QString iface;
        quint64 metric = 0;
    };
    QList<Route> v4;
    QList<Route> v6;
    // /proc/net/route: Iface Destination Gateway Flags RefCnt Use Metric Mask ...
    const auto lines4 = ipv4Routes.split('\n');
    for (qsizetype i = 1; i < lines4.size(); ++i) {
        const auto f = lines4.at(i).simplified().split(' ');
        if (f.size() < 8) {
            continue;
        }
        bool ok = false;
        const uint flags = f.at(3).toUInt(&ok, 16);
        if (ok && (flags & 0x1) && f.at(1) == "00000000" && f.at(7) == "00000000") {
            v4.append({QString::fromLatin1(f.at(0)), f.at(6).toULongLong()});
        }
    }
    // /proc/net/ipv6_route: dest prefixlen src srclen nexthop metric refcnt use flags iface
    const auto lines6 = ipv6Routes.split('\n');
    for (const auto &line : lines6) {
        const auto f = line.simplified().split(' ');
        if (f.size() < 10) {
            continue;
        }
        bool ok = false;
        const uint flags = f.at(8).toUInt(&ok, 16);
        const bool isDefault = f.at(0) == QByteArray(32, '0') && f.at(1) == "00";
        if (ok && isDefault && (flags & 0x1) && !(flags & 0x200) && f.at(9) != "lo") {
            v6.append({QString::fromLatin1(f.at(9)), f.at(5).toULongLong(nullptr, 16)});
        }
    }
    const auto byMetric = [](const Route &a, const Route &b) {
        return a.metric < b.metric;
    };
    std::stable_sort(v4.begin(), v4.end(), byMetric);
    std::stable_sort(v6.begin(), v6.end(), byMetric);
    QStringList result;
    const auto all = v4 + v6;
    for (const auto &r : all) {
        if (!result.contains(r.iface)) {
            result << r.iface;
        }
    }
    return result;
}

QStringList SpeedTest::defaultRouteInterfaces()
{
    QFile v4(u"/proc/net/route"_s);
    QFile v6(u"/proc/net/ipv6_route"_s);
    const QByteArray a = v4.open(QIODevice::ReadOnly) ? v4.readAll() : QByteArray();
    const QByteArray b = v6.open(QIODevice::ReadOnly) ? v6.readAll() : QByteArray();
    return defaultRouteInterfaces(a, b);
}

void SpeedTest::start(const SpeedTestServer &server, const SpeedTestResult &context)
{
    if (isRunning()) {
        return;
    }
    m_server = server;
    m_result = context;
    m_result.timestampMs = QDateTime::currentMSecsSinceEpoch();
    m_result.server = server.displayName();
    m_result.downloadMbps = m_result.uploadMbps = m_result.pingMs = m_result.jitterMs = NAN;
    if (m_result.routeInterface.isEmpty()) {
        m_result.routeInterface = defaultRouteInterfaces().value(0);
    }
    m_lastError.clear();
    startPing();
}

void SpeedTest::cancel()
{
    if (!isRunning()) {
        return;
    }
    abortAll();
    setPhase(Idle);
}

void SpeedTest::setPhase(Phase phase)
{
    if (m_phase != phase) {
        m_phase = phase;
        Q_EMIT phaseChanged(phase);
    }
}

QNetworkReply *SpeedTest::track(QNetworkReply *reply)
{
    m_replies << reply;
    return reply;
}

void SpeedTest::abortAll()
{
    m_sampler.stop();
    const auto replies = m_replies;
    m_replies.clear();
    m_progress.clear();
    for (const auto &reply : replies) {
        if (reply) {
            disconnect(reply, nullptr, this, nullptr);
            reply->abort();
            reply->deleteLater();
        }
    }
}

void SpeedTest::fail(const QString &message)
{
    abortAll();
    setPhase(Idle);
    Q_EMIT failed(message);
}

void SpeedTest::startPing()
{
    setPhase(Ping);
    m_rtts.clear();
    m_pingsSent = 0;
    sendPing();
}

// One request at a time; the first only opens the connection and is not counted.
void SpeedTest::sendPing()
{
    QNetworkRequest request = makeRequest(withCacheBuster(m_server.pingUrl()));
    request.setTransferTimeout(PingTimeoutMs);
    QNetworkReply *reply = track(m_nam->get(request));
    ++m_pingsSent;
    m_pingClock.start();
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const double elapsed = double(m_pingClock.nsecsElapsed()) / 1e6;
        m_replies.removeAll(reply);
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            fail(i18n("Could not reach %1: %2", m_server.displayName(), reply->errorString()));
            return;
        }
        if (m_pingsSent > 1) {
            const double rtt = std::max(0.0, elapsed - serverTimingMs(reply->rawHeader("Server-Timing")));
            m_rtts << rtt;
            Q_EMIT progress(Ping, rtt, double(m_rtts.size()) / m_pingCount);
        }
        if (m_rtts.size() < m_pingCount) {
            sendPing();
            return;
        }
        m_result.pingMs = median(m_rtts);
        m_result.jitterMs = jitter(m_rtts);
        startTransfer(Download);
    });
}

void SpeedTest::startTransfer(Phase phase)
{
    setPhase(phase);
    m_bytes = 0;
    m_bytesAtWarmup = -1;
    // TCP needs a moment to reach full speed; the first fifth does not count.
    m_warmupMs = m_durationMs / 5;
    if (phase == Upload && m_uploadBody.size() != m_uploadChunk) {
        // Random data: nothing on the way can compress it.
        m_uploadBody.resize(m_uploadChunk);
        QRandomGenerator::global()->fillRange(reinterpret_cast<quint32 *>(m_uploadBody.data()), m_uploadBody.size() / qsizetype(sizeof(quint32)));
    }
    m_clock.start();
    for (int i = 0; i < m_streams; ++i) {
        startStream();
    }
    m_sampler.start();
}

void SpeedTest::startStream()
{
    const Phase phase = m_phase;
    QNetworkReply *reply = nullptr;
    if (phase == Download) {
        reply = track(m_nam->get(makeRequest(withCacheBuster(m_server.downloadUrl(m_downloadChunk)))));
        connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
            m_bytes += reply->skip(reply->bytesAvailable());
        });
    } else {
        QNetworkRequest request = makeRequest(withCacheBuster(m_server.uploadUrl()));
        request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/octet-stream"_s);
        reply = track(m_nam->post(request, m_uploadBody));
        m_progress.insert(reply, 0);
        connect(reply, &QNetworkReply::uploadProgress, this, [this, reply](qint64 sent, qint64) {
            const qint64 before = m_progress.value(reply);
            if (sent > before) {
                m_bytes += sent - before;
                m_progress.insert(reply, sent);
            }
        });
    }
    connect(reply, &QNetworkReply::finished, this, [this, reply, phase] {
        m_replies.removeAll(reply);
        m_progress.remove(reply);
        reply->deleteLater();
        if (m_phase != phase) {
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            m_lastError = reply->errorString();
            if (m_replies.isEmpty() && m_bytes == 0) {
                fail(i18n("Could not reach %1: %2", m_server.displayName(), m_lastError));
            }
            return; // this stream stops; the others carry on
        }
        if (m_clock.elapsed() < m_durationMs) {
            startStream();
        }
    });
}

void SpeedTest::sample()
{
    const qint64 elapsed = m_clock.elapsed();
    if (m_bytesAtWarmup < 0 && elapsed >= m_warmupMs) {
        m_bytesAtWarmup = m_bytes;
        m_warmupMs = elapsed;
    }
    const double value = m_bytesAtWarmup >= 0 && elapsed > m_warmupMs ? mbps(m_bytes - m_bytesAtWarmup, elapsed - m_warmupMs) : mbps(m_bytes, elapsed);
    Q_EMIT progress(m_phase, value, std::min(1.0, double(elapsed) / m_durationMs));
    if (elapsed >= m_durationMs || (m_replies.isEmpty() && m_bytes > 0)) {
        endTransfer();
    }
}

void SpeedTest::endTransfer()
{
    const qint64 elapsed = m_clock.elapsed();
    const Phase phase = m_phase;
    abortAll();
    if (m_bytes == 0) {
        fail(m_lastError.isEmpty() ? i18n("No data was transferred to or from %1.", m_server.displayName())
                                   : i18n("Could not reach %1: %2", m_server.displayName(), m_lastError));
        return;
    }
    const double value = m_bytesAtWarmup >= 0 && elapsed > m_warmupMs ? mbps(m_bytes - m_bytesAtWarmup, elapsed - m_warmupMs) : mbps(m_bytes, elapsed);
    if (phase == Download) {
        m_result.downloadMbps = value;
        startTransfer(Upload);
        return;
    }
    m_result.uploadMbps = value;
    setPhase(Idle);
    Q_EMIT finished(m_result);
}
