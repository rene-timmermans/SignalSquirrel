// SPDX-License-Identifier: GPL-3.0-or-later
#include "heatmap.h"

#include <KLocalizedString>

#include <QPainter>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
struct Stop {
    double value = 0;
    QColor color;
};

// Breeze colours: red, orange, yellow, green, teal.
const QList<Stop> &signalStops()
{
    static const QList<Stop> stops{
        {-90, QColor(0xda, 0x44, 0x53)},
        {-80, QColor(0xf6, 0x74, 0x00)},
        {-70, QColor(0xfd, 0xbc, 0x4b)},
        {-60, QColor(0x27, 0xae, 0x60)},
        {-45, QColor(0x1a, 0xbc, 0x9c)},
    };
    return stops;
}

const QList<Stop> &countStops()
{
    static const QList<Stop> stops{
        {0, QColor(0xda, 0x44, 0x53)},
        {1, QColor(0xf6, 0x74, 0x00)},
        {2, QColor(0xfd, 0xbc, 0x4b)},
        {3, QColor(0x27, 0xae, 0x60)},
        {4, QColor(0x1a, 0xbc, 0x9c)},
    };
    return stops;
}

QColor interpolate(double value, const QList<Stop> &stops)
{
    if (value <= stops.first().value) {
        return stops.first().color;
    }
    if (value >= stops.last().value) {
        return stops.last().color;
    }
    for (int i = 1; i < stops.size(); ++i) {
        if (value <= stops[i].value) {
            const auto &a = stops[i - 1];
            const auto &b = stops[i];
            const double t = (value - a.value) / (b.value - a.value);
            return QColor::fromRgbF(float(a.color.redF() + t * (b.color.redF() - a.color.redF())),
                                    float(a.color.greenF() + t * (b.color.greenF() - a.color.greenF())),
                                    float(a.color.blueF() + t * (b.color.blueF() - a.color.blueF())));
        }
    }
    return stops.last().color;
}

bool bandMatches(int freq, Heatmap::BandFilter band)
{
    switch (band) {
    case Heatmap::BandFilter::All:
        return true;
    case Heatmap::BandFilter::Band24:
        return bandFromFrequency(freq) == Band::Band24;
    case Heatmap::BandFilter::Band5:
        return bandFromFrequency(freq) == Band::Band5;
    case Heatmap::BandFilter::Band6:
        return bandFromFrequency(freq) == Band::Band6;
    }
    return true;
}
} // namespace

bool Heatmap::isSignalMetric(Metric metric)
{
    return metric != Metric::ApOverlap;
}

double Heatmap::valueAt(const MeasurementPoint &point, const Settings &settings)
{
    if (settings.metric == Metric::LinkSignal) {
        return point.linkSignalDbm;
    }
    QList<double> values;
    for (const auto &s : point.samples) {
        if (std::isnan(s.signalDbm) || !bandMatches(s.freqMhz, settings.band)) {
            continue;
        }
        if (settings.metric == Metric::BssidSignal) {
            if (s.bssid == settings.bssid) {
                return s.signalDbm;
            }
            continue;
        }
        if (!settings.ssid.isEmpty() && s.ssid != settings.ssid) {
            continue;
        }
        values << s.signalDbm;
    }
    if (settings.metric == Metric::BssidSignal) {
        return NAN;
    }
    std::sort(values.begin(), values.end(), std::greater<>());
    switch (settings.metric) {
    case Metric::StrongestSignal:
        return values.isEmpty() ? NAN : values[0];
    case Metric::SecondSignal:
        return values.size() < 2 ? -100.0 : values[1];
    case Metric::ApOverlap:
        return double(std::count_if(values.cbegin(), values.cend(), [&](double v) {
            return v >= settings.overlapThresholdDbm;
        }));
    default:
        return NAN;
    }
}

QColor Heatmap::colorFor(double value, Metric metric)
{
    return interpolate(value, isSignalMetric(metric) ? signalStops() : countStops());
}

QString Heatmap::formatValue(double value, Metric metric)
{
    if (std::isnan(value)) {
        return u"–"_s;
    }
    if (isSignalMetric(metric)) {
        return i18nc("@label signal strength", "%1 dBm", boundedRound(value));
    }
    return QString::number(boundedRound(value));
}

QImage Heatmap::legend(Metric metric, const QSize &size, const QFont &font, const QColor &textColor)
{
    const qreal dpr = 2.0;
    QImage image(size * dpr, QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font);

    const auto &stops = isSignalMetric(metric) ? signalStops() : countStops();
    const int textHeight = QFontMetrics(font).height();
    const QRectF bar(0, 0, size.width(), size.height() - textHeight - 4);
    QLinearGradient gradient(bar.topLeft(), bar.topRight());
    for (const auto &s : stops) {
        gradient.setColorAt((s.value - stops.first().value) / (stops.last().value - stops.first().value), s.color);
    }
    p.setPen(Qt::NoPen);
    p.setBrush(gradient);
    p.drawRoundedRect(bar, 3, 3);

    p.setPen(textColor);
    for (int i = 0; i < stops.size(); ++i) {
        const double x = bar.width() * (stops[i].value - stops.first().value) / (stops.last().value - stops.first().value);
        QString label = QString::number(qRound(stops[i].value));
        if (i == stops.size() - 1) {
            // The last label carries the unit, so a legend on its own (also in an
            // exported image) is unambiguous.
            label = isSignalMetric(metric) ? i18nc("@label legend unit", "%1 dBm", qRound(stops[i].value))
                                           : i18ncp("@label legend unit, at least this many access points", "%1+ AP", "%1+ APs", qRound(stops[i].value));
        }
        const int w = QFontMetrics(font).horizontalAdvance(label);
        const double tx = std::clamp(x - w / 2.0, 0.0, std::max(0.0, double(size.width() - w)));
        p.drawText(QPointF(tx, size.height() - 2), label);
    }
    return image;
}

QImage Heatmap::render(const QSize &planSize, const QList<MeasurementPoint> &points, const Settings &settings)
{
    if (planSize.isEmpty()) {
        return {};
    }
    struct Sample {
        double x;
        double y;
        double v;
    };
    QList<Sample> samples;
    for (const auto &p : points) {
        const double v = valueAt(p, settings);
        if (!std::isnan(v)) {
            samples << Sample{p.pos.x(), p.pos.y(), v};
        }
    }
    QImage result(planSize, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    if (samples.isEmpty()) {
        return result;
    }

    const double diagonal = std::hypot(planSize.width(), planSize.height());
    const double radius = std::max(10.0, diagonal * settings.radiusFraction);
    const int cell = std::max(3, int(std::max(planSize.width(), planSize.height()) / 250));
    const int gw = (planSize.width() + cell - 1) / cell;
    const int gh = (planSize.height() + cell - 1) / cell;

    QImage grid(gw, gh, QImage::Format_ARGB32_Premultiplied);
    for (int gy = 0; gy < gh; ++gy) {
        auto *line = reinterpret_cast<QRgb *>(grid.scanLine(gy));
        const double y = (gy + 0.5) * cell;
        for (int gx = 0; gx < gw; ++gx) {
            const double x = (gx + 0.5) * cell;
            double weightSum = 0;
            double valueSum = 0;
            double nearest = std::numeric_limits<double>::max();
            double exact = NAN;
            for (const auto &s : std::as_const(samples)) {
                const double d2 = (s.x - x) * (s.x - x) + (s.y - y) * (s.y - y);
                const double d = std::sqrt(d2);
                nearest = std::min(nearest, d);
                if (d > radius) {
                    continue;
                }
                if (d < 1.0) {
                    exact = s.v;
                    break;
                }
                const double w = 1.0 / d2;
                weightSum += w;
                valueSum += w * s.v;
            }
            if (nearest > radius) {
                line[gx] = qRgba(0, 0, 0, 0);
                continue;
            }
            const double value = std::isnan(exact) ? valueSum / weightSum : exact;
            // Fade out towards the edge of the measured area.
            const double t = std::clamp((nearest - radius * 0.55) / (radius * 0.45), 0.0, 1.0);
            const double alpha = 1.0 - t * t * (3 - 2 * t);
            const QColor c = colorFor(value, settings.metric);
            const int a = int(alpha * 255);
            line[gx] = qPremultiply(qRgba(c.red(), c.green(), c.blue(), a));
        }
    }
    QPainter p(&result);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(QRect(0, 0, gw * cell, gh * cell), grid);
    return result;
}
