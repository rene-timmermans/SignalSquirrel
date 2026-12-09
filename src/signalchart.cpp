// SPDX-License-Identifier: GPL-3.0-or-later
#include "signalchart.h"
#include "heatmap.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr double MinDbm = -95;
constexpr double MaxDbm = -30;
}

SignalChart::SignalChart(const RoamingMonitor *monitor, QWidget *parent)
    : QWidget(parent)
    , m_monitor(monitor)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    connect(monitor, &RoamingMonitor::sampleAdded, this, qOverload<>(&QWidget::update));
    connect(monitor, &RoamingMonitor::cleared, this, qOverload<>(&QWidget::update));
    connect(monitor, &RoamingMonitor::sampleAdded, this, &SignalChart::updateAccessible);
    connect(monitor, &RoamingMonitor::cleared, this, &SignalChart::updateAccessible);
    setAccessibleName(i18nc("@info:accessible", "Signal of the connection over time"));
    updateAccessible();
}

QString SignalChart::accessibleSummary() const
{
    const auto &samples = m_monitor->samples();
    double low = NAN;
    double high = NAN;
    double latest = NAN;
    const qint64 last = samples.isEmpty() ? 0 : samples.constLast().timestampMs;
    for (const auto &s : samples) {
        if (std::isnan(s.signalDbm) || s.timestampMs < last - qint64(m_windowSeconds) * 1000) {
            continue;
        }
        low = std::isnan(low) ? s.signalDbm : std::min(low, s.signalDbm);
        high = std::isnan(high) ? s.signalDbm : std::max(high, s.signalDbm);
        latest = s.signalDbm;
    }
    if (std::isnan(latest)) {
        return i18nc("@info:accessible", "No signal measured yet.");
    }
    return i18nc("@info:accessible latest signal, lowest, highest, roams",
                 "Now %1 dBm; between %2 and %3 dBm in the chosen time. Roams so far: %4.",
                 qRound(latest),
                 qRound(low),
                 qRound(high),
                 int(m_monitor->roams().size()));
}

void SignalChart::updateAccessible()
{
    const QString text = accessibleSummary();
    if (accessibleDescription() != text) {
        setAccessibleDescription(text);
    }
}

void SignalChart::setWindowSeconds(int seconds)
{
    m_windowSeconds = seconds;
    updateAccessible();
    update();
}

int SignalChart::windowSeconds() const
{
    return m_windowSeconds;
}

QSize SignalChart::sizeHint() const
{
    return {600, 220};
}

QSize SignalChart::minimumSizeHint() const
{
    return {240, 140};
}

void SignalChart::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    p.fillRect(rect(), pal.color(QPalette::Base));

    const QFontMetrics fm(font());
    const int left = fm.horizontalAdvance(u"-100 dBm"_s) + 8;
    const QRectF plot(left, fm.height() / 2.0 + 4, width() - left - 8, height() - fm.height() * 2 - 8);
    if (plot.width() < 20 || plot.height() < 20) {
        return;
    }

    auto yFor = [&](double dbm) {
        const double t = (std::clamp(dbm, MinDbm, MaxDbm) - MinDbm) / (MaxDbm - MinDbm);
        return plot.bottom() - t * plot.height();
    };
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 start = now - qint64(m_windowSeconds) * 1000;
    auto xFor = [&](qint64 t) {
        return plot.left() + plot.width() * double(t - start) / double(now - start);
    };

    // Threshold bands
    const struct {
        double from;
        double to;
        double value;
    } bands[] = {{MinDbm, -80, -85}, {-80, -70, -75}, {-70, -67, -68}, {-67, MaxDbm, -55}};
    for (const auto &b : bands) {
        QColor c = Heatmap::colorFor(b.value, Heatmap::Metric::StrongestSignal);
        c.setAlphaF(0.10f);
        p.fillRect(QRectF(plot.left(), yFor(b.to), plot.width(), yFor(b.from) - yFor(b.to)), c);
    }

    // Grid and axis labels
    QColor grid = pal.color(QPalette::Text);
    grid.setAlphaF(0.15f);
    p.setPen(QPen(grid, 1));
    QColor textColor = pal.color(QPalette::Text);
    textColor.setAlphaF(0.7f);
    for (int dbm = -90; dbm <= -30; dbm += 10) {
        const double y = yFor(dbm);
        p.setPen(QPen(grid, 1));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(textColor);
        const QString label = i18nc("@label axis", "%1 dBm", dbm);
        p.drawText(QRectF(0, y - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, label);
    }
    const int step = m_windowSeconds <= 120 ? 30 : (m_windowSeconds <= 600 ? 60 : 300);
    for (int s = 0; s <= m_windowSeconds; s += step) {
        const double x = xFor(now - qint64(s) * 1000);
        p.setPen(QPen(grid, 1));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(textColor);
        const QString label = s == 0 ? i18nc("@label axis", "now") : i18nc("@label axis seconds ago", "-%1 s", s);
        const double w = fm.horizontalAdvance(label) + 4;
        const double lx = std::min(x - w / 2, double(width()) - w - 2);
        p.drawText(QRectF(lx, plot.bottom() + 2, w, fm.height()), Qt::AlignHCenter | Qt::AlignTop, label);
    }

    // Data stays inside the plot: a sample timestamped slightly in the future
    // or a clamped value must not paint over the axis labels.
    p.save();
    p.setClipRect(plot);

    // Roam markers
    const auto &roams = m_monitor->roams();
    for (const auto &r : roams) {
        if (r.timestampMs < start) {
            continue;
        }
        const double x = xFor(r.timestampMs);
        QColor c = r.success ? (r.hardRoam ? QColor(0xf6, 0x74, 0x00) : pal.color(QPalette::Highlight)) : QColor(0xda, 0x44, 0x53);
        p.setPen(QPen(c, 1.5, Qt::DashLine));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
    }

    // Signal line; segments are broken when the BSSID changes or the link drops.
    const auto &samples = m_monitor->samples();
    QPainterPath path;
    bool penDown = false;
    QString lastBssid;
    for (const auto &s : samples) {
        if (s.timestampMs < start) {
            continue;
        }
        if (std::isnan(s.signalDbm) || s.bssid != lastBssid) {
            penDown = false;
        }
        lastBssid = s.bssid;
        if (std::isnan(s.signalDbm)) {
            continue;
        }
        const QPointF pt(xFor(s.timestampMs), yFor(s.signalDbm));
        if (penDown) {
            path.lineTo(pt);
        } else {
            path.moveTo(pt);
            penDown = true;
        }
    }
    p.setPen(QPen(pal.color(QPalette::Highlight), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.restore();

    QColor frame = pal.color(QPalette::Text);
    frame.setAlphaF(0.3f);
    p.setPen(QPen(frame, 1));
    p.drawRect(plot);
}
