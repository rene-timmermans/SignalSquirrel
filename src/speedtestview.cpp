// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedtestview.h"
#include "configsync.h"
#include "flowlayout.h"
#include "wifitypes.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
QString number(double value, int decimals)
{
    return std::isnan(value) ? u"–"_s : QLocale().toString(value, 'f', decimals);
}

// A speed with its unit: one decimal below 100 Mbit/s, none up to 1000, Gbit/s above.
struct Speed {
    QString value;
    QString unit;
};
Speed speed(double mbps)
{
    // Decide on the rounded value, or 999.96 would show as "1.000 Mbps".
    if (!std::isnan(mbps) && mbps >= 999.5) {
        return {number(mbps / 1000, 2), i18nc("@label unit", "Gbps")};
    }
    return {number(mbps, !std::isnan(mbps) && mbps < 99.95 ? 1 : 0), i18nc("@label unit", "Mbps")};
}

double toDouble(const QJsonValue &v)
{
    return v.isDouble() ? v.toDouble() : NAN;
}

// A stored value within [low, high], NaN otherwise. The state file is not
// trusted: out of range values would reach integer conversions.
double inRange(const QJsonValue &v, double low, double high)
{
    const double d = toDouble(v);
    return std::isfinite(d) && d >= low && d <= high ? d : NAN;
}

QString limited(const QJsonValue &v)
{
    return v.toString().left(256);
}

QJsonValue fromDouble(double value)
{
    return std::isnan(value) ? QJsonValue() : QJsonValue(value);
}
}

// A ring that fills with the progress of the current phase, the live value
// in the middle.
class SpeedGauge : public QWidget
{
public:
    explicit SpeedGauge(QWidget *parent)
        : QWidget(parent)
    {
        set(u"–"_s, QString(), QString(), 0);
    }

    void set(const QString &value, const QString &unit, const QString &caption, double fraction)
    {
        m_value = value;
        m_unit = unit;
        m_caption = caption;
        m_fraction = std::clamp(fraction, 0.0, 1.0);
        // The ring is drawn; a screen reader reads the same values.
        const QString text = caption.isEmpty() ? i18nc("@info:accessible speed gauge", "No measurement yet")
                                               : i18nc("@info:accessible gauge: value, unit, what is measured", "%1 %2, %3", value, unit, caption);
        if (accessibleDescription() != text) {
            setAccessibleDescription(text);
        }
        update();
    }

    QSize sizeHint() const override
    {
        return {240, 240};
    }
    QSize minimumSizeHint() const override
    {
        return {170, 170};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double side = std::min(width(), height()) - 16;
        const double thickness = side * 0.09;
        const QRectF ring(QPointF((width() - side) / 2 + thickness / 2, (height() - side) / 2 + thickness / 2), QSizeF(side - thickness, side - thickness));
        QColor track = palette().color(QPalette::Text);
        track.setAlphaF(0.1f);
        p.setPen(QPen(track, thickness, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(ring, 0, 360 * 16);
        if (m_fraction > 0) {
            QConicalGradient gradient(ring.center(), 90);
            gradient.setColorAt(0, QColor(0x1a, 0xbc, 0x9c));
            gradient.setColorAt(1, QColor(0x3d, 0xae, 0xe9));
            p.setPen(QPen(QBrush(gradient), thickness, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(ring, 90 * 16, -int(m_fraction * 360 * 16));
        }

        QFont big = font();
        big.setPointSizeF(font().pointSizeF() * side / 90.0);
        big.setBold(true);
        const QFontMetrics bigFm(big);
        const QFontMetrics fm(font());
        const double total = bigFm.height() + fm.height() * 2;
        double y = ring.center().y() - total / 2;
        p.setPen(palette().color(QPalette::Text));
        p.setFont(big);
        p.drawText(QRectF(ring.left(), y, ring.width(), bigFm.height()), Qt::AlignCenter, m_value);
        y += bigFm.height();
        QFont unitFont = font();
        unitFont.setBold(true);
        p.setFont(unitFont);
        p.drawText(QRectF(ring.left(), y, ring.width(), fm.height()), Qt::AlignCenter, m_unit);
        y += fm.height();
        p.setFont(font());
        QColor dim = palette().color(QPalette::Text);
        dim.setAlphaF(0.65f);
        p.setPen(dim);
        p.drawText(QRectF(ring.left(), y, ring.width(), fm.height()), Qt::AlignCenter, m_caption);
    }

private:
    QString m_value = u"–"_s;
    QString m_unit;
    QString m_caption;
    double m_fraction = 0;
};

namespace
{
// Prefers its maximum width, so a flow layout gives it the full width when
// there is room and less only in a narrow window.
class AddressEdit : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;
    QSize sizeHint() const override
    {
        return {maximumWidth(), QLineEdit::sizeHint().height()};
    }
};

// A big value with its caption beneath.
QLabel *makeTile(QWidget *parent, QLayout *row)
{
    auto *frame = new QFrame(parent);
    frame->setFrameShape(QFrame::StyledPanel);
    auto *layout = new QVBoxLayout(frame);
    auto *label = new QLabel(frame);
    label->setTextFormat(Qt::RichText);
    label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    label->setMinimumWidth(130);
    layout->addWidget(label);
    row->addWidget(frame);
    return label;
}

QString tileText(const QString &value, const QString &unit, const QString &caption)
{
    return u"<span style=\"font-size:x-large; font-weight:bold; color:#2980b9\">%1</span> <b>%2</b><br/><span style=\"font-size:small\">%3</span>"_s.arg(
        value.toHtmlEscaped(),
        unit.toHtmlEscaped(),
        caption.toHtmlEscaped().toUpper());
}
}

SpeedTestView::SpeedTestView(QWidget *parent)
    : QWidget(parent)
    , m_test(new SpeedTest(this))
    , m_routes([] {
        return SpeedTest::defaultRouteInterfaces();
    })
    , m_clock([] {
        return QDateTime::currentMSecsSinceEpoch();
    })
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);

    // Server choice
    auto *row = new QHBoxLayout;
    auto *label = new QLabel(i18nc("@label:listbox", "Server:"), this);
    m_serverKind = new QComboBox(this);
    m_serverKind->setObjectName(u"speedServerKind"_s);
    m_serverKind->addItem(i18nc("@item:inlistbox speed test server", "Cloudflare (internet)"), int(SpeedTestServer::Cloudflare));
    m_serverKind->addItem(i18nc("@item:inlistbox speed test server", "Own LibreSpeed server"), int(SpeedTestServer::LibreSpeed));
    label->setBuddy(m_serverKind);
    m_serverUrl = new AddressEdit(this);
    m_serverUrl->setObjectName(u"speedServerUrl"_s);
    m_serverUrl->setPlaceholderText(i18nc("@info:placeholder", "http://server.lan/ (address of the LibreSpeed page)"));
    m_serverUrl->setClearButtonEnabled(true);
    m_start = new QPushButton(this);
    m_start->setObjectName(u"speedStart"_s);
    // The row looks the same for both server kinds: the server list keeps its
    // width next to the label, the address field has its own width, and Start
    // sits at the right with one size, so nothing jumps when the kind changes.
    // In a narrow window the address field gets narrower and then continues on
    // the next line, so the row never holds the window wide.
    m_serverKind->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_serverKind->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    const int charWidth = fontMetrics().averageCharWidth();
    m_serverUrl->setMinimumWidth(charWidth * UrlFieldMinChars);
    m_serverUrl->setMaximumWidth(charWidth * UrlFieldChars);
    // One width for Start, whatever it says: its longest text plus room.
    int startWidth = 0;
    for (const QString &text : {i18nc("@action:button", "Start Test"),
                                i18nc("@action:button", "Stop"),
                                i18nc("@action:button speed test may start again after minutes:seconds", "Start Test (%1)", u"88:88"_s)}) {
        m_start->setText(text);
        startWidth = std::max(startWidth, m_start->sizeHint().width());
    }
    m_start->setFixedWidth(startWidth + charWidth * StartButtonExtraChars);
    auto *choice = new FlowLayout(nullptr, row->spacing());
    choice->addGroup({label, m_serverKind});
    choice->addWidget(m_serverUrl);
    row->addLayout(choice, 1);
    row->addWidget(m_start, 0, Qt::AlignTop);
    layout->addLayout(row);

    m_notice = new QLabel(this);
    m_notice->setWordWrap(true);
    m_notice->setTextFormat(Qt::RichText);
    layout->addWidget(m_notice);

    // Gauge and results
    auto *middle = new QHBoxLayout;
    m_gauge = new SpeedGauge(this);
    m_gauge->setObjectName(u"speedGauge"_s);
    m_gauge->setAccessibleName(i18nc("@info:accessible", "Speed gauge"));
    middle->addWidget(m_gauge);
    auto *right = new QVBoxLayout;
    m_status = new QLabel(this);
    QFont statusFont = m_status->font();
    statusFont.setPointSizeF(statusFont.pointSizeF() * 1.4);
    statusFont.setBold(true);
    m_status->setFont(statusFont);
    right->addWidget(m_status);
    // The tiles continue below each other in a narrow window.
    auto *tiles = new FlowLayout;
    m_download = makeTile(this, tiles);
    m_upload = makeTile(this, tiles);
    m_ping = makeTile(this, tiles);
    right->addLayout(tiles);
    m_connection = new QLabel(this);
    m_connection->setTextFormat(Qt::PlainText);
    m_connection->setWordWrap(true);
    right->addWidget(m_connection);
    right->addStretch();
    middle->addLayout(right, 1);
    layout->addLayout(middle);

    // History
    auto *historyRow = new QHBoxLayout;
    auto *historyLabel = new QLabel(i18nc("@title:group", "Earlier results"), this);
    QFont bold = historyLabel->font();
    bold.setBold(true);
    historyLabel->setFont(bold);
    auto *clear = new QPushButton(QIcon::fromTheme(u"edit-clear-history"_s), i18nc("@action:button", "Clear History"), this);
    auto *exportButton = new QPushButton(QIcon::fromTheme(u"text-csv"_s), i18nc("@action:button", "Export as CSV…"), this);
    exportButton->setObjectName(u"speedExport"_s);
    connect(exportButton, &QPushButton::clicked, this, &SpeedTestView::exportRequested);
    historyRow->addWidget(historyLabel);
    historyRow->addStretch();
    // The buttons continue below each other in a narrow window.
    auto *historyButtons = new FlowLayout;
    historyButtons->addWidget(exportButton);
    historyButtons->addWidget(clear);
    historyRow->addLayout(historyButtons);
    layout->addLayout(historyRow);
    m_list = new QTreeWidget(this);
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setHeaderLabels({i18nc("@title:column", "Time"),
                             i18nc("@title:column", "Download"),
                             i18nc("@title:column", "Upload"),
                             i18nc("@title:column", "Ping"),
                             i18nc("@title:column", "Jitter"),
                             i18nc("@title:column", "SSID"),
                             i18nc("@title:column", "Channel"),
                             i18nc("@title:column", "Signal"),
                             i18nc("@title:column network interface", "Via"),
                             i18nc("@title:column", "Server")});
    m_list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    layout->addWidget(m_list, 1);

    // Settings
    const KConfigGroup group = KSharedConfig::openConfig()->group(u"SpeedTest"_s);
    m_serverKind->setCurrentIndex(std::max(0, m_serverKind->findData(group.readEntry("Server", int(SpeedTestServer::Cloudflare)))));
    m_serverUrl->setText(group.readEntry("LibreSpeedUrl", QString()));
    // A wait after 429 survives a restart of the application.
    KConfigGroup state = KSharedConfig::openStateConfig()->group(u"SpeedTest"_s);
    m_waitKey = state.readEntry("WaitServer", QString());
    if (const QUrl old(m_waitKey); !old.userInfo().isEmpty()) {
        // Up to 1.1.0 the password of the address was stored here too.
        m_waitKey = old.toString(QUrl::RemoveUserInfo);
        state.writeEntry("WaitServer", m_waitKey);
    }
    m_waitUntil = state.readEntry("WaitUntil", qint64(0));
    m_countdown = new QTimer(this);
    m_countdown->setObjectName(u"speedCountdown"_s);
    m_countdown->setInterval(1000);
    connect(m_countdown, &QTimer::timeout, this, &SpeedTestView::updateControls);

    connect(m_serverKind, &QComboBox::currentIndexChanged, this, [this] {
        saveSettings();
        updateControls();
        updateRouteWarning();
    });
    connect(m_serverUrl, &QLineEdit::editingFinished, this, &SpeedTestView::saveSettings);
    connect(m_serverUrl, &QLineEdit::textChanged, this, &SpeedTestView::updateControls);
    connect(m_serverUrl, &QLineEdit::textChanged, this, &SpeedTestView::updateRouteWarning);
    connect(m_start, &QPushButton::clicked, this, [this] {
        if (m_test->isRunning()) {
            m_test->cancel();
        } else {
            startTest();
        }
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        m_history.clear();
        m_list->clear();
        saveHistory();
        updateRouteWarning();
    });
    connect(m_test, &SpeedTest::phaseChanged, this, [this](SpeedTest::Phase phase) {
        updateControls();
        if (phase == SpeedTest::Idle) {
            updateRouteWarning(); // back to the default route
        }
        if (phase == SpeedTest::Idle && m_status->property("finished").toBool() == false) {
            m_status->setText(i18nc("@info:status speed test", "Stopped"));
            m_gauge->set(u"–"_s, QString(), QString(), 0);
        }
    });
    connect(m_test, &SpeedTest::routeResolved, this, [this](const QString &iface) {
        m_resolvedRoute = iface;
        updateRouteWarning();
    });
    connect(m_test, &SpeedTest::progress, this, &SpeedTestView::onProgress);
    connect(m_test, &SpeedTest::finished, this, &SpeedTestView::onFinished);
    connect(m_test, &SpeedTest::failed, this, &SpeedTestView::onFailed);
    connect(m_test, &SpeedTest::rateLimited, this, &SpeedTestView::onRateLimited);

    m_download->setText(tileText(u"–"_s, i18nc("@label unit", "Mbps"), i18nc("@label speed test result", "Download")));
    m_upload->setText(tileText(u"–"_s, i18nc("@label unit", "Mbps"), i18nc("@label speed test result", "Upload")));
    m_ping->setText(tileText(u"–"_s, i18nc("@label unit", "ms"), i18nc("@label speed test result", "Ping")));
    m_status->setText(i18nc("@info:status speed test", "Ready"));
    loadHistory();
    updateControls();
}

QString SpeedTestView::speedText(double mbps)
{
    const Speed s = speed(mbps);
    return i18nc("@item speed: value, unit", "%1 %2", s.value, s.unit);
}

void SpeedTestView::setContextProvider(const std::function<SpeedTestResult()> &provider)
{
    m_context = provider;
}

void SpeedTestView::setRouteProvider(const std::function<QStringList()> &provider)
{
    m_routes = provider;
    updateRouteWarning();
}

void SpeedTestView::setClock(const std::function<qint64()> &clock)
{
    m_clock = clock;
    updateControls();
    updateRouteWarning();
}

QString SpeedTestView::serverKey(const SpeedTestServer &server)
{
    // Stored in the state file after 429: without a user name and password.
    return server.kind == SpeedTestServer::Cloudflare ? u"cloudflare"_s : server.base.toString(QUrl::RemoveUserInfo);
}

QString SpeedTestView::chosenServerKey() const
{
    QString error;
    const SpeedTestServer server = chosenServer(&error);
    return error.isEmpty() ? serverKey(server) : QString();
}

qint64 SpeedTestView::waitRemainingMs() const
{
    if (m_waitKey.isEmpty() || m_waitKey != chosenServerKey()) {
        return 0;
    }
    // Never longer than the longest wait a server can ask for, also when
    // the clock was set back.
    return std::clamp<qint64>(m_waitUntil - m_clock(), 0, SpeedTest::MaxRetryAfterMs);
}

int SpeedTestView::recentCloudflareTests() const
{
    const QString cloudflare = SpeedTestServer::cloudflare().displayName();
    const qint64 now = m_clock();
    return int(std::count_if(m_history.cbegin(), m_history.cend(), [&](const SpeedTestResult &r) {
        return r.server == cloudflare && r.timestampMs <= now && now - r.timestampMs < HourMs;
    }));
}

QString SpeedTestView::credentialsWarning()
{
    return i18n(
        "This address contains a user name or password. SignalSquirrel keeps it unprotected in its settings file. Better leave it out, or use an account "
        "that is only for this server.");
}

QString SpeedTestView::surveyTip()
{
    return i18n(
        "Measures download, upload and ping to the nearest Cloudflare server (speed.cloudflare.com). Cloudflare sees your IP address. The test only runs "
        "when you click Start and transfers at most about 300 megabytes. For a test at every spot of a site survey, use your own LibreSpeed server: "
        "it measures only the Wi-Fi and has no limit.");
}

QString SpeedTestView::manyTestsWarning(int tests)
{
    return i18np(
        "You ran %1 Cloudflare test in the last hour. Cloudflare blocks an address that tests a lot, for up to an hour; for more tests, use your own "
        "LibreSpeed server.",
        "You ran %1 Cloudflare tests in the last hour. Cloudflare blocks an address that tests a lot, for up to an hour; for more tests, use your own "
        "LibreSpeed server.",
        tests);
}

void SpeedTestView::onRateLimited(qint64 retryAfterMs)
{
    m_waitKey = m_runningKey;
    m_waitUntil = m_clock() + retryAfterMs;
    KConfigGroup group = KSharedConfig::openStateConfig()->group(u"SpeedTest"_s);
    group.writeEntry("WaitServer", m_waitKey);
    group.writeEntry("WaitUntil", m_waitUntil);
    writeConfigNow(group);
}

SpeedTest *SpeedTestView::speedTest() const
{
    return m_test;
}

QTreeWidget *SpeedTestView::historyList() const
{
    return m_list;
}

QByteArray SpeedTestView::historyCsv(const QList<SpeedTestResult> &history)
{
    const auto number = [](double value, int decimals) {
        return std::isnan(value) ? QString() : QString::number(value, 'f', decimals);
    };
    QString out = u"time,server,download_mbps,upload_mbps,ping_ms,jitter_ms,interface,ssid,bssid,channel,signal_dbm,via\n"_s;
    for (const auto &r : history) {
        const QDateTime time = QDateTime::fromMSecsSinceEpoch(r.timestampMs);
        out += QStringList{time.toOffsetFromUtc(time.offsetFromUtc()).toString(Qt::ISODate),
                           csvField(r.server),
                           number(r.downloadMbps, 2),
                           number(r.uploadMbps, 2),
                           number(r.pingMs, 1),
                           number(r.jitterMs, 1),
                           csvField(r.interfaceName),
                           csvField(r.ssid),
                           csvField(r.bssid),
                           r.channel > 0 ? QString::number(r.channel) : QString(),
                           number(r.signalDbm, 0),
                           csvField(r.routeInterface)}
                   .join(u',')
            + u'\n';
    }
    return out.toUtf8();
}

QList<SpeedTestResult> SpeedTestView::history() const
{
    return m_history;
}

void SpeedTestView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    updateRouteWarning();
}

SpeedTestServer SpeedTestView::chosenServer(QString *error) const
{
    if (m_serverKind->currentData().toInt() == SpeedTestServer::Cloudflare) {
        return SpeedTestServer::cloudflare();
    }
    const QUrl url = QUrl::fromUserInput(m_serverUrl->text().trimmed());
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != u"http"_s && url.scheme() != u"https"_s)) {
        *error = i18n("Enter the address of your LibreSpeed server, for example http://speedtest.lan/.");
        return {};
    }
    return SpeedTestServer::libreSpeed(url);
}

void SpeedTestView::updateControls()
{
    const bool running = m_test->isRunning();
    const bool own = m_serverKind->currentData().toInt() == SpeedTestServer::LibreSpeed;
    m_serverKind->setEnabled(!running);
    m_serverUrl->setVisible(own);
    m_serverUrl->setEnabled(!running);
    const qint64 wait = running ? 0 : waitRemainingMs();
    if (running) {
        m_start->setText(i18nc("@action:button", "Stop"));
    } else if (wait > 0) {
        // Rounded up: the button may only say 0:00 when the wait is over.
        const qint64 seconds = (wait + 999) / 1000;
        const QString left = u"%1:%2"_s.arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
        m_start->setText(i18nc("@action:button speed test may start again after minutes:seconds", "Start Test (%1)", left));
    } else {
        m_start->setText(i18nc("@action:button", "Start Test"));
    }
    m_start->setToolTip(wait > 0 ? i18nc("@info:tooltip", "The server asked to wait before the next test.") : QString());
    m_start->setIcon(QIcon::fromTheme(running ? u"media-playback-stop"_s : u"media-playback-start"_s));
    m_start->setEnabled(running || (wait == 0 && (!own || !m_serverUrl->text().trimmed().isEmpty())));
    if (wait > 0 && !m_countdown->isActive()) {
        m_countdown->start();
    } else if (wait == 0 && m_countdown->isActive()) {
        m_countdown->stop();
    }
}

// Without a choice of interface, the test uses the default route. Say so when
// that is not the Wi-Fi adapter, or the result describes another link.
void SpeedTestView::updateRouteWarning()
{
    QStringList parts;
    if (m_serverKind->currentData().toInt() == SpeedTestServer::Cloudflare) {
        parts << surveyTip();
        const int recent = recentCloudflareTests();
        if (recent >= ManyCloudflareTests) {
            parts << u"<b>%1</b>"_s.arg(manyTestsWarning(recent).toHtmlEscaped());
        }
    } else {
        parts << i18n("Measures against your own LibreSpeed server. A server on your own network measures the Wi-Fi link without the internet connection.");
        if (!QUrl::fromUserInput(m_serverUrl->text().trimmed()).userInfo().isEmpty()) {
            parts << u"<b>%1</b>"_s.arg(credentialsWarning().toHtmlEscaped());
        }
    }
    const QString wifi = m_context ? m_context().interfaceName : QString();
    // While a test runs the route to its server is known; before, the
    // default route is the best guess for Cloudflare.
    const bool resolved = m_test->isRunning() && !m_resolvedRoute.isEmpty();
    const QString route = resolved ? m_resolvedRoute : (m_routes ? m_routes().value(0) : QString());
    const bool relevant = resolved || m_serverKind->currentData().toInt() == SpeedTestServer::Cloudflare;
    if (relevant && !wifi.isEmpty() && !route.isEmpty() && route != wifi) {
        parts << u"<b>%1</b>"_s.arg(
            i18n("Internet traffic goes via %1, not via the Wi-Fi adapter %2: the test measures that connection. Unplug the cable or disconnect %1 to measure "
                 "Wi-Fi.",
                 interfaceLabel(route).toHtmlEscaped(),
                 interfaceLabel(wifi).toHtmlEscaped()));
    }
    m_notice->setText(parts.join(u"<br/>"_s));
}

void SpeedTestView::startTest()
{
    if (m_test->isRunning() || waitRemainingMs() > 0) {
        return;
    }
    QString error;
    const SpeedTestServer server = chosenServer(&error);
    if (!error.isEmpty()) {
        onFailed(error);
        return;
    }
    m_runningKey = serverKey(server);
    saveSettings();
    updateRouteWarning();
    SpeedTestResult context = m_context ? m_context() : SpeedTestResult{};
    if (m_routes) {
        context.routeInterface = m_routes().value(0);
    }
    if (context.routeInterface.isEmpty()) {
        context.routeInterface = u"?"_s; // keeps SpeedTest from reading the routes itself
    }
    m_resolvedRoute.clear();
    QString line;
    if (!context.ssid.isEmpty()) {
        line = i18nc("@info speed test connection: SSID, BSSID, channel, signal",
                     "Connected to %1 (%2), channel %3, %4 dBm",
                     context.ssid,
                     context.bssid,
                     context.channel,
                     std::isnan(context.signalDbm) ? u"?"_s : QString::number(boundedRound(context.signalDbm)));
    } else {
        line = i18n("Not connected to a Wi-Fi network.");
    }
    m_connection->setText(line);
    m_status->setProperty("finished", false);
    m_status->setText(i18nc("@info:status speed test", "Measuring ping…"));
    m_download->setText(tileText(u"–"_s, i18nc("@label unit", "Mbps"), i18nc("@label speed test result", "Download")));
    m_upload->setText(tileText(u"–"_s, i18nc("@label unit", "Mbps"), i18nc("@label speed test result", "Upload")));
    m_ping->setText(tileText(u"–"_s, i18nc("@label unit", "ms"), i18nc("@label speed test result", "Ping")));
    m_gauge->set(u"–"_s, i18nc("@label unit", "ms"), i18nc("@label speed test phase", "ping"), 0);
    m_test->start(server, context);
}

void SpeedTestView::onProgress(SpeedTest::Phase phase, double value, double fraction)
{
    switch (phase) {
    case SpeedTest::Ping:
        m_status->setText(i18nc("@info:status speed test", "Measuring ping…"));
        m_gauge->set(number(value, 0), i18nc("@label unit", "ms"), i18nc("@label speed test phase", "ping"), fraction);
        m_ping->setText(tileText(number(value, 0), i18nc("@label unit", "ms"), i18nc("@label speed test result", "Ping")));
        break;
    case SpeedTest::Download:
        m_status->setText(i18nc("@info:status speed test", "Measuring download…"));
        m_gauge->set(speed(value).value, speed(value).unit, i18nc("@label speed test phase", "down"), fraction);
        m_download->setText(tileText(speed(value).value, speed(value).unit, i18nc("@label speed test result", "Download")));
        break;
    case SpeedTest::Upload:
        m_status->setText(i18nc("@info:status speed test", "Measuring upload…"));
        m_gauge->set(speed(value).value, speed(value).unit, i18nc("@label speed test phase", "up"), fraction);
        m_upload->setText(tileText(speed(value).value, speed(value).unit, i18nc("@label speed test result", "Upload")));
        break;
    case SpeedTest::Idle:
        break;
    }
}

void SpeedTestView::onFinished(const SpeedTestResult &result)
{
    m_status->setProperty("finished", true);
    m_status->setText(i18nc("@info:status speed test", "Speed test completed"));
    m_gauge->set(speed(result.downloadMbps).value, speed(result.downloadMbps).unit, i18nc("@label speed test phase", "down"), 1);
    m_download->setText(tileText(speed(result.downloadMbps).value, speed(result.downloadMbps).unit, i18nc("@label speed test result", "Download")));
    m_upload->setText(tileText(speed(result.uploadMbps).value, speed(result.uploadMbps).unit, i18nc("@label speed test result", "Upload")));
    m_ping->setText(tileText(number(result.pingMs, 0),
                             i18nc("@label unit", "ms"),
                             i18nc("@label speed test result with jitter", "Ping (jitter %1 ms)", number(result.jitterMs, 1))));
    m_history.prepend(result);
    while (m_history.size() > MaxHistory) {
        m_history.removeLast();
    }
    addToList(result, true);
    while (m_list->topLevelItemCount() > MaxHistory) {
        delete m_list->takeTopLevelItem(m_list->topLevelItemCount() - 1);
    }
    saveHistory();
    updateRouteWarning(); // the count of recent Cloudflare tests
}

void SpeedTestView::onFailed(const QString &message)
{
    m_status->setProperty("finished", true);
    m_status->setText(i18nc("@info:status speed test", "Speed test failed"));
    const qint64 wait = waitRemainingMs();
    if (wait > 0 && m_waitKey == m_runningKey) {
        const QDateTime again = QDateTime::fromMSecsSinceEpoch(m_waitUntil);
        m_connection->setText(i18nc("@info error, then the time from which a new test may start",
                                    "%1. You can test this server again from %2.",
                                    message,
                                    QLocale().toString(again.time(), QLocale::ShortFormat)));
    } else {
        m_connection->setText(message);
    }
    m_gauge->set(u"–"_s, QString(), QString(), 0);
    updateControls();
}

void SpeedTestView::addToList(const SpeedTestResult &r, bool atTop)
{
    auto *item = new QTreeWidgetItem;
    item->setText(0, QLocale().toString(QDateTime::fromMSecsSinceEpoch(r.timestampMs), QLocale::ShortFormat));
    item->setText(1, speedText(r.downloadMbps));
    item->setText(2, speedText(r.uploadMbps));
    item->setText(3, i18nc("@item milliseconds", "%1 ms", number(r.pingMs, 0)));
    item->setText(4, i18nc("@item milliseconds", "%1 ms", number(r.jitterMs, 1)));
    item->setText(5, r.ssid.isEmpty() ? u"–"_s : r.ssid);
    item->setToolTip(5, r.bssid);
    item->setText(6, r.channel > 0 ? QString::number(r.channel) : u"–"_s);
    item->setText(7, std::isnan(r.signalDbm) ? u"–"_s : i18n("%1 dBm", boundedRound(r.signalDbm)));
    item->setText(8, r.routeInterface == u"?"_s ? u"–"_s : interfaceLabel(r.routeInterface));
    item->setText(9, r.server);
    for (int c = 1; c <= 4; ++c) {
        item->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
    }
    if (atTop) {
        m_list->insertTopLevelItem(0, item);
    } else {
        m_list->addTopLevelItem(item);
    }
}

void SpeedTestView::loadHistory()
{
    const KConfigGroup group = KSharedConfig::openStateConfig()->group(u"SpeedTest"_s);
    const QJsonArray array = QJsonDocument::fromJson(group.readEntry("History", QByteArray())).array();
    for (const auto &v : array) {
        const QJsonObject o = v.toObject();
        SpeedTestResult r;
        // 2000-01-01 up to 2100-01-01; anything else is not a result of ours.
        const double time = inRange(o.value(u"time"_s), 946684800000.0, 4102444800000.0);
        if (std::isnan(time)) {
            continue;
        }
        r.timestampMs = qint64(time);
        r.server = limited(o.value(u"server"_s));
        r.downloadMbps = inRange(o.value(u"down"_s), 0, 1e6);
        r.uploadMbps = inRange(o.value(u"up"_s), 0, 1e6);
        r.pingMs = inRange(o.value(u"ping"_s), 0, 1e6);
        r.jitterMs = inRange(o.value(u"jitter"_s), 0, 1e6);
        r.interfaceName = limited(o.value(u"iface"_s));
        r.ssid = limited(o.value(u"ssid"_s));
        r.bssid = limited(o.value(u"bssid"_s));
        const double channel = inRange(o.value(u"channel"_s), 0, 233);
        r.channel = std::isnan(channel) ? 0 : int(channel);
        r.signalDbm = inRange(o.value(u"signal"_s), -150, 30);
        r.routeInterface = limited(o.value(u"route"_s));
        if (m_history.size() < MaxHistory) {
            m_history << r;
            addToList(r, false);
        }
    }
}

void SpeedTestView::saveHistory() const
{
    QJsonArray array;
    for (const auto &r : m_history) {
        array.append(QJsonObject{
            {u"time"_s, double(r.timestampMs)},
            {u"server"_s, r.server},
            {u"down"_s, fromDouble(r.downloadMbps)},
            {u"up"_s, fromDouble(r.uploadMbps)},
            {u"ping"_s, fromDouble(r.pingMs)},
            {u"jitter"_s, fromDouble(r.jitterMs)},
            {u"iface"_s, r.interfaceName},
            {u"ssid"_s, r.ssid},
            {u"bssid"_s, r.bssid},
            {u"channel"_s, r.channel},
            {u"signal"_s, fromDouble(r.signalDbm)},
            {u"route"_s, r.routeInterface},
        });
    }
    KConfigGroup group = KSharedConfig::openStateConfig()->group(u"SpeedTest"_s);
    group.writeEntry("History", QJsonDocument(array).toJson(QJsonDocument::Compact));
    writeConfigNow(group);
}

void SpeedTestView::saveSettings() const
{
    KConfigGroup group = KSharedConfig::openConfig()->group(u"SpeedTest"_s);
    group.writeEntry("Server", m_serverKind->currentData().toInt());
    group.writeEntry("LibreSpeedUrl", m_serverUrl->text().trimmed());
}
