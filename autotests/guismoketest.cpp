// SPDX-License-Identifier: GPL-3.0-or-later
// Opens the main window with a survey loaded and visits every page, so crashes
// in widget code show up under ASan. Optional screenshots for visual review.
#include "devicescanner.h"
#include "devicesview.h"
#include "handbookwindow.h"
#include "mainwindow.h"
#include "networkmodel.h"
#include "survey.h"

#include <KAboutData>
#include <KActionCollection>
#include <KLocalizedString>
#include <KStandardAction>

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QLineEdit>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>

// Index of the tab with this (untranslated) title.
int tabIndex(QTabWidget *tabs, const char *title)
{
    const QString wanted = i18nc("@title:tab", title);
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i).remove(QLatin1Char('&')) == wanted) {
            return i;
        }
    }
    return -1;
}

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
        // Never read or write the user's own window and dock layout.
        QStandardPaths::setTestModeEnabled(true);
        // Translations from the build tree, as the application itself does.
        KLocalizedString::setApplicationDomain("signalsquirrel");
        KLocalizedString::addDomainLocaleDir("signalsquirrel", QStringLiteral(SSQ_BUILD_LOCALE_DIR));
        KAboutData about(QStringLiteral("signalsquirrel"), QStringLiteral("SignalSquirrel"), QStringLiteral("0"));
        KAboutData::setApplicationData(about);
    }

    void startsOnNetworks()
    {
        // KMainWindow deletes itself on close, which is also when it saves its
        // layout; so the windows here live on the heap.
        QPointer<MainWindow> window = new MainWindow;
        window->resize(1200, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *tabs = window->findChild<QTabWidget *>();
        QVERIFY(tabs);
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(tabs->tabText(0).remove(QLatin1Char('&')), i18nc("@title:tab", "Networks"));
        QCOMPARE(tabs->tabText(1).remove(QLatin1Char('&')), i18nc("@title:tab", "Analysis"));
        QCOMPARE(tabs->tabText(2).remove(QLatin1Char('&')), i18nc("@title:tab", "Devices"));
        const int survey = tabIndex(tabs, "Site Survey");
        QCOMPARE(survey, 3);

        // The survey panels only appear next to the floor plan.
        const auto docks = window->findChildren<QDockWidget *>();
        QVERIFY(!docks.isEmpty());
        for (auto *dock : docks) {
            QVERIFY2(!dock->isVisible(), qPrintable(dock->objectName()));
        }
        // Measure Mode takes the user to the floor plan, panels included.
        QAction *measure = window->actionCollection()->action(QStringLiteral("measure_mode"));
        QVERIFY(measure);
        measure->setChecked(true);
        QCOMPARE(tabs->currentIndex(), survey);
        for (auto *dock : docks) {
            QVERIFY2(dock->isVisible(), qPrintable(dock->objectName()));
        }

        // No What's This texts exist, so the command is not offered.
        QAction *whatsThis = window->actionCollection()->action(KStandardAction::name(KStandardAction::WhatsThis));
        QVERIFY(!whatsThis || !whatsThis->isVisible());

        // Leave on another page: KMainWindow saves the panels as hidden, but
        // after a restart they must come back on the survey page.
        tabs->setCurrentIndex(tabIndex(tabs, "Channels"));
        for (auto *dock : docks) {
            QVERIFY(!dock->isVisible());
        }
        window->close();
        QTRY_VERIFY(window.isNull());

        QPointer<MainWindow> restarted = new MainWindow;
        restarted->show();
        QVERIFY(QTest::qWaitForWindowExposed(restarted));
        auto *restartedTabs = restarted->findChild<QTabWidget *>();
        QCOMPARE(restartedTabs->currentIndex(), 0);
        restartedTabs->setCurrentIndex(survey);
        for (auto *dock : restarted->findChildren<QDockWidget *>()) {
            QVERIFY2(dock->isVisible(), qPrintable(dock->objectName()));
        }
        restarted->close();
        QTRY_VERIFY(restarted.isNull());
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

        // Devices page: with SSQ_DEVICE_SCAN unset (a manual run) the page
        // scans the real network; wait for it so the screenshot shows devices.
        if (auto *devices = window.findChild<DevicesView *>(); devices && devices->scanner()->isRunning()) {
            QSignalSpy done(devices->scanner(), &DeviceScanner::finished);
            QVERIFY(done.wait(30000));
            tabs->setCurrentWidget(devices);
            QTest::qWait(150);
            snapshot(&window, QStringLiteral("devices-scanned"));
        }

        // Channels page: every band.
        tabs->setCurrentIndex(tabIndex(tabs, "Channels"));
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

    void networkNamesAreNotRenderedAsRichText()
    {
        // A name from mDNS or NetBIOS with tags: the tooltip shows the tags.
        DeviceModel model;
        NetworkDevice device;
        device.address = QHostAddress(QStringLiteral("192.168.1.20"));
        device.netbiosName = QStringLiteral("<h1>FAKE</h1>");
        device.mdnsHost = QStringLiteral("<img src=x>");
        model.setDevices({device});
        const QString tip = model.data(model.index(0, DeviceModel::Name), Qt::ToolTipRole).toString();
        QVERIFY(Qt::mightBeRichText(tip));
        QVERIFY(tip.contains(QStringLiteral("&lt;h1&gt;FAKE&lt;/h1&gt;")));
        QVERIFY(!tip.contains(QStringLiteral("<h1>")));
        QVERIFY(!tip.contains(QStringLiteral("<img")));
    }

    void networkModelKeepsRowsAcrossRescans()
    {
        auto bss = [](const char *bssid, double signal) {
            BssInfo b;
            b.bssid = QString::fromLatin1(bssid);
            b.ssid = QStringLiteral("Example");
            b.signalDbm = signal;
            return b;
        };
        NetworkModel model;
        model.setResults({bss("02:00:00:00:00:01", -50), bss("02:00:00:00:00:02", -60), bss("02:00:00:00:00:03", -70)});
        const QPersistentModelIndex kept(model.index(2, NetworkModel::Bssid));
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);

        // One AP disappears, one is new, one changes its signal.
        model.setResults({bss("02:00:00:00:00:03", -65), bss("02:00:00:00:00:04", -80), bss("02:00:00:00:00:01", -52)});
        QCOMPARE(resets.count(), 0);
        QCOMPARE(model.rowCount(), 3);
        QVERIFY(kept.isValid());
        QCOMPARE(kept.data(NetworkModel::BssidRole).toString(), QStringLiteral("02:00:00:00:00:03"));
        QCOMPARE(model.results().at(kept.row()).signalDbm, -65.0);
        QStringList bssids;
        for (const auto &b : model.results()) {
            bssids << b.bssid;
        }
        bssids.sort();
        QCOMPARE(bssids, QStringList({QStringLiteral("02:00:00:00:00:01"), QStringLiteral("02:00:00:00:00:03"), QStringLiteral("02:00:00:00:00:04")}));
    }
};

QTEST_MAIN(GuiSmokeTest)
#include "guismoketest.moc"
