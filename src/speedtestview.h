// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "speedtest.h"

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;
class QTreeWidget;
class SpeedGauge;

// The Speed Test page: a gauge while the test runs, the three results, and
// the earlier results with the Wi-Fi connection they were measured on.
class SpeedTestView : public QWidget
{
    Q_OBJECT
public:
    explicit SpeedTestView(QWidget *parent = nullptr);

    // Describes the Wi-Fi connection when a test starts (interface, SSID, ...).
    void setContextProvider(const std::function<SpeedTestResult()> &provider);
    // Interfaces with a default route, best first; replaceable for tests.
    void setRouteProvider(const std::function<QStringList()> &provider);
    // Milliseconds since the epoch; replaceable for tests.
    void setClock(const std::function<qint64()> &clock);

    SpeedTest *speedTest() const;
    QTreeWidget *historyList() const;
    QList<SpeedTestResult> history() const;
    // The history as CSV, newest first, the same columns as the list; text
    // fields go through csvField().
    static QByteArray historyCsv(const QList<SpeedTestResult> &history);

    // Starts with the server chosen on the page.
    void startTest();

    static constexpr int MaxHistory = 100;
    // Widths of the server row, in average characters of the current font.
    static constexpr int UrlFieldChars = 52;
    static constexpr int UrlFieldMinChars = 16;
    // Room beside the longest text of Start.
    static constexpr int StartButtonExtraChars = 6;
    // From this many Cloudflare tests in the last hour the page warns that
    // Cloudflare may block the address (it did after about 5 GB in an hour).
    static constexpr int ManyCloudflareTests = 5;
    static constexpr qint64 HourMs = qint64(60) * 60 * 1000;

    // Time left before the chosen server may be tested again after it
    // answered 429; 0 when it may be tested now.
    qint64 waitRemainingMs() const;
    // Cloudflare tests in the history from the last hour.
    int recentCloudflareTests() const;
    // The page texts about Cloudflare's limit.
    static QString surveyTip();
    static QString manyTestsWarning(int tests);
    // Shown when the server address holds a user name or password.
    static QString credentialsWarning();

    // "93.4 Mbps", "940 Mbps", "1.20 Gbps": rounded first, then the unit.
    static QString speedText(double mbps);

protected:
    void showEvent(QShowEvent *event) override;

Q_SIGNALS:
    // The export button; the window asks for a file name.
    void exportRequested();

private:
    SpeedTestServer chosenServer(QString *error) const;
    void updateControls();
    void updateRouteWarning();
    void onProgress(SpeedTest::Phase phase, double value, double fraction);
    void onFinished(const SpeedTestResult &result);
    void onFailed(const QString &message);
    void addToList(const SpeedTestResult &result, bool atTop);
    void loadHistory();
    void saveHistory() const;
    void saveSettings() const;
    // Identifies a server for the wait after a 429.
    static QString serverKey(const SpeedTestServer &server);
    QString chosenServerKey() const;
    void onRateLimited(qint64 retryAfterMs);

    SpeedTest *m_test;
    std::function<SpeedTestResult()> m_context;
    std::function<QStringList()> m_routes;
    QList<SpeedTestResult> m_history;
    QString m_resolvedRoute; // interface the test traffic actually uses
    std::function<qint64()> m_clock;
    QString m_runningKey; // server of the running test
    QString m_waitKey; // server that answered 429 ...
    qint64 m_waitUntil = 0; // ... and until when to wait, ms since the epoch
    QTimer *m_countdown = nullptr;

    QComboBox *m_serverKind;
    QLineEdit *m_serverUrl;
    QPushButton *m_start;
    QLabel *m_notice;
    QLabel *m_connection;
    SpeedGauge *m_gauge;
    QLabel *m_download;
    QLabel *m_upload;
    QLabel *m_ping;
    QLabel *m_status;
    QTreeWidget *m_list;
};
