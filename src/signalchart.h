// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "roamingmonitor.h"

#include <QWidget>

// Live link signal over time, with roam markers and coloured threshold bands.
class SignalChart : public QWidget
{
    Q_OBJECT
public:
    explicit SignalChart(const RoamingMonitor *monitor, QWidget *parent = nullptr);

    void setWindowSeconds(int seconds);
    int windowSeconds() const;
    // What a screen reader says: the latest signal, its range in the window
    // and the number of roams.
    QString accessibleSummary() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void updateAccessible();
    const RoamingMonitor *m_monitor;
    int m_windowSeconds = 300;
};
