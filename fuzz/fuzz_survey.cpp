// SPDX-License-Identifier: GPL-3.0-or-later
// Survey files are exchanged between colleagues and customers: untrusted input.
#include "diagnostics.h"
#include "heatmap.h"
#include "survey.h"

#include <QGuiApplication>

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerInitialize(int *, char ***)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // Qt may rewrite argc/argv; give it its own copy, never libFuzzer's.
    static int qtArgc = 1;
    static char qtName[] = "fuzz_survey";
    static char *qtArgv[] = {qtName, nullptr};
    static QGuiApplication app(qtArgc, qtArgv);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    Survey survey;
    QString error;
    if (!survey.loadFromData(QByteArray(reinterpret_cast<const char *>(data), qsizetype(size)), &error)) {
        return 0;
    }
    // Round trip: what we load must save and load again with the same content.
    const QByteArray saved = survey.saveToData();
    Survey again;
    if (!again.loadFromData(saved, &error)) {
        __builtin_trap();
    }
    if (again.points().size() != survey.points().size() || again.catalogue().size() != survey.catalogue().size()) {
        __builtin_trap();
    }

    // Everything the UI does with a freshly opened survey.
    (void)survey.ssids();
    Heatmap::Settings settings;
    for (const auto &p : survey.points()) {
        (void)Heatmap::valueAt(p, settings);
    }
    const QSize plan = survey.floorPlan().size();
    if (!plan.isEmpty() && plan.width() * qint64(plan.height()) <= 512 * 512) {
        (void)Heatmap::render(plan, survey.points(), settings);
    }
    (void)Diagnostics::analyse(survey.catalogue(), survey.points(), {}, {}, -67);
    return 0;
}
