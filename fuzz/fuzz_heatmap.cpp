// SPDX-License-Identifier: GPL-3.0-or-later
// Heatmap interpolation with arbitrary point layouts, values and settings.
#include "heatmap.h"

#include <QGuiApplication>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Qt may rewrite argc/argv; give it its own copy, never libFuzzer's.
    static int qtArgc = 1;
    static char qtName[] = "fuzz_heatmap";
    static char *qtArgv[] = {qtName, nullptr};
    static QGuiApplication app(qtArgc, qtArgv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 4) {
        return 0;
    }
    const QSize plan(1 + data[0] % 96, 1 + data[1] % 96);
    Heatmap::Settings s;
    s.metric = Heatmap::Metric(data[2] % 5);
    s.band = Heatmap::BandFilter(data[3] % 4);
    s.ssid = (data[2] & 0x80) ? QStringLiteral("A") : QString();
    s.bssid = QStringLiteral("02:00:00:00:00:01");
    s.radiusFraction = (data[3] >> 2) / 63.0;

    QList<MeasurementPoint> points;
    // 13 bytes per point: x(4 float) y(4 float) signal(4 float) flags(1)
    for (size_t off = 4; off + 13 <= size && points.size() < 64; off += 13) {
        float x;
        float y;
        float v;
        std::memcpy(&x, data + off, 4);
        std::memcpy(&y, data + off + 4, 4);
        std::memcpy(&v, data + off + 8, 4);
        const uint8_t flags = data[off + 12];
        // Known issue SSQ-003: values outside the int range hit UB in qRound().
        // Keep fuzzing everything else; drop this guard with the fix.
        if (!(std::fabs(v) < 1e9f)) {
            v = std::isnan(v) ? v : std::copysign(1e9f, v);
        }
        MeasurementPoint p;
        p.id = int(points.size()) + 1;
        p.pos = QPointF(x, y);
        p.linkSignalDbm = v;
        p.samples << SurveySample{(flags & 1) ? QStringLiteral("02:00:00:00:00:01") : QStringLiteral("02:00:00:00:00:02"),
                                  (flags & 2) ? QStringLiteral("A") : QStringLiteral("B"),
                                  (flags & 4) ? 2437 : 5200,
                                  v};
        points << p;
    }
    for (const auto &p : points) {
        const double value = Heatmap::valueAt(p, s);
        (void)Heatmap::colorFor(value, s.metric);
        (void)Heatmap::formatValue(value, s.metric);
    }
    const QImage img = Heatmap::render(plan, points, s);
    if (img.size() != plan) {
        __builtin_trap();
    }
    return 0;
}
