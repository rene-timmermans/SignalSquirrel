// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweepgraph.h"
#include "channelaxis.h"
#include "channelplan.h"
#include "waterfall.h"

#include <KLocalizedString>

#include <QDateTime>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOptionFocusRect>
#include <QToolTip>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
constexpr double TopDbm = -20;
constexpr double BottomDbm = -100;
// Where an example starts.
constexpr double ShapeDbm = -50;
const QColor ShapeColor(0xff, 0x5c, 0xc8);
const QColor HighlightColor(0xff, 0xe0, 0x40);

QString dbmText(double dbm)
{
    return i18nc("@item signal", "%1 dBm", boundedRound(dbm));
}

double yFor(double dbm, const QRectF &plot)
{
    return plot.top() + plot.height() * (TopDbm - std::clamp(dbm, BottomDbm, TopDbm)) / (TopDbm - BottomDbm);
}

// The smallest of the steps that leaves enough room between two lines.
template<typename T>
T stepFor(std::initializer_list<T> steps, double minimum)
{
    const auto it = std::find_if(steps.begin(), steps.end(), [minimum](T step) {
        return double(step) >= minimum;
    });
    return it == steps.end() ? *(steps.end() - 1) : *it;
}
}

SweepGraph::SweepGraph(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(u"sweepGraph"_s);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(i18nc("@info:accessible", "Spectrum"));
}

QColor SweepGraph::layerColor(Layer layer)
{
    switch (layer) {
    case Current:
        return QColor(0x4f, 0xc3, 0xf7);
    case Average:
        return QColor(0xff, 0xff, 0xff);
    case Maximum:
        return QColor(0xf6, 0x74, 0x00);
    case Density:
        break;
    }
    return densityColor(20);
}

QColor SweepGraph::densityColor(double percent)
{
    static const QList<QColor> stops{QColor(0x00, 0x00, 0x60),
                                     QColor(0x10, 0x20, 0xff),
                                     QColor(0x00, 0xa0, 0x70),
                                     QColor(0x40, 0xf0, 0x20),
                                     QColor(0xf0, 0xf0, 0x20),
                                     QColor(0xf0, 0x30, 0x20)};
    // Half of the time is as bad as always: nobody else gets a turn.
    return ChannelAxis::gradient(stops, percent / 50);
}

void SweepGraph::setBand(Band band)
{
    if (band != m_band) {
        m_band = band;
        clear();
    }
}

void SweepGraph::clear()
{
    m_history.clear();
    m_recording.clear();
    m_live = true;
    m_end = 0;
    update();
    Q_EMIT periodChanged();
}

void SweepGraph::add(const Sweep &sweep, qint64 timeMs)
{
    if (sweep.dbm.isEmpty() || sweep.resolutionHz <= 0) {
        return;
    }
    if (!m_recording.add(sweep, timeMs)) {
        m_history.clear();
        m_live = true;
        Q_EMIT periodChanged();
    }
    if (m_live) {
        m_end = m_recording.newestMs();
        m_history.add(sweep, m_end);
        dropOld();
        update();
    }
}

void SweepGraph::dropOld()
{
    while (!m_history.isEmpty() && m_history.times().first() <= m_end - m_span) {
        m_history.dropOldest();
    }
}

void SweepGraph::rebuild()
{
    m_history.clear();
    const auto last = m_recording.firstAfter(m_end);
    for (auto i = m_recording.firstAfter(m_end - m_span); i < last; ++i) {
        m_history.add(m_recording.sweepAt(i), m_recording.entries().at(i).timeMs);
    }
    update();
    Q_EMIT periodChanged();
}

void SweepGraph::setSpan(qint64 ms)
{
    if (ms > 0 && ms != m_span) {
        m_span = ms;
        rebuild();
    }
}

qint64 SweepGraph::span() const
{
    return m_span;
}

void SweepGraph::setEnd(qint64 timeMs)
{
    if (m_recording.isEmpty()) {
        return;
    }
    const qint64 newest = m_recording.newestMs();
    // The period starts within the recording, unless that is shorter.
    const qint64 end = std::min(newest, std::max(timeMs, m_recording.oldestMs() + m_span));
    const bool live = end == newest;
    if (end != m_end || live != m_live) {
        m_end = end;
        m_live = live;
        rebuild();
    }
}

qint64 SweepGraph::end() const
{
    return m_end;
}

bool SweepGraph::isLive() const
{
    return m_live;
}

void SweepGraph::setShape(const SignalShape &shape)
{
    m_shape = shape;
    m_shapePosition = QPointF(shape.centerIn(m_band), ShapeDbm);
    update();
}

const SignalShape &SweepGraph::shape() const
{
    return m_shape;
}

QPointF SweepGraph::shapePosition() const
{
    return m_shapePosition;
}

void SweepGraph::moveShape(const QPointF &position)
{
    const double mhz = m_shape.fixed ? m_shape.centerIn(m_band) : std::clamp(position.x(), lowMhz(), highMhz());
    m_shapePosition = QPointF(mhz, std::clamp(position.y(), BottomDbm + 10, TopDbm));
    update();
}

void SweepGraph::setNetworks(const QList<BssInfo> &networks)
{
    m_networks = networks;
    update();
}

const QList<BssInfo> &SweepGraph::networks() const
{
    return m_networks;
}

void SweepGraph::setNetworksShown(bool shown)
{
    m_networksShown = shown;
    update();
}

void SweepGraph::setHighlightedNetwork(const QString &bssid)
{
    m_highlighted = bssid;
    update();
}

void SweepGraph::setRangeChoosing(bool choosing)
{
    m_choosing = choosing;
    setCursor(choosing ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

void SweepGraph::setRange(double fromMhz, double toMhz)
{
    const double from = std::clamp(std::min(fromMhz, toMhz), lowMhz(), highMhz());
    const double to = std::clamp(std::max(fromMhz, toMhz), lowMhz(), highMhz());
    if (from != m_rangeFrom || to != m_rangeTo) {
        m_rangeFrom = from;
        m_rangeTo = to;
        update();
        Q_EMIT rangeChanged();
    }
}

double SweepGraph::rangeFrom() const
{
    return m_rangeFrom;
}

double SweepGraph::rangeTo() const
{
    return m_rangeTo;
}

double SweepGraph::mhzAt(double x, const QRectF &plot) const
{
    return lowMhz() + (x - plot.left()) / plot.width() * (highMhz() - lowMhz());
}

void SweepGraph::setLayers(Layers layers)
{
    m_layers = layers;
    update();
}

SweepGraph::Layers SweepGraph::layers() const
{
    return m_layers;
}

void SweepGraph::setAxis(Axis axis)
{
    m_axis = axis;
    update();
}

SweepGraph::Axis SweepGraph::axis() const
{
    return m_axis;
}

void SweepGraph::setPlaceholder(const QString &text)
{
    m_placeholder = text;
    update();
}

const SweepHistory &SweepGraph::history() const
{
    return m_history;
}

const SweepRecording &SweepGraph::recording() const
{
    return m_recording;
}

QSize SweepGraph::sizeHint() const
{
    return {900, 480};
}

QSize SweepGraph::minimumSizeHint() const
{
    return {320, 240};
}

QRectF SweepGraph::levelPlot() const
{
    // Left the title of the axis and its labels, below each plot the
    // frequencies.
    const QFontMetrics fm(font());
    const double left = fm.height() + fm.horizontalAdvance(u"00:00:00"_s) + 14;
    const double available = height() - fm.height() * 4.4;
    return QRectF(left, fm.height() * 0.7, width() - left - 14, available * 0.66);
}

QRectF SweepGraph::timePlot() const
{
    const QFontMetrics fm(font());
    const QRectF levels = levelPlot();
    const double top = levels.bottom() + fm.height() * 1.9;
    return QRectF(levels.left(), top, levels.width(), height() - top - fm.height() * 1.7);
}

double SweepGraph::lowMhz() const
{
    return m_history.isEmpty() ? ChannelPlan::axisRange(m_band).lowMhz() : m_history.latest().mhzAt(0);
}

double SweepGraph::highMhz() const
{
    return m_history.isEmpty() ? ChannelPlan::axisRange(m_band).highMhz() : m_history.latest().mhzAt(m_history.latest().dbm.size());
}

double SweepGraph::xFor(double mhz, const QRectF &plot) const
{
    return plot.left() + plot.width() * (mhz - lowMhz()) / (highMhz() - lowMhz());
}

double SweepGraph::yForTime(qint64 timeMs, const QRectF &plot) const
{
    return plot.top() + plot.height() * double(m_end - timeMs) / double(m_span);
}

QList<SweepGraph::Tick> SweepGraph::frequencyTicks(int room) const
{
    QList<Tick> ticks;
    const double low = lowMhz();
    const double high = highMhz();
    if (m_axis == Axis::WifiChannels) {
        const auto channels = ChannelPlan::axisChannels(m_band);
        for (int channel : channels) {
            const int mhz = ChannelPlan::frequencyOf(m_band, channel);
            if (mhz >= low && mhz <= high) {
                ticks << Tick{double(mhz), QString::number(channel)};
            }
        }
    } else if (m_axis == Axis::ZigbeeChannels && m_band == Band::Band24) {
        for (int channel = 11; channel <= 26; ++channel) {
            ticks << Tick{2405.0 + 5 * (channel - 11), QString::number(channel)};
        }
    } else {
        const int step = stepFor({5, 10, 20, 50, 100, 200, 500}, (high - low) / std::max(1, room));
        for (int mhz = (int(low) / step + 1) * step; mhz < high; mhz += step) {
            ticks << Tick{double(mhz), QString::number(mhz)};
        }
    }
    return ticks;
}

QList<SweepGraph::Tick> SweepGraph::timeTicks(int room) const
{
    QList<Tick> ticks;
    if (m_history.isEmpty()) {
        return ticks;
    }
    const qint64 step = 1000 * stepFor<qint64>({1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600}, double(m_span) / 1000 / std::max(1, room));
    for (qint64 moment = m_end / step * step; moment > m_end - m_span; moment -= step) {
        ticks << Tick{double(moment), QDateTime::fromMSecsSinceEpoch(moment).toString(u"HH:mm:ss"_s)};
    }
    return ticks;
}

void SweepGraph::paintDensity(QPainter &p, const QRectF &plot) const
{
    const Sweep &latest = m_history.latest();
    // One pixel per frequency step and dB, the strongest on top.
    constexpr int Bottom = int(BottomDbm) - SweepHistory::DensityFloorDbm;
    constexpr int Rows = int(TopDbm) - int(BottomDbm);
    QImage image(int(latest.dbm.size()), Rows, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    for (int x = 0; x < image.width(); ++x) {
        // How often the signal was at least this strong, from the top down.
        double percent = 0;
        for (int level = m_history.highestLevel(x); level >= Bottom; --level) {
            percent += m_history.densityPercent(x, level);
            if (level < Bottom + Rows) {
                image.setPixel(x, Rows - 1 - (level - Bottom), densityColor(percent).rgb());
            }
        }
    }
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(plot, image);
    p.restore();
}

void SweepGraph::paintNetworks(QPainter &p, const QRectF &plot) const
{
    const QFontMetrics fm(font());
    const QColor line = Waterfall::withAlpha(Waterfall::Foreground, 0.6f);
    QList<QRectF> labels;
    // Strongest first: its name gets a place.
    QList<BssInfo> networks;
    for (const auto &b : m_networks) {
        if (b.band() == m_band && b.freqMhz > 0 && !std::isnan(b.signalDbm)) {
            networks << b;
        }
    }
    std::sort(networks.begin(), networks.end(), [](const BssInfo &a, const BssInfo &b) {
        return a.signalDbm > b.signalDbm;
    });
    p.save();
    p.setClipRect(plot);
    p.setBrush(Qt::NoBrush);
    for (const auto &b : std::as_const(networks)) {
        const auto span = ChannelPlan::spanOf(b);
        const double left = xFor(span.lowMhz(), plot);
        const double right = xFor(span.highMhz(), plot);
        const double top = yFor(b.signalDbm, plot);
        const double slope = std::min((right - left) * 0.08, 8.0);
        const bool highlighted = !m_highlighted.isEmpty() && b.bssid == m_highlighted;
        p.setPen(highlighted ? QPen(HighlightColor, 2) : QPen(line, 1, Qt::DashLine));
        p.drawPolyline(QPolygonF{{left, plot.bottom()}, {left + slope, top}, {right - slope, top}, {right, plot.bottom()}});
        const QString name = cleanSsid(b.ssid);
        if (name.isEmpty() || right < plot.left() || left > plot.right()) {
            continue;
        }
        const QString text = fm.elidedText(name, Qt::ElideRight, int(std::max(60.0, right - left)));
        const double w = fm.horizontalAdvance(text) + 6;
        QRectF box((left + right - w) / 2, top - fm.height() - 1, w, fm.height());
        box.moveLeft(std::clamp(box.left(), plot.left(), std::max(plot.left(), plot.right() - w)));
        if (box.top() < plot.top() || std::any_of(labels.cbegin(), labels.cend(), [&box](const QRectF &other) {
                return other.intersects(box);
            })) {
            continue;
        }
        labels << box;
        p.fillRect(box, Waterfall::withAlpha(Waterfall::Background, 0.55f)); // readable on any colour
        p.setPen(highlighted ? HighlightColor : Waterfall::Foreground);
        p.drawText(box, Qt::AlignCenter, text);
    }
    p.restore();
}

void SweepGraph::paintLevels(QPainter &p, const QRectF &plot) const
{
    const Sweep &latest = m_history.latest();
    const auto draw = [&](Layer layer, const QList<float> &values, double width) {
        if (!m_layers.testFlag(layer)) {
            return;
        }
        QPolygonF line;
        line.reserve(values.size());
        for (qsizetype i = 0; i < values.size(); ++i) {
            line << QPointF(xFor(latest.mhzAt(double(i) + 0.5), plot), yFor(values.at(i), plot));
        }
        p.setPen(QPen(layerColor(layer), width));
        p.drawPolyline(line);
    };
    p.save();
    p.setClipRect(plot);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    draw(Maximum, m_history.maximum(), 1.5);
    draw(Current, latest.dbm, 1);
    draw(Average, m_history.average(), 1.5);
    p.restore();
}

void SweepGraph::paintWaterfall(QPainter &p, const QRectF &plot) const
{
    p.drawImage(plot, Waterfall::image(m_recording, m_end, m_end - m_span, int(plot.height())));
}

QPainterPath SweepGraph::shapePath(const SignalShape &shape, Band band, const QRectF &plot)
{
    // The whole signal with a little room around it, from top to 45 dB below.
    const double low = shape.lowMhz(band);
    const double high = shape.highMhz(band);
    const double margin = std::max(2.0, (high - low) * 0.05);
    QPolygonF line;
    for (const QPointF &point : shape.outline) {
        const double x = (shape.centerIn(band) + point.x() - low + margin) / (high - low + 2 * margin);
        line << QPointF(plot.left() + plot.width() * x, plot.top() + plot.height() * (0.12 + 0.88 * std::min(1.0, -point.y() / 45)));
    }
    QPainterPath path;
    path.addPolygon(line);
    return path;
}

void SweepGraph::paintShape(QPainter &p, const QRectF &plot) const
{
    if (m_shape.outline.isEmpty() || !m_shape.bands.contains(m_band)) {
        return;
    }
    const QFontMetrics fm(font());
    QPolygonF line;
    for (const QPointF &point : m_shape.outline) {
        line << QPointF(xFor(m_shapePosition.x() + point.x(), plot), yFor(m_shapePosition.y() + point.y(), plot));
    }
    p.save();
    p.setClipRect(plot);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ShapeColor, 2));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(line);
    const QString text = m_shape.fixed ? m_shape.name
                                       : i18nc("@label name of the example, frequency",
                                               "%1, %2 MHz",
                                               m_shape.name,
                                               QString::number(m_shapePosition.x(), 'f', m_shape.outline.last().x() < 5 ? 1 : 0));
    const double w = fm.horizontalAdvance(text) + 8;
    QRectF box(xFor(m_shapePosition.x(), plot) - w / 2, yFor(m_shapePosition.y(), plot) - fm.height() - 5, w, fm.height());
    box.moveLeft(std::clamp(box.left(), plot.left(), std::max(plot.left(), plot.right() - w)));
    box.moveTop(std::max(box.top(), plot.top() + 1));
    p.fillRect(box, Waterfall::withAlpha(Waterfall::Background, 0.7f));
    p.setPen(ShapeColor);
    p.drawText(box, Qt::AlignCenter, text);
    p.restore();
}

void SweepGraph::paintRange(QPainter &p, const QRectF &plot) const
{
    if (m_choosing && m_rangeTo > m_rangeFrom) {
        const double left = xFor(m_rangeFrom, plot);
        const QRectF range(left, plot.top(), xFor(m_rangeTo, plot) - left, plot.height());
        p.fillRect(range, Waterfall::withAlpha(ShapeColor, 0.2f));
        p.setPen(QPen(ShapeColor, 1));
        p.drawLine(range.topLeft(), range.bottomLeft());
        p.drawLine(range.topRight(), range.bottomRight());
    }
}

void SweepGraph::paintPeriod(QPainter &p, const QRectF &plot) const
{
    if (m_live || m_history.isEmpty()) {
        return;
    }
    // Nobody may take an old picture for the present.
    const QFontMetrics fm(font());
    const auto time = [](qint64 ms) {
        return QDateTime::fromMSecsSinceEpoch(ms).toString(u"HH:mm:ss"_s);
    };
    const QString text = i18nc("@label period, from and to", "Looking back: %1 to %2", time(m_end - m_span), time(m_end));
    const double w = std::min<double>(fm.horizontalAdvance(text) + 12, plot.width());
    const QRectF box(plot.right() - w, plot.top(), w, fm.height() + 6);
    p.fillRect(box, QColor(0xf6, 0x74, 0x00));
    p.setPen(Qt::black);
    p.drawText(box, Qt::AlignCenter, text);
}

void SweepGraph::paintFrequencies(QPainter &p, const QRectF &plot) const
{
    const QFontMetrics fm(font());
    const QColor text = Waterfall::withAlpha(palette().color(QPalette::Text), 0.75f);
    const auto ticks = frequencyTicks(int(plot.width() / (fm.horizontalAdvance(u"0000"_s) * 2.0)));
    double lastRight = -1e9;
    for (const auto &tick : ticks) {
        const double x = xFor(tick.position, plot);
        p.setPen(QPen(Waterfall::withAlpha(Waterfall::Foreground, 0.25f), 1, Qt::DotLine));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(text);
        p.drawLine(QPointF(x, plot.bottom()), QPointF(x, plot.bottom() + 4));
        const double w = fm.horizontalAdvance(tick.label);
        if (x - w / 2 > lastRight + 3) {
            p.drawText(QRectF(x - w / 2 - 2, plot.bottom() + 5, w + 4, fm.height()), Qt::AlignCenter, tick.label);
            lastRight = x + w / 2;
        }
    }
}

void SweepGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRectF levels = levelPlot();
    const QRectF time = timePlot();
    if (levels.width() < 50 || levels.height() < 40) {
        return;
    }
    const QFontMetrics fm(font());
    const QColor text = Waterfall::withAlpha(palette().color(QPalette::Text), 0.75f);
    const QPen grid(Waterfall::withAlpha(Waterfall::Foreground, 0.25f), 1, Qt::DotLine);
    p.fillRect(levels, Waterfall::Background);
    p.fillRect(time, Waterfall::Background);

    if (!m_history.isEmpty()) {
        if (m_layers.testFlag(Density)) {
            paintDensity(p, levels);
        }
        if (time.height() > 5) {
            paintWaterfall(p, time);
        }
    }

    const auto left = [&](double y, const QString &label) {
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, levels.left() - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, label);
    };
    const auto title = [&](const QRectF &plot, const QString &label) {
        p.save();
        p.setPen(text);
        p.translate(fm.height() * 0.6, plot.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-plot.height() / 2, -fm.height() / 2.0, plot.height(), fm.height()),
                   Qt::AlignCenter,
                   fm.elidedText(label, Qt::ElideRight, int(plot.height())));
        p.restore();
    };
    const int step = stepFor({5, 10, 20}, (TopDbm - BottomDbm) * fm.height() * 1.3 / levels.height());
    for (int dbm = int(BottomDbm); dbm <= int(TopDbm); dbm += step) {
        const double y = yFor(dbm, levels);
        p.setPen(grid);
        p.drawLine(QPointF(levels.left(), y), QPointF(levels.right(), y));
        left(y, QString::number(dbm));
    }
    title(levels, i18nc("@title of the vertical axis", "Signal (dBm)"));
    if (time.height() > fm.height()) {
        const auto ticks = timeTicks(int(time.height() / (fm.height() * 1.6)));
        for (const auto &tick : ticks) {
            const double y = yForTime(qint64(tick.position), time);
            p.setPen(grid);
            p.drawLine(QPointF(time.left(), y), QPointF(time.right(), y));
            left(y, tick.label);
        }
        title(time, i18nc("@title of the vertical axis", "Time"));
        paintFrequencies(p, time);
    }
    paintFrequencies(p, levels);

    if (m_networksShown) {
        paintNetworks(p, levels);
    }
    if (m_history.isEmpty()) {
        p.setPen(Waterfall::Foreground);
        p.drawText(levels, Qt::AlignCenter | Qt::TextWordWrap, m_placeholder);
    } else {
        paintLevels(p, levels);
    }
    if (!m_choosing) {
        paintShape(p, levels);
    }
    paintRange(p, levels);
    paintPeriod(p, levels);
    if (hasFocus()) {
        QStyleOptionFocusRect option;
        option.initFrom(this);
        style()->drawPrimitive(QStyle::PE_FrameFocusRect, &option, &p, this);
    }
}

QStringList SweepGraph::explanationAt(const QPointF &position) const
{
    const QRectF levels = levelPlot();
    const QRectF time = timePlot();
    const bool above = levels.contains(position);
    if (m_history.isEmpty() || (!above && !time.contains(position))) {
        return {};
    }
    const Sweep &latest = m_history.latest();
    const auto i = std::clamp<qsizetype>(qsizetype((position.x() - levels.left()) / levels.width() * double(latest.dbm.size())), 0, latest.dbm.size() - 1);
    QStringList lines{i18nc("@info:tooltip frequency", "<b>%1 MHz</b>", QString::number(latest.mhzAt(double(i)), 'f', 1))};
    if (above) {
        const int dbm = int(std::floor(TopDbm - (position.y() - levels.top()) / levels.height() * (TopDbm - BottomDbm)));
        lines << i18nc("@info:tooltip", "Current: %1", dbmText(latest.dbm.at(i))) << i18nc("@info:tooltip", "Average: %1", dbmText(m_history.average().at(i)))
              << i18nc("@info:tooltip", "Maximum: %1", dbmText(m_history.maximum().at(i)))
              << i18nc("@info:tooltip percentage of the time, signal", "%1% of the time at %2 dBm or more", boundedRound(m_history.percentFrom(i, dbm)), dbm);
        return lines;
    }
    // The first measurement from that moment on is the one drawn there.
    const auto &times = m_history.times();
    const qint64 moment = m_end - qint64((position.y() - time.top()) / time.height() * double(m_span));
    const auto at = std::lower_bound(times.cbegin(), times.cend(), moment) - times.cbegin();
    if (at >= times.size() || times.at(at) - moment > Waterfall::GapMs) {
        return {};
    }
    lines << QDateTime::fromMSecsSinceEpoch(times.at(at)).toString(u"HH:mm:ss"_s) << dbmText(m_history.sweeps().at(at).at(i));
    return lines;
}

void SweepGraph::mousePressEvent(QMouseEvent *event)
{
    const QRectF plot = levelPlot();
    if (event->button() == Qt::LeftButton && m_choosing) {
        m_rangeStart = mhzAt(event->position().x(), plot);
    } else if (event->button() == Qt::LeftButton && !m_shape.outline.isEmpty() && plot.contains(event->position())) {
        mouseMoveEvent(event);
    } else {
        QWidget::mousePressEvent(event);
    }
}

void SweepGraph::mouseMoveEvent(QMouseEvent *event)
{
    if ((event->buttons() & Qt::LeftButton) && m_choosing) {
        setRange(m_rangeStart, mhzAt(event->position().x(), levelPlot()));
        return;
    }
    if (!(event->buttons() & Qt::LeftButton) || m_shape.outline.isEmpty()) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QRectF plot = levelPlot();
    moveShape({mhzAt(event->position().x(), plot), TopDbm - (event->position().y() - plot.top()) / plot.height() * (TopDbm - BottomDbm)});
}

void SweepGraph::keyPressEvent(QKeyEvent *event)
{
    QPointF step;
    switch (event->key()) {
    case Qt::Key_Left:
        step = {-1, 0};
        break;
    case Qt::Key_Right:
        step = {1, 0};
        break;
    case Qt::Key_Up:
        step = {0, 1};
        break;
    case Qt::Key_Down:
        step = {0, -1};
        break;
    default:
        break;
    }
    if (step.isNull() || m_shape.outline.isEmpty() || m_choosing) {
        QWidget::keyPressEvent(event);
        return;
    }
    moveShape(m_shapePosition + step);
}

bool SweepGraph::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip) {
        return QWidget::event(event);
    }
    const auto *help = static_cast<QHelpEvent *>(event);
    const QStringList lines = explanationAt(help->pos());
    if (lines.isEmpty()) {
        QToolTip::hideText();
        event->ignore();
    } else {
        QToolTip::showText(help->globalPos(), lines.join(u"<br/>"_s), this);
    }
    return true;
}
