// SPDX-License-Identifier: GPL-3.0-or-later
#include "installationcheck.h"
#include "handbookwindow.h"
#include "language.h"
#include "mainwindow.h"
#include "survey.h"

#include <KLocalizedString>

#include <QApplication>
#include <QImage>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

int checkInstalledApplication(QApplication &app)
{
    auto require = [](bool ok, const char *description) {
        if (!ok) {
            // Report even when the distribution suppresses Qt logging.
            // The check is already failing; a closed diagnostic stream cannot
            // change its result, so deliberately ignore the write status.
            static_cast<void>(std::fprintf(stderr, "Installation check failed: %s\n", description));
        }
        return ok;
    };
    // Locate installed assets rather than accepting the embedded icon fallback.
    for (const auto &path : {QStringLiteral("applications/com.infodatek.signalsquirrel.desktop"),
                             QStringLiteral("metainfo/com.infodatek.signalsquirrel.metainfo.xml"),
                             QStringLiteral("locale/nl/LC_MESSAGES/signalsquirrel.mo")}) {
        if (!require(!QStandardPaths::locate(QStandardPaths::GenericDataLocation, path).isEmpty(), qPrintable(path))) {
            return 1;
        }
    }
    const auto iconPath =
        QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("icons/hicolor/256x256/apps/com.infodatek.signalsquirrel.png"));
    if (!require(!QImage(iconPath).isNull(), "installed PNG icon")) {
        return 1;
    }
    QTemporaryDir temp;
    if (!require(temp.isValid(), "temporary survey directory")) {
        return 1;
    }
    const auto language = qEnvironmentVariable("SSQ_CHECK_LANGUAGE");
    if (!language.isEmpty()
        && !require(i18nc("@title:tab", "Networks") == (language == QStringLiteral("nl") ? QStringLiteral("Netwerken") : QStringLiteral("Networks")),
                    "installed application translation")) {
        return 1;
    }
    Survey survey;
    QImage plan(160, 120, QImage::Format_ARGB32);
    plan.fill(Qt::white);
    survey.setFloorPlan(plan);
    survey.setName(QStringLiteral("Installation check"));
    BssInfo bss;
    bss.bssid = QStringLiteral("02:00:00:00:00:01");
    bss.ssid = QStringLiteral("Synthetic");
    bss.signalDbm = -50;
    bss.freqMhz = 2412;
    survey.addPoint(QPointF(40, 30), {bss}, {});
    const auto path = temp.filePath(QStringLiteral("check.ssq"));
    QString error;
    if (!require(survey.save(path, &error), qPrintable(error))) {
        return 1;
    }
    Survey reopened;
    if (!require(reopened.load(path, &error), qPrintable(error))
        || !require(reopened.points().size() == 1 && reopened.floorPlan().convertToFormat(plan.format()) == plan, "survey round trip")) {
        return 1;
    }
    if (!require(QMimeDatabase().mimeTypeForFile(path).name() == QStringLiteral("application/x-signalsquirrel"), "installed MIME registration")) {
        return 1;
    }
    MainWindow window;
    window.show();
    if (!require(window.openFile(path), "open saved survey in the window")) {
        return 1;
    }
    auto *tabs = window.findChild<QTabWidget *>();
    if (!require(tabs && tabs->count() >= 5, "main window pages")) {
        return 1;
    }
    // Exercise drawing and event processing in the installed executable.
    int page = 0;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &window, [&]() {
        if (page < tabs->count()) {
            tabs->setCurrentIndex(page++);
            if (!require(!window.grab().isNull(), "render window")) {
                app.exit(1);
            }
        } else {
            auto *handbook = window.showHandbook();
            if (!require(handbook && !handbook->grab().isNull(), "render handbook")) {
                app.exit(1);
                return;
            }
            if (!require(handbook->language() == Language::handbookLanguage(), "handbook language")) {
                app.exit(1);
                return;
            }
            static_cast<void>(std::puts("Installation check passed: assets, survey round trip, pages and handbook"));
            app.exit(0);
        }
    });
    timer.start(150);
    return app.exec();
}
