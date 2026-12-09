// SPDX-License-Identifier: GPL-3.0-or-later
#include "channelgraph.h"

#include <KLocalizedString>

#include <QHelpEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QToolTip>

using namespace Qt::StringLiterals;

namespace
{
constexpr double FloorDbm = -100;
constexpr double TopDbm = -20;
}

ChannelGraph::ChannelGraph(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setAccessibleName(i18nc("@info:accessible", "Channel spectrum"));
    updateAccessible();
}

QString ChannelGraph::accessibleSummary() const
{
    QList<BssInfo> list;
    for (const auto &b : std::as_const(m_networks)) {
        if (b.band() == m_band && !std::isnan(b.signalDbm) && (m_showHidden || !b.ssid.isEmpty())) {
            list << b;
        }
    }
    std::sort(list.begin(), list.end(), [](const BssInfo &a, const BssInfo &b) {
        return a.signalDbm > b.signalDbm;
    });
    QStringList parts;
    if (list.isEmpty()) {
        parts << i18nc("@info:accessible", "No networks in this band.");
    } else {
        QStringList strongest;
        for (qsizetype i = 0; i < std::min<qsizetype>(list.size(), 5); ++i) {
            const BssInfo &b = list.at(i);
            strongest << i18nc("@info:accessible network: SSID, channel, signal",
                               "%1 on channel %2 at %3 dBm",
                               b.ssid.isEmpty() ? i18nc("@label hidden network", "(hidden)") : b.ssid,
                               b.channel,
                               qRound(b.signalDbm));
        }
        parts << i18ncp("@info:accessible", "%1 network.", "%1 networks.", int(list.size()))
              << i18nc("@info:accessible list of the strongest networks", "Strongest: %1.", strongest.join(u"; "_s));
    }
    if (!m_best.isEmpty()) {
        QStringList channels;
        for (const auto &c : m_best) {
            channels << QString::number(c.channel);
        }
        parts << i18nc("@info:accessible", "Recommended channels: %1.", channels.join(u", "_s));
    }
    if (m_band == Band::Band5) {
        parts << gapExplanation();
    }
    return parts.join(u' ');
}

void ChannelGraph::updateAccessible()
{
    const QString text = accessibleSummary();
    if (accessibleDescription() != text) {
        setAccessibleDescription(text);
    }
}

QSize ChannelGraph::sizeHint() const
{
    return {900, 420};
}

QSize ChannelGraph::minimumSizeHint() const
{
    return {320, 200};
}

void ChannelGraph::setNetworks(const QList<BssInfo> &networks)
{
    m_networks = networks;
    rebuild();
}

void ChannelGraph::setBand(Band band)
{
    m_band = band;
    rebuild();
}

Band ChannelGraph::band() const
{
    return m_band;
}

void ChannelGraph::setShowHidden(bool show)
{
    m_showHidden = show;
    rebuild();
}

void ChannelGraph::setRecommendations(const QList<ChannelPlan::Candidate> &best)
{
    m_best = best;
    updateAccessible();
    update();
}

void ChannelGraph::setHighlightedSsid(const QString &ssid)
{
    m_highlight = ssid;
    update();
}

QColor ChannelGraph::seriesColor(int index)
{
    // Qualitative palette (Breeze accents and friends), distinct in light and dark themes.
    static const QList<QColor> palette{
        QColor(0x3d, 0xae, 0xe9),
        QColor(0xe9, 0x3a, 0x3a),
        QColor(0x27, 0xae, 0x60),
        QColor(0xf6, 0x74, 0x00),
        QColor(0x9b, 0x59, 0xb6),
        QColor(0xfd, 0xbc, 0x4b),
        QColor(0x1a, 0xbc, 0x9c),
        QColor(0xe8, 0x43, 0x93),
        QColor(0x8e, 0x9a, 0x3a),
        QColor(0x29, 0x80, 0xb9),
        QColor(0xc0, 0x6c, 0x34),
        QColor(0x95, 0xa5, 0xa6),
    };
    return palette.at(int(unsigned(index) % unsigned(palette.size())));
}

QColor ChannelGraph::colorForSsid(const QString &ssid) const
{
    const auto it = m_colorIndex.constFind(ssid);
    return seriesColor(it != m_colorIndex.cend() ? *it : int(qHash(ssid) % 12));
}

QRectF ChannelGraph::plotRect() const
{
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"-100 dBm"_s) + 10;
    return QRectF(left, fm.height(), width() - left - 12, height() - fm.height() * 4.2);
}

double ChannelGraph::xFor(double mhz, const QRectF &plot) const
{
    const auto range = ChannelPlan::axisRange(m_band);
    return plot.left() + plot.width() * (mhz - range.lowMhz()) / double(range.widthMhz);
}

double ChannelGraph::yFor(double dbm, const QRectF &plot) const
{
    const double t = (std::clamp(dbm, FloorDbm, TopDbm) - FloorDbm) / (TopDbm - FloorDbm);
    return plot.bottom() - t * plot.height();
}

void ChannelGraph::rebuild()
{
    updateAccessible();
    m_shapes.clear();
    const QRectF plot = plotRect();
    QList<BssInfo> list;
    for (const auto &b : std::as_const(m_networks)) {
        if (b.band() == m_band && !std::isnan(b.signalDbm) && (m_showHidden || !b.ssid.isEmpty())) {
            list << b;
        }
    }
    // Colours by SSID in alphabetical order, so the same view always looks the same.
    QStringList ssids;
    for (const auto &b : std::as_const(list)) {
        if (!ssids.contains(b.ssid)) {
            ssids << b.ssid;
        }
    }
    ssids.sort(Qt::CaseInsensitive);
    m_colorIndex.clear();
    for (int i = 0; i < ssids.size(); ++i) {
        m_colorIndex.insert(ssids.at(i), i);
    }

    // Weak networks first so strong ones are drawn on top.
    std::sort(list.begin(), list.end(), [](const BssInfo &a, const BssInfo &b) {
        return a.signalDbm < b.signalDbm;
    });
    QFont labelFont = font();
    labelFont.setBold(true);
    const QFontMetrics fm(labelFont);
    for (const auto &b : std::as_const(list)) {
        const auto span = ChannelPlan::spanOf(b);
        const double x0 = xFor(span.lowMhz(), plot);
        const double x1 = xFor(span.highMhz(), plot);
        const double y = yFor(b.signalDbm, plot);
        const double base = plot.bottom();
        // Spectral mask: steep skirts, flat top, like a real transmit mask.
        const double skirt = (x1 - x0) * 0.12;
        QPainterPath path(QPointF(x0, base));
        path.cubicTo(QPointF(x0 + skirt * 0.6, base), QPointF(x0 + skirt * 0.4, y), QPointF(x0 + skirt, y));
        path.lineTo(QPointF(x1 - skirt, y));
        path.cubicTo(QPointF(x1 - skirt * 0.4, y), QPointF(x1 - skirt * 0.6, base), QPointF(x1, base));
        path.closeSubpath();

        Shape s;
        s.bss = b;
        s.path = path;
        const QString label = b.ssid.isEmpty() ? i18nc("@label hidden network", "(hidden)") : b.ssid;
        const double w = fm.horizontalAdvance(label);
        s.labelRect = QRectF((x0 + x1 - w) / 2, y - fm.height() - 2, w, fm.height());
        m_shapes << s;
    }

    // One label per SSID and channel (its strongest BSS), and never on top of another label.
    QList<QRectF> taken;
    QSet<QString> labelled;
    for (auto it = m_shapes.rbegin(); it != m_shapes.rend(); ++it) {
        const auto span = ChannelPlan::spanOf(it->bss);
        const QString key = it->bss.ssid + QLatin1Char('|') + QString::number(span.centerMhz);
        const QRectF padded = it->labelRect.adjusted(-2, -1, 2, 1);
        const bool collides = std::any_of(taken.cbegin(), taken.cend(), [&](const QRectF &r) {
            return r.intersects(padded);
        });
        it->showLabel = !labelled.contains(key) && !collides;
        if (it->showLabel) {
            labelled.insert(key);
            taken << padded;
        }
    }
    update();
}

void ChannelGraph::paintEvent(QPaintEvent *)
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

    // DFS ranges in 5 GHz, on both sides of the gap that is no Wi-Fi at all.
    if (m_band == Band::Band5) {
        QColor dfs = pal.color(QPalette::Text);
        dfs.setAlphaF(0.05f);
        for (const auto &[low, high] : {std::pair{5250, GapLowMhz}, std::pair{GapHighMhz, 5730}}) {
            const QRectF range(xFor(low, plot), plot.top(), xFor(high, plot) - xFor(low, plot), plot.height());
            p.fillRect(range, dfs);
            p.setPen(text);
            p.drawText(QRectF(range.left(), plot.top(), range.width(), fm.height()), Qt::AlignCenter, i18nc("@label radar detection range", "DFS"));
        }
        paintGap(p, plot);
    }

    // Horizontal grid
    for (int dbm = -90; dbm <= -30; dbm += 10) {
        const double y = yFor(dbm, plot);
        p.setPen(QPen(grid, 1, Qt::DashLine));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, plot.left() - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, i18nc("@label axis", "%1 dBm", dbm));
    }

    // Recommended channels: a green band along the axis, best one strongest.
    const QColor good(0x27, 0xae, 0x60);
    QSet<int> recommendedChannels;
    for (int i = 0; i < std::min<qsizetype>(3, m_best.size()); ++i) {
        const auto &c = m_best.at(i);
        // Only mark alternatives that are nearly as quiet as the best one.
        if (!ChannelPlan::isRecommended(m_best, i)) {
            continue;
        }
        const double x0 = xFor(c.span.lowMhz(), plot);
        const double x1 = xFor(c.span.highMhz(), plot);
        QColor fill = good;
        fill.setAlphaF(i == 0 ? 0.30f : 0.15f);
        p.fillRect(QRectF(x0, plot.top(), x1 - x0, plot.height()), QColor(good.red(), good.green(), good.blue(), i == 0 ? 22 : 12));
        p.fillRect(QRectF(x0, plot.bottom() - 8, x1 - x0, 8), fill);
        for (int ch = c.channel; ChannelPlan::frequencyOf(m_band, ch) < c.span.highMhz(); ch += (m_band == Band::Band24 ? 1 : 4)) {
            if (m_band != Band::Band24 || ch == c.channel) {
                recommendedChannels.insert(ch);
            }
        }
    }

    // Networks
    QFont labelFont = font();
    labelFont.setBold(true);
    for (const auto &s : std::as_const(m_shapes)) {
        QColor c = colorForSsid(s.bss.ssid);
        const bool dim = !m_highlight.isEmpty() && s.bss.ssid != m_highlight;
        QColor fill = c;
        fill.setAlphaF(dim ? 0.05f : 0.22f);
        QColor line = c;
        line.setAlphaF(dim ? 0.25f : 1.0f);
        p.setBrush(fill);
        p.setPen(QPen(line, s.bss.associated ? 3 : 1.6));
        p.drawPath(s.path);
    }
    p.setFont(labelFont);
    for (const auto &s : std::as_const(m_shapes)) {
        const bool dim = !m_highlight.isEmpty() && s.bss.ssid != m_highlight;
        const bool highlighted = !m_highlight.isEmpty() && s.bss.ssid == m_highlight;
        if (dim || (!s.showLabel && !highlighted)) {
            continue;
        }
        p.setPen(colorForSsid(s.bss.ssid));
        p.drawText(s.labelRect, Qt::AlignCenter, s.bss.ssid.isEmpty() ? i18nc("@label hidden network", "(hidden)") : s.bss.ssid);
    }
    p.setFont(font());

    // Channel axis
    p.setPen(QPen(text, 1));
    p.drawLine(plot.bottomLeft(), plot.bottomRight());
    const auto axis = ChannelPlan::axisChannels(m_band);
    double lastRight = -1e9;
    for (int ch : axis) {
        const double x = xFor(ChannelPlan::frequencyOf(m_band, ch), plot);
        p.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() + 4));
        const QString label = QString::number(ch);
        const bool recommended = recommendedChannels.contains(ch);
        QFont f = font();
        f.setBold(recommended);
        p.setFont(f);
        const double w = QFontMetrics(f).horizontalAdvance(label);
        if (x - w / 2 > lastRight + 3) { // skip labels that would collide
            p.setPen(recommended ? good : text);
            p.drawText(QRectF(x - w / 2 - 2, plot.bottom() + 5, w + 4, fm.height()), Qt::AlignCenter, label);
            lastRight = x + w / 2;
        }
        p.setPen(QPen(text, 1));
        p.setFont(font());
    }
    p.drawText(QRectF(plot.left(), plot.bottom() + fm.height() + 6, plot.width(), fm.height()), Qt::AlignCenter, i18nc("@label axis", "Wi-Fi channel"));

    if (m_shapes.isEmpty()) {
        p.setPen(text);
        p.drawText(plot, Qt::AlignCenter, i18nc("@info:placeholder", "No networks in this band. Scan to refresh."));
    }
}

QRectF ChannelGraph::gapRect(const QRectF &plot) const
{
    const double x0 = xFor(GapLowMhz, plot);
    return QRectF(x0, plot.top(), xFor(GapHighMhz, plot) - x0, plot.height());
}

void ChannelGraph::paintGap(QPainter &p, const QRectF &plot) const
{
    // No channel exists between 64 and 100: the range belongs to radar and
    // aviation. Hatched in red, so nobody looks for a channel there.
    const QRectF gap = gapRect(plot);
    const QColor red(0xdc, 0x44, 0x44);
    QColor tint = red;
    tint.setAlphaF(0.10f);
    p.fillRect(gap, tint);
    QColor hatch = red;
    hatch.setAlphaF(0.30f);
    p.fillRect(gap, QBrush(hatch, Qt::BDiagPattern));
    p.setPen(QPen(red, 1, Qt::DashLine));
    p.drawLine(gap.topLeft(), gap.bottomLeft());
    p.drawLine(gap.topRight(), gap.bottomRight());

    // Three lines in the upper part, each only when it fits.
    QFont bold = p.font();
    bold.setBold(true);
    const QStringList lines = {i18nc("@label frequency range without Wi-Fi channels", "Not available"),
                               i18nc("@label frequency range", "%1–%2 MHz", QString::number(GapLowMhz), QString::number(GapHighMhz)),
                               i18nc("@label who uses the range", "Radar and aviation")};
    const QPalette pal = palette();
    double y = plot.top() + plot.height() * 0.18;
    for (int i = 0; i < lines.size(); ++i) {
        p.setFont(i == 0 ? bold : font());
        const QFontMetrics fm(p.font());
        if (fm.horizontalAdvance(lines.at(i)) <= gap.width() - 6) {
            p.setPen(i == 0 ? red : pal.color(QPalette::Text));
            p.drawText(QRectF(gap.left(), y, gap.width(), fm.height()), Qt::AlignCenter, lines.at(i));
        }
        y += fm.height() * 1.3;
    }
    p.setFont(font());
}

QString ChannelGraph::gapExplanation()
{
    return i18nc("@info",
                 "There are no Wi-Fi channels between 64 and 100 (%1–%2 MHz): this range is reserved for radar and aviation.",
                 QString::number(GapLowMhz),
                 QString::number(GapHighMhz));
}

bool ChannelGraph::event(QEvent *event)
{
    if (event->type() == QEvent::Resize) {
        rebuild();
    } else if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        QStringList lines;
        // Topmost (strongest) first.
        for (auto it = m_shapes.crbegin(); it != m_shapes.crend(); ++it) {
            if (it->path.contains(help->pos())) {
                const auto &b = it->bss;
                lines << i18nc("@info:tooltip ssid, bssid, channel, width, signal",
                               "<b>%1</b> %2<br/>channel %3, %4 MHz, %5 dBm",
                               (b.ssid.isEmpty() ? i18n("(hidden)") : b.ssid).toHtmlEscaped(),
                               b.bssid.toHtmlEscaped(),
                               b.channel,
                               b.widthMhz,
                               boundedRound(b.signalDbm));
            }
        }
        if (lines.isEmpty() && m_band == Band::Band5 && gapRect(plotRect()).contains(help->pos())) {
            lines << gapExplanation();
        }
        if (lines.isEmpty()) {
            QToolTip::hideText();
            event->ignore();
        } else {
            QToolTip::showText(help->globalPos(), lines.join(u"<hr/>"_s), this);
        }
        return true;
    }
    return QWidget::event(event);
}
