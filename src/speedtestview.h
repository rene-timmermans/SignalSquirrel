// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "speedtest.h"

#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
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

    SpeedTest *speedTest() const;
    QTreeWidget *historyList() const;
    QList<SpeedTestResult> history() const;

    // Starts with the server chosen on the page.
    void startTest();

    static constexpr int MaxHistory = 100;
    // Widths of the server row, in average characters of the current font.
    static constexpr int UrlFieldChars = 52;
    static constexpr int StartButtonChars = 38;

    // "93.4 Mbps", "940 Mbps", "1.20 Gbps": rounded first, then the unit.
    static QString speedText(double mbps);

protected:
    void showEvent(QShowEvent *event) override;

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

    SpeedTest *m_test;
    std::function<SpeedTestResult()> m_context;
    std::function<QStringList()> m_routes;
    QList<SpeedTestResult> m_history;
    QString m_resolvedRoute; // interface the test traffic actually uses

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
