// SPDX-License-Identifier: GPL-3.0-or-later
// Opens the main window with a survey loaded and visits every page, so crashes
// in widget code show up under ASan. Optional screenshots for visual review.
#include "handbookwindow.h"
#include "mainwindow.h"
#include "survey.h"

#include <KAboutData>
#include <KLocalizedString>

#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>

class GuiSmokeTest : public QObject
{
    Q_OBJECT

    void snapshot(QWidget *window, const QString &name)
    {
        const QString dir = qEnvironmentVariable("SSQ_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QDir().mkpath(dir);
            window->grab().save(QDir(dir).filePath(name + QStringLiteral(".png")));
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        // Translations from the build tree, as the application itself does.
        KLocalizedString::setApplicationDomain("signalsquirrel");
        KLocalizedString::addDomainLocaleDir("signalsquirrel", QStringLiteral(SSQ_BUILD_LOCALE_DIR));
        KAboutData about(QStringLiteral("signalsquirrel"), QStringLiteral("SignalSquirrel"), QStringLiteral("0"));
        KAboutData::setApplicationData(about);
    }

    void visitAllPages()
    {
        // A small survey with a floor plan, so the heatmap code paths run.
        QTemporaryDir tmp;
        Survey survey;
        QImage plan(400, 300, QImage::Format_ARGB32);
        plan.fill(Qt::white);
        survey.setFloorPlan(plan);
        BssInfo bss;
        bss.bssid = QStringLiteral("02:00:00:00:00:01");
        bss.ssid = QStringLiteral("Smoke");
        bss.freqMhz = 5180;
        bss.channel = 36;
        bss.signalDbm = -55;
        for (int i = 0; i < 6; ++i) {
            bss.signalDbm = -45 - 6 * i;
            survey.addPoint(QPointF(40 + 60 * i, 50 + 35 * i), {bss}, {});
        }
        const QString path = tmp.filePath(QStringLiteral("smoke.ssq"));
        QVERIFY(survey.save(path, nullptr));

        MainWindow window;
        window.resize(1500, 900);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(window.openFile(path));

        auto *tabs = window.findChild<QTabWidget *>();
        QVERIFY(tabs);
        // Give a scan the chance to finish when a real interface exists.
        QTest::qWait(qEnvironmentVariableIntValue("SSQ_SMOKE_WAIT_MS"));
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QTest::qWait(150);
            snapshot(&window,
                     QStringLiteral("tab%1-%2").arg(i).arg(tabs->tabText(i).remove(QLatin1Char('&')).toLower().replace(QLatin1Char(' '), QLatin1Char('-'))));
        }

        // Channels page: every band.
        tabs->setCurrentIndex(2);
        for (auto *combo : window.findChildren<QComboBox *>()) {
            if (combo->count() == 3 && combo->itemText(0).startsWith(QStringLiteral("2.4"))) {
                for (int b = 0; b < 3; ++b) {
                    combo->setCurrentIndex(b);
                    Q_EMIT combo->activated(b);
                    QTest::qWait(150);
                    snapshot(&window, QStringLiteral("channels-band%1").arg(b));
                }
            }
        }
        // The handbook window, at a topic and while searching.
        HandbookWindow *handbook = window.showHandbook();
        QVERIFY(handbook);
        QVERIFY(QTest::qWaitForWindowExposed(handbook));
        snapshot(handbook, QStringLiteral("handbook-contents"));
        handbook->showTopic(QStringLiteral("ch-heatmap"));
        handbook->searchField()->setText(QStringLiteral("dBm"));
        handbook->findNext();
        QTest::qWait(100);
        snapshot(handbook, QStringLiteral("handbook-search"));
        QCOMPARE(window.showHandbook(), handbook); // one window, raised again

        // Do not ask to save on close.
        window.findChild<Survey *>()->setModified(false);
    }
};

QTEST_MAIN(GuiSmokeTest)
#include "guismoketest.moc"
