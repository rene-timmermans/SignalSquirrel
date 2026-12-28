// SPDX-License-Identifier: GPL-3.0-or-later
#include "waterfall.h"
#include "channelaxis.h"

#include <algorithm>
#include <array>

namespace
{
// The colours run over the range where signals are.
constexpr float ColdDbm = -97;
constexpr float HotDbm = -45;
constexpr int Shades = 256;

const std::array<QRgb, Shades> &shades()
{
    static const std::array<QRgb, Shades> table = [] {
        const QList<QColor> stops{Waterfall::Background,
                                  QColor(0x10, 0x28, 0xd8),
                                  QColor(0x10, 0xa8, 0x50),
                                  QColor(0xc8, 0xe0, 0x20),
                                  QColor(0xff, 0x90, 0x10),
                                  QColor(0xe8, 0x20, 0x20)};
        std::array<QRgb, Shades> result{};
        for (size_t i = 0; i < result.size(); ++i) {
            result.at(i) = ChannelAxis::gradient(stops, double(i) / (Shades - 1)).rgb();
        }
        return result;
    }();
    return table;
}
}

QColor Waterfall::withAlpha(QColor color, float alpha)
{
    color.setAlphaF(alpha);
    return color;
}

QImage Waterfall::image(const SweepRecording &recording, qint64 newestMs, qint64 oldestMs, int rows)
{
    if (recording.isEmpty() || rows <= 0 || newestMs <= oldestMs) {
        return {};
    }
    const auto &entries = recording.entries();
    const auto width = entries.first().dbm.size();
    QList<float> strongest(width * rows, ColdDbm);
    const auto rowOf = [&](qint64 timeMs) {
        return double(newestMs - timeMs) / double(newestMs - oldestMs) * rows;
    };
    const auto last = recording.firstAfter(newestMs);
    for (auto i = recording.firstAfter(oldestMs); i < last; ++i) {
        const auto &entry = entries.at(i);
        const qint64 before = i > 0 ? std::max(entries.at(i - 1).timeMs, entry.timeMs - GapMs) : entry.timeMs - 1;
        const int top = std::clamp(int(rowOf(entry.timeMs)), 0, rows - 1);
        const int bottom = std::clamp(int(rowOf(before)), top + 1, std::max(top + 1, rows));
        for (int row = top; row < bottom; ++row) {
            float *out = strongest.data() + row * width;
            for (qsizetype x = 0; x < width; ++x) {
                out[x] = std::max(out[x], entry.dbm.at(x));
            }
        }
    }
    QImage result(int(width), rows, QImage::Format_RGB32);
    const auto &table = shades();
    for (int row = 0; row < rows; ++row) {
        auto *out = reinterpret_cast<QRgb *>(result.scanLine(row));
        const float *in = strongest.constData() + row * width;
        for (qsizetype x = 0; x < width; ++x) {
            const float shade = (in[x] - ColdDbm) / (HotDbm - ColdDbm) * (Shades - 1);
            out[x] = table.at(size_t(std::clamp(shade, 0.0f, float(Shades - 1))));
        }
    }
    return result;
}
