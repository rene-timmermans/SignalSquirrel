// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedtest.h"

#include <KLocalizedString>

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QHostInfo>
#include <QNetworkAccessManager>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QUdpSocket>
#include <QUrlQuery>

#include <algorithm>
#include <utility>

#ifdef Q_OS_WIN
// clang-format off
#include <winsock2.h>
#include <ws2ipdef.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
// clang-format on
#endif

using namespace Qt::StringLiterals;

namespace
{
constexpr int PingTimeoutMs = 5000;
constexpr int SampleIntervalMs = 200;
// Download replies keep at most this much unread: back-pressure instead of
// letting Qt queue data while the GUI thread is busy.
constexpr qint64 DownloadReadBuffer = qint64(256) * 1024;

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
    // Count what crosses the network: no transparent decompression (set by
    // hand, Qt does not decompress), and no hint of the user's language.
    request.setRawHeader("Accept-Encoding", "identity");
    request.setRawHeader("Accept-Language", "en");
    // No cookies: a test needs none, and a server must not recognise the
    // previous test by them (Cloudflare kept answering 429 for a whole
    // session once it had limited one test).
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    // A redirect would add a hop to the ping or send the traffic elsewhere.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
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
    m_pingDeadline.setSingleShot(true);
    connect(&m_pingDeadline, &QTimer::timeout, this, [this] {
        fail(i18n("%1 did not answer the ping in time.", m_server.displayName()));
    });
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

void SpeedTest::setPhaseByteLimit(qint64 download, qint64 upload)
{
    m_downloadLimit = std::max<qint64>(1, download);
    m_uploadLimit = std::max<qint64>(1, upload);
}

qint64 SpeedTest::phaseLimit() const
{
    return m_phase == Upload ? m_uploadLimit : m_downloadLimit;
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

void SpeedTest::setPingDeadlineMs(int ms)
{
    m_pingDeadlineMs = std::max(100, ms);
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

double SpeedTest::phaseMbps(qint64 bytes, qint64 elapsedMs, qint64 bytesAtWarmup, qint64 warmupMs)
{
    const qint64 window = elapsedMs - warmupMs;
    if (bytesAtWarmup >= 0 && window >= SampleIntervalMs / 2 && bytes > bytesAtWarmup) {
        return mbps(bytes - bytesAtWarmup, window);
    }
    return mbps(bytes, elapsedMs);
}

double SpeedTest::serverTimingMs(const QByteArray &header)
{
    // Metrics are separated by commas, parameters by semicolons; quoted
    // values (a desc) may contain either and are skipped as a whole.
    double total = 0;
    QByteArray token;
    bool quoted = false;
    const auto takeParameter = [&total](QByteArray parameter) {
        parameter = parameter.trimmed();
        const qsizetype eq = parameter.indexOf('=');
        if (eq > 0 && parameter.left(eq).trimmed().toLower() == "dur") {
            bool ok = false;
            const double value = parameter.mid(eq + 1).trimmed().toDouble(&ok);
            if (ok && std::isfinite(value) && value >= 0 && value < 60000) {
                total += value;
            }
        }
    };
    for (const char c : header) {
        if (c == '"') {
            quoted = !quoted;
            token += c;
        } else if (!quoted && (c == ';' || c == ',')) {
            takeParameter(token);
            token.clear();
        } else {
            token += c;
        }
    }
    takeParameter(token);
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

#ifdef Q_OS_WIN
QStringList SpeedTest::defaultRouteInterfaces()
{
    // Windows ranks routes by the route metric plus the interface metric.
    struct Route {
        QString iface;
        quint64 metric = 0;
    };
    QList<Route> routes;
    MIB_IPFORWARD_TABLE2 *table = nullptr;
    if (GetIpForwardTable2(AF_UNSPEC, &table) == NO_ERROR) {
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const MIB_IPFORWARD_ROW2 &row = table->Table[i];
            if (row.DestinationPrefix.PrefixLength != 0 || row.Loopback) {
                continue;
            }
            // Only the family and the index are needed for the lookup.
            MIB_IPINTERFACE_ROW ifRow = {};
            ifRow.Family = row.DestinationPrefix.Prefix.si_family;
            ifRow.InterfaceIndex = row.InterfaceIndex;
            if (GetIpInterfaceEntry(&ifRow) != NO_ERROR || !ifRow.Connected) {
                continue;
            }
            const QString name = QNetworkInterface::interfaceNameFromIndex(int(row.InterfaceIndex));
            if (!name.isEmpty()) {
                routes.append({name, quint64(row.Metric) + ifRow.Metric});
            }
        }
        FreeMibTable(table);
    }
    std::stable_sort(routes.begin(), routes.end(), [](const Route &a, const Route &b) {
        return a.metric < b.metric;
    });
    QStringList result;
    for (const auto &r : std::as_const(routes)) {
        if (!result.contains(r.iface)) {
            result << r.iface;
        }
    }
    return result;
}
#else
QStringList SpeedTest::defaultRouteInterfaces()
{
    QFile v4(u"/proc/net/route"_s);
    QFile v6(u"/proc/net/ipv6_route"_s);
    const QByteArray a = v4.open(QIODevice::ReadOnly) ? v4.readAll() : QByteArray();
    const QByteArray b = v6.open(QIODevice::ReadOnly) ? v6.readAll() : QByteArray();
    return defaultRouteInterfaces(a, b);
}
#endif

QString SpeedTest::interfaceForPeer(const QHostAddress &peer)
{
    // Connecting a UDP socket sends nothing; the kernel only picks the route
    // and with it the local address, as it will for the real connections.
    QUdpSocket socket;
    socket.connectToHost(peer, 443);
    if (!socket.waitForConnected(0) && socket.state() != QAbstractSocket::ConnectedState) {
        return {};
    }
    const QHostAddress local = socket.localAddress();
    if (local.isNull()) {
        return {};
    }
    const auto interfaces = QNetworkInterface::allInterfaces();
    for (const auto &iface : interfaces) {
        const auto entries = iface.addressEntries();
        for (const auto &entry : entries) {
            if (entry.ip().isEqual(local, QHostAddress::TolerantConversion)) {
                return iface.name();
            }
        }
    }
    return {};
}

void SpeedTest::resolveRoute()
{
    const QString host = m_server.base.host();
    QHostAddress literal;
    if (literal.setAddress(host)) {
        const QString iface = interfaceForPeer(literal);
        if (!iface.isEmpty()) {
            m_result.routeInterface = iface;
            Q_EMIT routeResolved(iface);
        }
        return;
    }
    if (m_lookupId >= 0) {
        QHostInfo::abortHostLookup(m_lookupId);
    }
    m_lookupId = QHostInfo::lookupHost(host, this, [this](const QHostInfo &info) {
        m_lookupId = -1;
        const auto addresses = info.addresses();
        if (!isRunning() || addresses.isEmpty()) {
            return;
        }
        const QString iface = interfaceForPeer(addresses.first());
        if (!iface.isEmpty()) {
            m_result.routeInterface = iface;
            Q_EMIT routeResolved(iface);
        }
    });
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
    m_retryAfterMs = 0;
    // Every test starts on new connections, as after a restart of the app.
    m_nam->clearConnectionCache();
    resolveRoute();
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
    m_pingDeadline.stop();
    const auto replies = m_replies;
    m_replies.clear();
    m_progress.clear();
    m_received.clear();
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
    if (m_retryAfterMs > 0) {
        Q_EMIT rateLimited(m_retryAfterMs);
    }
    Q_EMIT failed(message);
}

qint64 SpeedTest::retryAfterMs(const QByteArray &header, const QDateTime &now)
{
    const QByteArray value = header.trimmed();
    qint64 ms = -1;
    bool isNumber = false;
    const qint64 seconds = value.toLongLong(&isNumber);
    if (isNumber && seconds >= 0) {
        ms = std::min(seconds, MaxRetryAfterMs / 1000) * 1000;
    } else if (!value.isEmpty()) {
        // HTTP dates end in "GMT", which Qt's RFC 2822 parser does not take.
        QString date = QString::fromLatin1(value);
        if (date.endsWith(u" GMT"_s)) {
            date = date.chopped(4) + u" +0000"_s;
        }
        const QDateTime until = QDateTime::fromString(date, Qt::RFC2822Date);
        if (until.isValid()) {
            ms = std::max<qint64>(0, now.msecsTo(until));
        }
    }
    if (ms < 0) {
        return DefaultRetryAfterMs;
    }
    return std::clamp<qint64>(ms, 1000, MaxRetryAfterMs);
}

bool SpeedTest::succeeded(QNetworkReply *reply, QString *error) const
{
    // The status code says more than Qt's error text, which repeats the
    // server's own reason phrase.
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status == 429) {
        *error = i18n("HTTP status 429: the server limits how much you can test from this address");
        if (m_retryAfterMs == 0) {
            m_retryAfterMs = retryAfterMs(reply->rawHeader("Retry-After"), QDateTime::currentDateTimeUtc());
        }
        return false;
    }
    if (status != 0 && (status < 200 || status > 299)) {
        *error = i18n("HTTP status %1", status);
        return false;
    }
    if (reply->error() != QNetworkReply::NoError) {
        *error = reply->errorString();
        return false;
    }
    if (status == 0) {
        *error = i18n("no HTTP answer");
        return false;
    }
    return true;
}

void SpeedTest::limitSmallBody(QNetworkReply *reply)
{
    reply->setReadBufferSize(MaxSmallBody);
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        const qint64 skipped = reply->skip(reply->bytesAvailable());
        const qint64 total = m_received.value(reply) + std::max<qint64>(0, skipped);
        m_received.insert(reply, total);
        if (total > MaxSmallBody) {
            // The finished handler sees the error.
            reply->setProperty("tooLarge", true);
            reply->abort();
        }
    });
}

void SpeedTest::startPing()
{
    setPhase(Ping);
    m_rtts.clear();
    m_pingsSent = 0;
    m_pingDeadline.start(m_pingDeadlineMs);
    sendPing();
}

// One request at a time; the first only opens the connection and is not counted.
void SpeedTest::sendPing()
{
    QNetworkRequest request = makeRequest(withCacheBuster(m_server.pingUrl()));
    request.setTransferTimeout(PingTimeoutMs);
    QNetworkReply *reply = track(m_nam->get(request));
    limitSmallBody(reply);
    ++m_pingsSent;
    m_pingClock.start();
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        const double elapsed = double(m_pingClock.nsecsElapsed()) / 1e6;
        m_replies.removeAll(reply);
        m_received.remove(reply);
        reply->deleteLater();
        QString error;
        if (reply->property("tooLarge").toBool()) {
            fail(i18n("%1 answered the ping with unexpected data.", m_server.displayName()));
            return;
        }
        if (!succeeded(reply, &error)) {
            // An HTTP status means the server was reached but said no.
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 0) {
                fail(i18nc("@info server name, then the reason", "%1 refused the test: %2", m_server.displayName(), error));
            } else {
                fail(i18n("Could not reach %1: %2", m_server.displayName(), error));
            }
            return;
        }
        if (m_pingsSent > 1) {
            const double server = std::min(elapsed, serverTimingMs(reply->rawHeader("Server-Timing")));
            const double rtt = elapsed - server;
            m_rtts << rtt;
            Q_EMIT progress(Ping, rtt, double(m_rtts.size()) / m_pingCount);
        }
        if (m_rtts.size() < m_pingCount) {
            sendPing();
            return;
        }
        m_pingDeadline.stop();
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
    m_failedStreams = 0;
    m_lastError.clear();
    // TCP needs a moment to reach full speed; the first fifth does not count.
    m_warmupMs = m_durationMs / 5;
    if (phase == Upload && m_uploadBody.size() != m_uploadChunk) {
        // Random data: nothing on the way can compress it.
        m_uploadBody = QByteArray(m_uploadChunk, '\0');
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
        reply->setReadBufferSize(DownloadReadBuffer);
        m_received.insert(reply, 0);
        connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
            const qint64 skipped = std::max<qint64>(0, reply->skip(reply->bytesAvailable()));
            m_bytes += skipped;
            m_received[reply] += skipped;
        });
    } else {
        QNetworkRequest request = makeRequest(withCacheBuster(m_server.uploadUrl()));
        request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/octet-stream"_s);
        reply = track(m_nam->post(request, m_uploadBody));
        limitSmallBody(reply);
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
        const qint64 moved = phase == Download ? m_received.value(reply) : m_progress.value(reply);
        m_replies.removeAll(reply);
        m_progress.remove(reply);
        m_received.remove(reply);
        reply->deleteLater();
        if (m_phase != phase) {
            return;
        }
        QString error;
        if (reply->property("tooLarge").toBool()) {
            error = i18n("unexpected data in the answer");
        } else if (succeeded(reply, &error) && moved == 0) {
            error = i18n("the server sent no data");
        }
        if (!error.isEmpty()) {
            // This stream stops; the others carry on. When all have stopped,
            // sample() ends the phase as failed.
            m_lastError = std::move(error);
            ++m_failedStreams;
            return;
        }
        if (m_clock.elapsed() < m_durationMs && m_bytes < phaseLimit()) {
            startStream();
        }
    });
}

void SpeedTest::sample()
{
    const qint64 elapsed = m_clock.elapsed();
    // TCP ramps up during the first fifth of the time or of the data,
    // whichever comes first; that part does not count.
    const qint64 limit = phaseLimit();
    if (m_bytesAtWarmup < 0 && (elapsed >= m_warmupMs || m_bytes >= limit / 5)) {
        m_bytesAtWarmup = m_bytes;
        m_warmupMs = elapsed;
    }
    const double value = phaseMbps(m_bytes, elapsed, m_bytesAtWarmup, m_warmupMs);
    Q_EMIT progress(m_phase, value, std::min(1.0, std::max(double(elapsed) / m_durationMs, double(m_bytes) / double(limit))));
    if (elapsed >= m_durationMs || m_bytes >= limit || m_replies.isEmpty()) {
        endTransfer();
    }
}

void SpeedTest::endTransfer()
{
    const qint64 elapsed = m_clock.elapsed();
    const Phase phase = m_phase;
    const bool allFailed = m_failedStreams >= m_streams;
    abortAll();
    // A number is only reported when the streams carried data until the end;
    // streams that all failed do not make a measurement, however many bytes
    // were handed to the socket before the error.
    if (m_bytes == 0 || allFailed) {
        const QString direction = phase == Download ? i18nc("@info speed test direction", "download") : i18nc("@info speed test direction", "upload");
        fail(m_lastError.isEmpty() ? i18n("No data was transferred to or from %1.", m_server.displayName())
                                   : i18nc("@info speed test failure: direction, server, reason",
                                           "The %1 test failed: %2 answered with an error (%3).",
                                           direction,
                                           m_server.displayName(),
                                           m_lastError));
        return;
    }
    const double value = phaseMbps(m_bytes, elapsed, m_bytesAtWarmup, m_warmupMs);
    if (phase == Download) {
        m_result.downloadMbps = value;
        startTransfer(Upload);
        return;
    }
    m_result.uploadMbps = value;
    setPhase(Idle);
    Q_EMIT finished(m_result);
}
