// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sweephistory.h"

#include <QColor>
#include <QImage>

// The picture of measurements over time, the newest on top.
namespace Waterfall
{
// The plots are dark in every colour scheme: on white, the rare signals would
// disappear.
inline constexpr QColor Background{0, 0, 0};
inline constexpr QColor Foreground{0xd0, 0xd4, 0xd8};
// A measurement fills the time since the one before it, up to this long; a
// longer gap stays empty.
inline constexpr qint64 GapMs = 3000;

QColor withAlpha(QColor color, float alpha);
// One pixel per frequency step, from the newest moment at the top to the
// oldest at the bottom. What shares a row shows its strongest signal.
QImage image(const SweepRecording &recording, qint64 newestMs, qint64 oldestMs, int rows);
}
