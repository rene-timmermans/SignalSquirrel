// SPDX-License-Identifier: GPL-3.0-or-later
#include "timegraph.h"
#include "channelgraph.h"

#include <KLocalizedString>

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QToolTip>

#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr double FloorDbm = -100;
constexpr double TopDbm = -20;
constexpr int LegendSwatch = 22;
}

TimeGraph::TimeGraph(const SignalHistory *history, QWidget *parent)
    : QWidget(parent)
    , m_history(history)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    // The legend works with the keyboard too.
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(i18nc("@info:accessible", "Time graph"));
    updateAccessible();
    // The time axis moves on its own between scans.
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        rebuild();
    });
}

QSize TimeGraph::sizeHint() const
{
    return {900, 420};
}

QSize TimeGraph::minimumSizeHint() const
{
    return {320, 200};
}

void TimeGraph::setBand(Band band)
{
    m_band = band;
    rebuild();
}

void TimeGraph::setWindowSeconds(int seconds)
{
    m_windowSeconds = std::max(10, seconds);
    rebuild();
}

void TimeGraph::setShowHidden(bool show)
{
    m_showHidden = show;
    rebuild();
}

void TimeGraph::setPaused(bool paused)
{
    m_pausedAt = paused ? SignalHistory::monotonicNowMs() : 0;
    if (paused) {
        m_tick.stop();
    } else if (isVisible()) {
        m_tick.start();
    }
    rebuild();
}

bool TimeGraph::isPaused() const
{
    return m_pausedAt != 0;
}

void TimeGraph::refresh()
{
    rebuild();
}

QString TimeGraph::highlightedBssid() const
{
    return m_highlight;
}

void TimeGraph::setHighlightedBssid(const QString &bssid)
{
    m_highlight = bssid;
    updateAccessible();
    update();
}

QString TimeGraph::accessibleSummary() const
{
    if (m_lines.isEmpty()) {
        return i18nc("@info:accessible", "No access points in this band in the chosen time.");
    }
    const auto describe = [](const Line &l) {
        const double dbm = l.series.points.isEmpty() ? NAN : l.series.points.constLast().signalDbm;
        return std::isnan(dbm) ? l.label : i18nc("@info:accessible legend entry and its latest signal", "%1 at %2 dBm", l.label, qRound(dbm));
    };
    QString text =
        i18ncp("@info:accessible", "%1 access point. Strongest: %2.", "%1 access points. Strongest: %2.", int(m_lines.size()), describe(m_lines.first()));
    for (const auto &l : m_lines) {
        if (l.series.associated) {
            text += u' ' + i18nc("@info:accessible", "Your connection: %1.", describe(l));
        }
        if (l.series.bssid == m_highlight) {
            text += u' ' + i18nc("@info:accessible", "Highlighted: %1.", describe(l));
        }
    }
    return text + u' ' + i18nc("@info:accessible", "Arrow keys highlight a line, Escape removes the highlight.");
}

void TimeGraph::updateAccessible()
{
    const QString text = accessibleSummary();
    if (accessibleDescription() != text) {
        setAccessibleDescription(text);
    }
}

void TimeGraph::keyPressEvent(QKeyEvent *event)
{
    const QStringList bssids = visibleBssids();
    if (event->key() == Qt::Key_Escape && !m_highlight.isEmpty()) {
        setHighlightedBssid(QString());
        return;
    }
    int step = 0;
    switch (event->key()) {
    case Qt::Key_Down:
    case Qt::Key_Right:
        step = 1;
        break;
    case Qt::Key_Up:
    case Qt::Key_Left:
        step = -1;
        break;
    default:
        QWidget::keyPressEvent(event);
        return;
    }
    if (bssids.isEmpty()) {
        return;
    }
    const qsizetype current = bssids.indexOf(m_highlight);
    qsizetype next = 0;
    if (current < 0) {
        next = step > 0 ? 0 : bssids.size() - 1;
    } else {
        next = (current + step + bssids.size()) % bssids.size();
    }
    setHighlightedBssid(bssids.at(next));
}

QStringList TimeGraph::visibleBssids() const
{
    QStringList list;
    for (const auto &l : m_lines) {
        list << l.series.bssid;
    }
    return list;
}

void TimeGraph::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!isPaused()) {
        m_tick.start();
    }
    rebuild();
}

void TimeGraph::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_tick.stop();
}

qint64 TimeGraph::now() const
{
    return m_pausedAt != 0 ? m_pausedAt : SignalHistory::monotonicNowMs();
}

QRectF TimeGraph::plotRect() const
{
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"-100 dBm"_s) + 10;
    return QRectF(left, fm.height(), width() - left - 12, height() - fm.height() * 3);
}

void TimeGraph::rebuild()
{
    // Rebuilt in showEvent; no work for a page nobody looks at.
    if (!isVisible()) {
        return;
    }
    const qint64 from = now() - qint64(m_windowSeconds) * 1000;
    QList<SignalHistory::Series> list;
    const auto inBand = m_history->seriesInBand(m_band, from);
    m_notDrawn = 0;
    for (const auto &s : inBand) {
        if (!m_showHidden && s.ssid.isEmpty()) {
            continue;
        }
        // Strongest first: keep the first MaxLines, and always the connection
        // and the highlighted line.
        if (list.size() < MaxLines || s.associated || s.bssid == m_highlight) {
            list << s;
        } else {
            ++m_notDrawn;
        }
    }

    // Colours by SSID in alphabetical order, like the Channels page; access
    // points of one SSID get the same colour and their own dash pattern.
    QStringList ssids;
    {
        QSet<QString> seen;
        for (const auto &s : std::as_const(list)) {
            if (!seen.contains(s.ssid)) {
                seen.insert(s.ssid);
                ssids << s.ssid;
            }
        }
    }
    ssids.sort(Qt::CaseInsensitive);
    QHash<QString, int> colorIndex;
    for (int i = 0; i < ssids.size(); ++i) {
        colorIndex.insert(ssids.at(i), i);
    }
    static const Qt::PenStyle styles[] = {Qt::SolidLine, Qt::DashLine, Qt::DotLine, Qt::DashDotLine, Qt::DashDotDotLine};
    QHash<QString, int> perSsid;
    QHash<QString, int> ssidCount;
    for (const auto &s : std::as_const(list)) {
        ++ssidCount[s.ssid];
    }

    m_lines.clear();
    for (const auto &s : std::as_const(list)) {
        Line line;
        line.series = s;
        line.color = ChannelGraph::seriesColor(colorIndex.value(s.ssid));
        const int n = perSsid[s.ssid]++;
        line.style = styles[n % std::size(styles)];
        const QString name = s.ssid.isEmpty() ? i18nc("@label hidden network", "(hidden)") : s.ssid;
        // Several access points with one name: tell them apart by channel and BSSID.
        line.label = ssidCount.value(s.ssid) > 1 ? i18nc("@label legend: SSID, channel, end of BSSID", "%1 (ch %2, …%3)", name, s.channel, s.bssid.right(5))
                                                 : i18nc("@label legend: SSID, channel", "%1 (ch %2)", name, s.channel);
        m_lines << line;
    }
    if (!m_highlight.isEmpty() && !visibleBssids().contains(m_highlight)) {
        m_highlight.clear();
    }
    layoutLegend();
    updateAccessible();
    update();
}

void TimeGraph::layoutLegend()
{
    m_legendRects.clear();
    m_legendFrame = QRectF();
    const QRectF plot = plotRect();
    const QFontMetrics fm(font());
    const double rowH = fm.height() + 2;
    double textW = 0;
    for (const auto &l : std::as_const(m_lines)) {
        textW = std::max<double>(textW, fm.horizontalAdvance(l.label));
    }
    const double w = std::min(LegendSwatch + 10 + textW + 8, plot.width() * 0.6);
    const int fits = std::max(0, int((plot.height() - 12) / rowH));
    const int shown = std::min<int>(fits, int(m_lines.size()));
    double y = plot.top() + 6;
    for (int i = 0; i < m_lines.size(); ++i) {
        if (i < shown) {
            m_legendRects << QRectF(plot.left() + 6, y, w, rowH);
            y += rowH;
        } else {
            m_legendRects << QRectF();
        }
    }
    if (shown > 0) {
        m_legendFrame = QRectF(plot.left() + 6, plot.top() + 6, w, rowH * shown).adjusted(-3, -3, 3, 3);
    }
}

void TimeGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    p.fillRect(rect(), pal.color(QPalette::Base));
    const QRectF plot = plotRect();
    if (plot.width() < 50 || plot.height() < 50) {
        return;
    }
    const QFontMetrics fm(font());
    QColor grid = pal.color(QPalette::Text);
    grid.setAlphaF(0.15f);
    QColor text = pal.color(QPalette::Text);
    text.setAlphaF(0.75f);

    const qint64 end = now();
    const qint64 start = end - qint64(m_windowSeconds) * 1000;
    auto xFor = [&](qint64 t) {
        return plot.left() + plot.width() * double(t - start) / double(end - start);
    };
    auto yFor = [&](double dbm) {
        const double t = (std::clamp(dbm, FloorDbm, TopDbm) - FloorDbm) / (TopDbm - FloorDbm);
        return plot.bottom() - t * plot.height();
    };

    // Grid
    for (int dbm = -90; dbm <= -20; dbm += 10) {
        const double y = yFor(dbm);
        p.setPen(QPen(grid, 1));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, plot.left() - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, i18nc("@label axis", "%1 dBm", dbm));
    }
    const int step = m_windowSeconds <= 120 ? 15 : (m_windowSeconds <= 600 ? 60 : 300);
    for (int s = 0; s <= m_windowSeconds; s += step) {
        const double x = xFor(end - qint64(s) * 1000);
        p.setPen(QPen(grid, 1));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(text);
        const QString label = s == 0 ? (isPaused() ? i18nc("@label axis, time graph paused", "paused") : i18nc("@label axis", "now"))
                                     : i18nc("@label axis seconds ago", "-%1 s", s);
        const double w = fm.horizontalAdvance(label) + 4;
        const double lx = std::clamp(x - w / 2, 0.0, double(width()) - w - 2);
        p.drawText(QRectF(lx, plot.bottom() + 2, w, fm.height()), Qt::AlignHCenter | Qt::AlignTop, label);
    }

    if (m_lines.isEmpty()) {
        p.setPen(text);
        p.drawText(plot, Qt::AlignCenter | Qt::TextWordWrap, i18n("No networks seen in this band yet. Each scan adds a point."));
    }

    // Lines; highlighted or associated ones on top.
    p.save();
    p.setClipRect(plot);
    QList<int> order;
    for (int i = int(m_lines.size()) - 1; i >= 0; --i) {
        order << i; // weakest first, strongest drawn last
    }
    std::stable_partition(order.begin(), order.end(), [this](int i) {
        const auto &s = m_lines.at(i).series;
        return s.bssid != m_highlight && !s.associated;
    });
    for (int i : std::as_const(order)) {
        const auto &l = m_lines.at(i);
        QPainterPath path;
        QList<QPointF> lonely;
        const auto &pts = l.series.points;
        for (int k = 0; k < pts.size(); ++k) {
            const QPointF pt(xFor(pts.at(k).timestampMs), yFor(pts.at(k).signalDbm));
            const bool joined = k > 0 && pts.at(k).timestampMs - pts.at(k - 1).timestampMs <= SignalHistory::MaxGapMs;
            const bool joinsNext = k + 1 < pts.size() && pts.at(k + 1).timestampMs - pts.at(k).timestampMs <= SignalHistory::MaxGapMs;
            if (joined) {
                path.lineTo(pt);
            } else {
                path.moveTo(pt);
                if (!joinsNext) {
                    lonely << pt; // a single sample: show it as a dot
                }
            }
        }
        QColor c = l.color;
        if (!m_highlight.isEmpty() && l.series.bssid != m_highlight) {
            c.setAlphaF(0.2f);
        }
        const double widthPx = l.series.associated || l.series.bssid == m_highlight ? 3.0 : 1.8;
        p.setPen(QPen(c, widthPx, l.style, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        for (const auto &pt : std::as_const(lonely)) {
            p.drawEllipse(pt, widthPx + 1, widthPx + 1);
        }
    }
    p.restore();

    // Legend
    if (!m_legendFrame.isNull()) {
        QColor bg = pal.color(QPalette::Base);
        bg.setAlphaF(0.85f);
        QColor border = pal.color(QPalette::Text);
        border.setAlphaF(0.2f);
        p.setPen(QPen(border, 1));
        p.setBrush(bg);
        p.drawRoundedRect(m_legendFrame, 3, 3);
        // Keyboard focus: a frame in the highlight colour around the legend.
        if (hasFocus()) {
            p.setPen(QPen(pal.color(QPalette::Highlight), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(m_legendFrame.adjusted(-1, -1, 1, 1), 3, 3);
        }
        for (int i = 0; i < m_lines.size(); ++i) {
            const QRectF r = m_legendRects.value(i);
            if (r.isNull()) {
                continue;
            }
            const auto &l = m_lines.at(i);
            QColor c = l.color;
            QColor t = pal.color(QPalette::Text);
            if (!m_highlight.isEmpty() && l.series.bssid != m_highlight) {
                c.setAlphaF(0.3f);
                t.setAlphaF(0.4f);
            }
            const double cy = r.center().y();
            p.setPen(QPen(c, l.series.associated ? 3.0 : 2.0, l.style, Qt::FlatCap));
            p.drawLine(QPointF(r.left() + 2, cy), QPointF(r.left() + LegendSwatch, cy));
            QFont f = font();
            f.setBold(l.series.associated);
            p.setFont(f);
            p.setPen(t);
            p.drawText(r.adjusted(LegendSwatch + 8, 0, 0, 0),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(l.label, Qt::ElideRight, int(r.width()) - LegendSwatch - 10));
            p.setFont(font());
        }
        const int hiddenCount = m_notDrawn + int(std::count_if(m_legendRects.cbegin(), m_legendRects.cend(), [](const QRectF &r) {
                                    return r.isNull();
                                }));
        if (hiddenCount > 0) {
            p.setPen(text);
            p.drawText(QRectF(m_legendFrame.left(), m_legendFrame.bottom() + 2, m_legendFrame.width() + 200, fm.height()),
                       Qt::AlignLeft | Qt::AlignTop,
                       i18ncp("@info legend overflow", "and %1 more", "and %1 more", hiddenCount));
        }
    }

    QColor frame = pal.color(QPalette::Text);
    frame.setAlphaF(0.3f);
    p.setPen(QPen(frame, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(plot);
}

void TimeGraph::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    for (int i = 0; i < m_legendRects.size(); ++i) {
        if (m_legendRects.at(i).contains(event->position())) {
            const QString bssid = m_lines.at(i).series.bssid;
            setHighlightedBssid(m_highlight == bssid ? QString() : bssid);
            return;
        }
    }
    // A click in the plot outside the legend removes the highlight.
    if (!m_highlight.isEmpty()) {
        setHighlightedBssid(QString());
    }
}

bool TimeGraph::event(QEvent *event)
{
    if (event->type() == QEvent::Resize) {
        layoutLegend();
    } else if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
        update(); // the focus frame around the legend
    } else if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const QRectF plot = plotRect();
        const QPointF pos = help->pos();
        if (!plot.contains(pos) || m_legendFrame.contains(pos)) {
            QToolTip::hideText();
            event->ignore();
            return true;
        }
        const qint64 end = now();
        const qint64 start = end - qint64(m_windowSeconds) * 1000;
        const qint64 t = start + qint64((pos.x() - plot.left()) / plot.width() * double(end - start));
        // The sample of each line closest in time, within the gap limit; the
        // one closest to the cursor vertically wins.
        int best = -1;
        SignalHistory::Point bestPoint;
        double bestDistance = 12; // pixels
        for (int i = 0; i < m_lines.size(); ++i) {
            const auto &pts = m_lines.at(i).series.points;
            const auto it = std::min_element(pts.cbegin(), pts.cend(), [t](const auto &a, const auto &b) {
                return std::llabs(a.timestampMs - t) < std::llabs(b.timestampMs - t);
            });
            if (it == pts.cend() || std::llabs(it->timestampMs - t) > SignalHistory::MaxGapMs) {
                continue;
            }
            const double y = plot.bottom() - (std::clamp(it->signalDbm, FloorDbm, TopDbm) - FloorDbm) / (TopDbm - FloorDbm) * plot.height();
            if (std::abs(y - pos.y()) < bestDistance) {
                bestDistance = std::abs(y - pos.y());
                best = i;
                bestPoint = *it;
            }
        }
        if (best < 0) {
            QToolTip::hideText();
            event->ignore();
            return true;
        }
        const auto &s = m_lines.at(best).series;
        const qint64 agoS = std::max<qint64>(0, (SignalHistory::monotonicNowMs() - bestPoint.timestampMs) / 1000);
        QString tip = u"<b>%1</b><br/>"_s.arg((s.ssid.isEmpty() ? i18nc("@label hidden network", "(hidden)") : s.ssid).toHtmlEscaped());
        tip += i18nc("@info:tooltip",
                     "BSSID: %1<br/>Channel: %2<br/>Signal: %3 dBm<br/>%4 s ago",
                     s.bssid.toHtmlEscaped(),
                     s.channel,
                     boundedRound(bestPoint.signalDbm),
                     agoS);
        if (s.associated) {
            tip += u"<br/>"_s + i18nc("@info:tooltip", "Your current connection");
        }
        QToolTip::showText(help->globalPos(), tip, this);
        return true;
    }
    return QWidget::event(event);
}
