// SPDX-License-Identifier: GPL-3.0-or-later
// Opens the main window with a survey loaded and visits every page, so crashes
// in widget code show up under ASan. Optional screenshots for visual review.
#include "aboutdialog.h"
#include "channelgraph.h"
#include "channelrating.h"
#include "configsync.h"
#include "devicescanner.h"
#include "devicesview.h"
#include "fakeanalyzer.h"
#include "floorplanview.h"
#include "handbookwindow.h"
#include "heatmappanel.h"
#include "language.h"
#include "loopback.h"
#include "mainwindow.h"
#include "networkmodel.h"
#include "nl80211.h"
#include "roamingmonitor.h"
#include "scanner.h"
#include "signalchart.h"
#include "signalhistory.h"
#include "spectrumview.h"
#include "speedtestview.h"
#include "survey.h"
#include "sweepnavigator.h"
#include "sweepview.h"
#include "testhttpserver.h"
#include "timegraph.h"
#include "wifitypes.h"

#include <KAboutData>
#include <KActionCollection>
#include <KColorScheme>
#include <KConfigGroup>
#include <KIconTheme>
#include <KLocalizedString>
#include <KMessageWidget>
#include <KSelectAction>
#include <KSharedConfig>
#include <KSqueezedTextLabel>
#include <KStandardAction>
#include <KStandardGuiItem>

#ifndef Q_OS_WIN
#include <NetworkManagerQt/Manager>
#endif

#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHelpEvent>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPdfWriter>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>
#include <QTreeWidget>

#include <algorithm>
#include <cmath>
#include <tuple>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

// Stands in for the Wi-Fi hardware: a scan starts nowhere and ends when the
// test sends the monitor's "results ready" for the interface. Everything else
// is the real Scanner.
class FakeScanner : public Scanner
{
public:
    using Scanner::Scanner;
    int starts = 0;
    QList<BssInfo> results;

protected:
    void startScan() override
    {
        ++starts;
    }
    QList<BssInfo> readResults(QString *) const override
    {
        return results;
    }
};

WifiInterface fakeInterface(int ifindex, const char *name)
{
    WifiInterface iface;
    iface.ifindex = ifindex;
    iface.name = QString::fromLatin1(name);
    iface.ssid = QStringLiteral("Example");
    return iface;
}

// A survey file with a floor plan and the given number of points.
QString writeSurvey(const QTemporaryDir &dir, const char *name, int points)
{
    Survey survey;
    QImage plan(400, 300, QImage::Format_ARGB32);
    plan.fill(Qt::white);
    survey.setFloorPlan(plan);
    BssInfo bss;
    bss.bssid = QStringLiteral("02:00:00:00:00:01");
    bss.ssid = QStringLiteral("Example");
    bss.freqMhz = 5180;
    bss.channel = 36;
    for (int i = 0; i < points; ++i) {
        bss.signalDbm = -45 - 5 * i;
        survey.addPoint(QPointF(40 + 50 * i, 60), {bss}, {});
    }
    const QString path = dir.filePath(QString::fromLatin1(name));
    return survey.save(path, nullptr) ? path : QString();
}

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
public:
    static void initMain()
    {
        if (qEnvironmentVariableIsSet("SSQ_SCREENSHOT_THEME")) {
            KIconTheme::initTheme();
        }
    }

private:
    // Narrowest window every page must allow, Site Survey docks included.
    static constexpr int MaxMinimumWidth = 820;

    void snapshot(QWidget *window, const QString &name)
    {
        const QString dir = qEnvironmentVariable("SSQ_SCREENSHOT_DIR");
        if (!dir.isEmpty()) {
            QDir().mkpath(dir);
            window->grab().save(QDir(dir).filePath(name + QStringLiteral(".png")));
        }
    }

    // The window with fake hardware; the test changes m_ifaces to plug adapters.
    QList<WifiInterface> m_ifaces;
    FakeScanner *m_scanner = nullptr;
    // Arguments of the restart after a language change; the test does not start anything.
    QList<QStringList> m_restarts;
    // What the driver measures per channel.
    QList<ChannelSurvey> m_surveys;
    // Never the analyser of this computer.
    FakeAnalyzer m_analyzer;

    // Clicks the button with this text in the next modal dialog.
    static void answerNextDialog(const QString &button)
    {
        auto *timer = new QTimer;
        timer->setInterval(20);
        QObject::connect(timer, &QTimer::timeout, timer, [timer, button] {
            QWidget *dialog = QApplication::activeModalWidget();
            if (!dialog) {
                return;
            }
            for (auto *b : dialog->findChildren<QPushButton *>()) {
                if (b->text().remove(QLatin1Char('&')) == QString(button).remove(QLatin1Char('&'))) {
                    timer->deleteLater();
                    b->click();
                    return;
                }
            }
        });
        timer->start();
    }

    // Four minutes in 2.4 GHz that never happened: access points on channels 1,
    // 6 and 11 that send in short bursts, and Bluetooth all over the band.
    static void addOfficeSweeps(SweepGraph *graph, qint64 endMs)
    {
        QRandomGenerator random(713);
        const struct {
            double mhz;
            double dbm;
            double bursts; // chance that one starts, per step
        } radios[] = {{2412, -66, 0.09}, {2437, -52, 0.10}, {2462, -68, 0.08}};
        constexpr int StepMs = 550;
        constexpr int Sweeps = 4 * 60 * 1000 / StepMs;
        for (int t = 0; t < Sweeps; ++t) {
            Sweep s{2400000, 333300, QList<float>(285)};
            for (float &dbm : s.dbm) {
                dbm = float(-106 + random.bounded(5.0));
            }
            const auto raise = [&s](qsizetype i, double dbm) {
                if (i >= 0 && i < s.dbm.size()) {
                    s.dbm[i] = std::max(s.dbm.at(i), float(dbm));
                }
            };
            for (const auto &radio : radios) {
                int left = 0;
                double level = 0;
                for (qsizetype i = 0; i < s.dbm.size(); ++i) {
                    const double away = std::abs(s.mhzAt(double(i)) - radio.mhz) / 10;
                    if (left == 0 && random.bounded(1.0) < radio.bursts) {
                        left = 1 + random.bounded(4);
                        level = radio.dbm - 38 * std::pow(random.bounded(1.0), 0.8);
                    }
                    if (left > 0) {
                        --left;
                        if (away < 1) {
                            raise(i, level - 16 * away * away - random.bounded(4.0));
                        }
                    }
                }
            }
            // Beacons on channel 6 come round a little later in every sweep.
            for (int wave = 0; wave < 2; ++wave) {
                const double mhz = 2429 + std::fmod(t * 0.62 + wave * 8.5, 17.0);
                const auto at = qsizetype((mhz - 2400) / 0.3333);
                for (int i = 0; i < 6; ++i) {
                    const double away = (s.mhzAt(double(at + i)) - 2437) / 10;
                    raise(at + i, -57 - 22 * away * away - random.bounded(6.0));
                }
            }
            for (int hop = 3 + random.bounded(7); hop > 0; --hop) {
                const int at = 6 + 3 * random.bounded(79);
                const double dbm = -44 - 50 * std::sqrt(random.bounded(1.0));
                raise(at, dbm);
                raise(at + 1, dbm - random.bounded(12.0));
            }
            graph->add(s, endMs - qint64(Sweeps - 1 - t) * StepMs);
        }
    }

    MainWindow *fakeWindow()
    {
        MainWindow::Backend backend;
        backend.createScanner = [this](Nl80211Monitor *monitor, QObject *parent) {
            m_scanner = new FakeScanner(monitor, parent);
            return m_scanner;
        };
        backend.interfaces = [this](QString *) {
            return m_ifaces;
        };
        backend.restart = [this](const QStringList &arguments) {
            m_restarts.append(arguments);
            return true;
        };
        backend.analyzers = m_analyzer.backend();
        backend.channelSurveys = [this](int) {
            return m_surveys;
        };
        backend.exampleOnFirstStart = false;
        auto *window = new MainWindow(backend);
        window->resize(1200, 800);
        window->show();
        return window;
    }

    // Ends the running scan as the kernel would.
    void finishScan(MainWindow *window, int ifindex)
    {
        Q_EMIT window->findChild<Nl80211Monitor *>()->scanResultsReady(ifindex);
    }

    static QList<BssInfo> someResults()
    {
        BssInfo b;
        b.bssid = QStringLiteral("02:00:00:00:00:02");
        b.ssid = QStringLiteral("Example");
        b.freqMhz = 2412;
        b.channel = 1;
        b.signalDbm = -50;
        return {b};
    }

    static void discard(MainWindow *window)
    {
        window->findChild<Survey *>()->setModified(false);
        delete window;
    }

private Q_SLOTS:
    void initTestCase()
    {
        // Never read or write the user's own window and dock layout.
        QStandardPaths::setTestModeEnabled(true);
        // Start from nothing: a run that failed halfway leaves its layout behind,
        // and the first case checks what a fresh installation shows.
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/signalsquirrelrc"));
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/signalsquirrelstaterc"));
        // Translations from the build tree, as the application itself does.
        KLocalizedString::setApplicationDomain("signalsquirrel");
        KLocalizedString::addDomainLocaleDir("signalsquirrel", QStringLiteral(SSQ_BUILD_LOCALE_DIR));
        KAboutData about(QStringLiteral("signalsquirrel"), QStringLiteral("SignalSquirrel"), QStringLiteral("0"));
        QPixmap logo(64, 64);
        logo.fill(Qt::darkMagenta);
        about.setProgramLogo(QIcon(logo));
        KAboutData::setApplicationData(about);
        QFile::remove(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/signal-shapes.json"));
        // The example of a first start is tested on its own, in firstStartOpensTheExample().
        KSharedConfig::openConfig()->group(QStringLiteral("General")).writeEntry("ExampleShown", true);
        writeConfigNow(*KSharedConfig::openConfig());
    }

    void windowCanBeMadeNarrow()
    {
        // No page, panel or status text may hold the window wide: the widest
        // page counts on every page, because the pages share one stack.
        m_ifaces = {fakeInterface(4300, "wlfake0")};
        MainWindow *window = fakeWindow();
        window->resize(1200, 760);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *tabs = window->findChild<QTabWidget *>();
        // The longest SSID there is, in the status bar.
        auto *status = window->findChild<KSqueezedTextLabel *>();
        QVERIFY(status);
        status->setText(QStringLiteral("wlfake0: %1 · 02:00:00:00:00:01 · channel 149 · -54 dBm · 2401 Mbit/s").arg(QString(32, QLatin1Char('W'))));
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            QApplication::processEvents();
            // A long text wraps or is cut off; it never sets the window width.
            for (auto *label : window->findChildren<QLabel *>()) {
                if (label->isVisible() && label->sizePolicy().horizontalPolicy() != QSizePolicy::Ignored && !label->wordWrap()
                    && !qobject_cast<KSqueezedTextLabel *>(label)) {
                    QVERIFY2(label->minimumSizeHint().width() <= 300, qPrintable(label->text()));
                }
            }
            QVERIFY2(window->minimumSizeHint().width() <= MaxMinimumWidth,
                     qPrintable(QStringLiteral("%1: %2").arg(tabs->tabText(i)).arg(window->minimumSizeHint().width())));
        }

        // The heatmap panel shrinks again after it was wide: its legend is
        // drawn as wide as the panel, but does not set its minimum.
        tabs->setCurrentIndex(tabIndex(tabs, "Site Survey"));
        auto *dock = window->findChild<QDockWidget *>(QStringLiteral("heatmapDock"));
        QVERIFY(dock && dock->isVisible());
        window->resizeDocks({dock}, {650}, Qt::Horizontal);
        QTRY_VERIFY(dock->width() >= 600);
        window->resizeDocks({dock}, {280}, Qt::Horizontal);
        QTRY_VERIFY2(dock->width() <= std::max(280, dock->minimumSizeHint().width()) + 2, qPrintable(QString::number(dock->width())));
        QVERIFY(dock->minimumSizeHint().width() < 400);

        // In a normal window the channel table shows all its columns.
        window->resize(1280, 760);
        tabs->setCurrentIndex(tabIndex(tabs, "Channels"));
        auto *ratings = tabs->currentWidget()->findChild<ChannelRatingView *>();
        QVERIFY(ratings);
        QTRY_VERIFY(ratings->isVisible());
        QApplication::processEvents();
        QVERIFY(!ratings->horizontalScrollBar()->isVisible());

        // Rows of controls continue on a next line instead of holding the page wide.
        window->resize(window->minimumSizeHint().width(), 760);
        tabs->setCurrentIndex(tabIndex(tabs, "Channels"));
        QApplication::processEvents();
        auto *hidden = tabs->currentWidget()->findChild<QCheckBox *>();
        auto *band = tabs->currentWidget()->findChild<QComboBox *>();
        QVERIFY(hidden && band);
        QTRY_VERIFY(hidden->mapTo(window, QPoint()).y() > band->mapTo(window, QPoint()).y());
        QVERIFY(hidden->mapTo(window, QPoint()).x() + hidden->width() <= window->width());
        discard(window);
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

    void measurementCompletesWithFakeScanner()
    {
        // Control for the cases below: the fake hardware records a point.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        finishScan(window, 4100); // the scan started when the interface was chosen
        auto *survey = window->findChild<Survey *>();
        m_scanner->results = someResults();

        const int starts = m_scanner->starts;
        Q_EMIT window->findChild<FloorPlanView *>()->measureRequested(QPointF(100, 100));
        QCOMPARE(m_scanner->starts, starts + 1);
        finishScan(window, 4100);
        QCOMPARE(survey->points().size(), 3);
        QVERIFY(window->actionCollection()->action(QStringLiteral("delete_point"))->isEnabled()); // the new point is selected
        discard(window);
    }

    void measurementDoesNotLandInAnotherSurvey_data()
    {
        QTest::addColumn<bool>("open");
        QTest::newRow("new") << false;
        QTest::newRow("open") << true;
    }

    void measurementDoesNotLandInAnotherSurvey()
    {
        // Review B1: a measurement still waiting for its scan is dropped by New
        // and Open; review B7: so is the selected point.
        QFETCH(bool, open);
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        finishScan(window, 4100);
        auto *survey = window->findChild<Survey *>();
        auto *view = window->findChild<FloorPlanView *>();
        QAction *deletePoint = window->actionCollection()->action(QStringLiteral("delete_point"));

        Q_EMIT view->pointActivated(survey->points().first().id);
        QVERIFY(deletePoint->isEnabled());
        Q_EMIT view->measureRequested(QPointF(100, 100));

        if (open) {
            QVERIFY(window->openFile(writeSurvey(tmp, "b.ssq", 1)));
        } else {
            window->actionCollection()->action(KStandardAction::name(KStandardAction::New))->trigger();
        }
        QVERIFY(!deletePoint->isEnabled());
        m_scanner->results = someResults();
        finishScan(window, 4100);
        QCOMPARE(survey->points().size(), open ? 1 : 0);
        discard(window);
    }

    void languageRestartKeepsUnsavedWork_data()
    {
        QTest::addColumn<bool>("save");
        QTest::newRow("save") << true;
        QTest::newRow("cancel") << false;
    }

    void languageRestartKeepsUnsavedWork()
    {
        // Review B8: a language change restarts the application; unsaved
        // changes are saved first when asked, and Cancel keeps the window
        // and the changes without restarting.
        QFETCH(bool, save);
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        const QString path = writeSurvey(tmp, "a.ssq", 2);
        QVERIFY(window->openFile(path));
        finishScan(window, 4100);
        auto *survey = window->findChild<Survey *>();
        Q_EMIT window->findChild<FloorPlanView *>()->measureRequested(QPointF(100, 100));
        m_scanner->results = someResults();
        finishScan(window, 4100);
        QCOMPARE(survey->points().size(), 3);
        QVERIFY(survey->isModified());

        const QString original = Language::current();
        auto *language = qobject_cast<KSelectAction *>(window->actionCollection()->action(QStringLiteral("options_language")));
        QVERIFY(language);
        QAction *other = nullptr;
        for (QAction *item : language->actions()) {
            if (item->data().toString() != original) {
                other = item;
            }
        }
        QVERIFY(other);
        m_restarts.clear();
        QPointer<MainWindow> alive = window;
        answerNextDialog(i18nc("@action:button", "Restart Now"));
        QTimer::singleShot(300, [save] {
            answerNextDialog(save ? KStandardGuiItem::save().text() : KStandardGuiItem::cancel().text());
        });
        Q_EMIT language->actionTriggered(other);
        Language::setCurrent(original);

        if (save) {
            QCOMPARE(m_restarts, QList<QStringList>{QStringList{path}});
            Survey reopened;
            QString error;
            QVERIFY2(reopened.load(path, &error), qPrintable(error));
            QCOMPARE(reopened.points().size(), 3);
            QTRY_VERIFY(alive.isNull() || !alive->isVisible());
        } else {
            QVERIFY(m_restarts.isEmpty());
            QVERIFY(alive && alive->isVisible());
            QVERIFY(survey->isModified());
            QCOMPARE(survey->points().size(), 3);
        }
        if (alive) {
            discard(alive);
        }
    }

    void listsSortByValueAndIgnoreCase()
    {
        // Review N14: the measurement details sort channels and signals by
        // number ("6" before "100", "-100 dBm" before "-60 dBm"), and names in
        // the details and on Networks without regard to case.
        QTemporaryDir tmp;
        Survey source;
        QImage plan(400, 300, QImage::Format_ARGB32);
        plan.fill(Qt::white);
        source.setFloorPlan(plan);
        QList<BssInfo> seen;
        const struct {
            const char *ssid;
            int freq;
            double signal;
        } rows[] = {{"Zeta", 2437, -100}, {"alpha", 5500, -60}, {"beta", 5180, -45}};
        int i = 0;
        for (const auto &r : rows) {
            BssInfo b;
            b.bssid = QStringLiteral("02:00:00:00:00:0%1").arg(++i);
            b.ssid = QString::fromLatin1(r.ssid);
            b.freqMhz = r.freq;
            b.channel = channelFromFrequency(r.freq);
            b.signalDbm = r.signal;
            seen << b;
        }
        source.addPoint(QPointF(50, 50), seen, {});
        const QString path = tmp.filePath(QStringLiteral("sort.ssq"));
        QVERIFY(source.save(path, nullptr));

        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(path));
        auto *survey = window->findChild<Survey *>();
        Q_EMIT window->findChild<FloorPlanView *>()->pointActivated(survey->points().first().id);
        auto *details = window->findChild<QTreeWidget *>(QStringLiteral("pointDetails"));
        QVERIFY(details);
        QCOMPARE(details->topLevelItemCount(), 3);
        const auto column = [details](int c) {
            QStringList values;
            for (int row = 0; row < details->topLevelItemCount(); ++row) {
                values << details->topLevelItem(row)->text(c);
            }
            return values;
        };
        details->sortByColumn(2, Qt::AscendingOrder);
        QCOMPARE(column(2), (QStringList{QStringLiteral("6"), QStringLiteral("36"), QStringLiteral("100")}));
        details->sortByColumn(3, Qt::AscendingOrder);
        QCOMPARE(column(0), (QStringList{QStringLiteral("Zeta"), QStringLiteral("alpha"), QStringLiteral("beta")}));
        details->sortByColumn(0, Qt::AscendingOrder);
        QCOMPARE(column(0), (QStringList{QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("Zeta")}));

        // Networks: the same names from a scan.
        m_scanner->results = seen;
        finishScan(window, 4100);
        auto *networks = window->findChild<QTreeView *>(QStringLiteral("networkView"));
        QVERIFY(networks);
        QAbstractItemModel *model = networks->model();
        QTRY_COMPARE(model->rowCount(), 3);
        networks->sortByColumn(0, Qt::AscendingOrder);
        QStringList names;
        for (int row = 0; row < model->rowCount(); ++row) {
            names << model->index(row, 0).data().toString();
        }
        QCOMPARE(names, (QStringList{QStringLiteral("alpha"), QStringLiteral("beta"), QStringLiteral("Zeta")}));
        discard(window);
    }

    void interfaceSwitchDropsScanAndMeasurement()
    {
        // Review N11: the scan of the previous interface is cancelled and its
        // results are not used; the waiting measurement is dropped.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4100, "wlfake0"), fakeInterface(4101, "wlfake1")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        finishScan(window, m_scanner->interface().ifindex);
        auto *survey = window->findChild<Survey *>();
        const int before = m_scanner->interface().ifindex;
        const int other = before == 4100 ? 4101 : 4100;

        Q_EMIT window->findChild<FloorPlanView *>()->measureRequested(QPointF(100, 100));
        QVERIFY(m_scanner->isScanning());
        QSignalSpy cancelled(m_scanner, &Scanner::scanCancelled);
        auto *select = qobject_cast<KSelectAction *>(window->actionCollection()->action(QStringLiteral("interface")));
        Q_EMIT select->indexTriggered(other == 4100 ? 0 : 1);
        QCOMPARE(cancelled.size(), 1);
        QCOMPARE(m_scanner->interface().ifindex, other);

        m_scanner->results = someResults();
        finishScan(window, before); // the old interface: ignored
        QVERIFY(m_scanner->isScanning());
        finishScan(window, other); // the scan started for the new interface
        QVERIFY(!m_scanner->isScanning());
        QCOMPARE(survey->points().size(), 2);
        discard(window);
    }

    void timeGraphFollowsScans()
    {
        // The Time Graph page adds a point per scan, scans on its own only
        // while it is shown and not paused, and starts over on another adapter.
        m_ifaces = {fakeInterface(4100, "wlfake0"), fakeInterface(4101, "wlfake1")};
        MainWindow *window = fakeWindow();
        finishScan(window, m_scanner->interface().ifindex);
        auto *tabs = window->findChild<QTabWidget *>();
        auto *graph = window->findChild<TimeGraph *>();
        auto *live = window->findChild<QTimer *>(QStringLiteral("liveScanTimer"));
        auto *pause = window->findChild<QToolButton *>(QStringLiteral("timePause"));
        QVERIFY(graph && live && pause);
        QVERIFY(graph->visibleBssids().isEmpty());
        QVERIFY(!live->isActive());

        m_scanner->results = someResults();
        int starts = m_scanner->starts;
        tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        QVERIFY(live->isActive());
        QCOMPARE(m_scanner->starts, starts + 1); // the first point straight away
        finishScan(window, m_scanner->interface().ifindex);
        QCOMPARE(graph->visibleBssids(), QStringList{QStringLiteral("02:00:00:00:00:02")});
        snapshot(window, QStringLiteral("time-graph"));
        // Clicking a legend entry highlights that line, clicking again removes it;
        // a tooltip over the plot must not crash either.
        const QPoint legendRow(graph->fontMetrics().horizontalAdvance(QStringLiteral("-100 dBm")) + 30,
                               graph->fontMetrics().height() + 6 + graph->fontMetrics().height() / 2);
        QTest::mouseClick(graph, Qt::LeftButton, {}, legendRow);
        QCOMPARE(graph->highlightedBssid(), QStringLiteral("02:00:00:00:00:02"));
        QTest::mouseClick(graph, Qt::LeftButton, {}, legendRow);
        QVERIFY(graph->highlightedBssid().isEmpty());
        for (const QPoint &pos : {QPoint(graph->width() - 20, graph->height() / 2), QPoint(graph->width() / 2, graph->height() / 3), QPoint(5, 5)}) {
            QHelpEvent tip(QEvent::ToolTip, pos, graph->mapToGlobal(pos));
            QApplication::sendEvent(graph, &tip);
        }

        starts = m_scanner->starts;
        QSignalSpy fired(live, &QTimer::timeout);
        live->setInterval(10);
        QVERIFY(fired.wait(2000));
        live->stop(); // no further scans while the test continues
        QCOMPARE(m_scanner->starts, starts + 1);
        finishScan(window, m_scanner->interface().ifindex);

        pause->setChecked(true);
        QVERIFY(!live->isActive());
        QVERIFY(graph->isPaused());
        pause->setChecked(false);
        QVERIFY(live->isActive());

        // Another adapter: the lines of the first one are gone.
        m_scanner->results = {};
        auto *select = qobject_cast<KSelectAction *>(window->actionCollection()->action(QStringLiteral("interface")));
        Q_EMIT select->indexTriggered(m_scanner->interface().ifindex == 4100 ? 1 : 0);
        QVERIFY(graph->visibleBssids().isEmpty());

        // A minimised window is not looked at: no live scans (R8).
        window->showMinimized();
        QVERIFY(!live->isActive());
        window->showNormal();
        QVERIFY(live->isActive());
        tabs->setCurrentIndex(0);
        QVERIFY(!live->isActive());
        discard(window);
    }

    void timeGraphCapsLines()
    {
        // R2: a beacon flood fills the history up to its cap; the graph draws
        // the strongest lines plus the connection and stays fast.
        SignalHistory history;
        QList<BssInfo> flood;
        for (int i = 0; i < 2000; ++i) {
            BssInfo b;
            b.bssid = QStringLiteral("02:00:00:00:%1:%2").arg(i / 256, 2, 16, QLatin1Char('0')).arg(i % 256, 2, 16, QLatin1Char('0'));
            b.ssid = QStringLiteral("flood%1").arg(i);
            b.freqMhz = 2412;
            b.channel = 1;
            b.signalDbm = -30 - (i % 60);
            b.associated = i == 1999;
            if (b.associated) {
                b.signalDbm = -95;
            }
            flood << b;
        }
        const qint64 now = SignalHistory::monotonicNowMs();
        for (int scan = 0; scan < 10; ++scan) {
            history.addScan(flood, now - (10 - scan) * 5000);
        }
        QCOMPARE(history.countInBand(Band::Band24, 0), SignalHistory::MaxSeriesPerBand);

        TimeGraph graph(&history);
        graph.resize(900, 420);
        graph.show();
        QVERIFY(QTest::qWaitForWindowExposed(&graph));
        QElapsedTimer timer;
        timer.start();
        for (int i = 0; i < 10; ++i) {
            graph.refresh();
            graph.repaint();
        }
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QString::number(timer.elapsed())));
        const QStringList lines = graph.visibleBssids();
        QCOMPARE(lines.size(), TimeGraph::MaxLines + 1);
        QVERIFY(lines.contains(QStringLiteral("02:00:00:00:07:cf"))); // the connection
        // A highlighted line stays drawn though it is not among the strongest.
        graph.setHighlightedBssid(QStringLiteral("02:00:00:00:07:ce"));
        graph.refresh();
        QVERIFY(!lines.contains(QStringLiteral("02:00:00:00:07:ce")));
        QVERIFY(graph.visibleBssids().contains(QStringLiteral("02:00:00:00:07:ce")));
        QCOMPARE(graph.visibleBssids().size(), TimeGraph::MaxLines + 2);
    }

    void screenshotsForSoftwareCentres()
    {
        // The screenshots in the metainfo and the README (scripts/screenshots.sh).
        // Everything shown is made up here: no real network appears in them.
        if (const auto theme = qEnvironmentVariable("SSQ_SCREENSHOT_THEME"); !theme.isEmpty()) {
            const QString scheme = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("color-schemes/%1.colors").arg(theme));
            QVERIFY2(!scheme.isEmpty(), "Install the requested KDE color scheme before taking screenshots");
            qApp->setProperty("KDE_COLOR_SCHEME_PATH", scheme);
            QApplication::setPalette(KColorScheme::createApplicationPalette(KSharedConfig::openConfig(scheme, KConfig::SimpleConfig)));
            QApplication::setFont(QFont(QStringLiteral("Noto Sans"), 10));
        }

        struct Ap {
            QPointF pos;
            int index;
            int channel24;
            int channel5;
        };
        const QList<Ap> aps = {{{170, 150}, 1, 1, 36}, {{560, 330}, 2, 6, 44}, {{830, 130}, 3, 11, 52}};
        const double pixelsPerMetre = 30;
        // Racks and thick walls towards the back of the storage room: the
        // signal fades gradually towards its far corner, up to 26 dB weaker.
        const auto storageLoss = [](QPointF pos) {
            const double near = std::clamp(1.0 - QLineF(QPointF(980, 500), pos).length() / 380.0, 0.0, 1.0);
            return -26 * near * near;
        };
        const auto signalAt = [&](const Ap &ap, QPointF pos, double offset) {
            const double metres = std::max(1.0, QLineF(ap.pos, pos).length() / pixelsPerMetre);
            return std::round(-36 - 28 * std::log10(metres) + offset + storageLoss(pos));
        };
        const auto scanAt = [&](QPointF pos) {
            QList<BssInfo> scan;
            for (const Ap &ap : aps) {
                for (const auto &[ssid, band5] : {std::pair{"Office", false}, {"Office", true}, {"Office Guest", false}, {"Office Guest", true}}) {
                    BssInfo b;
                    const int radio = (band5 ? 2 : 0) + (QString::fromLatin1(ssid).endsWith(QLatin1String("Guest")) ? 1 : 0);
                    b.bssid = QStringLiteral("02:5a:00:0%1:00:0%2").arg(ap.index).arg(radio);
                    b.ssid = QString::fromLatin1(ssid);
                    b.channel = band5 ? ap.channel5 : ap.channel24;
                    b.freqMhz = band5 ? 5000 + 5 * b.channel : 2407 + 5 * b.channel;
                    b.widthMhz = band5 ? 80 : 20;
                    b.centerFreqMhz = band5 ? (b.channel < 52 ? 5210 : 5290) : b.freqMhz;
                    b.signalDbm = signalAt(ap, pos, band5 ? -6 : 0);
                    b.privacy = b.rsn = true;
                    b.akms =
                        b.ssid == QLatin1String("Office") ? QStringList{QStringLiteral("SAE"), QStringLiteral("FT-SAE")} : QStringList{QStringLiteral("PSK")};
                    b.ftAkm = b.ssid == QLatin1String("Office");
                    b.mdiePresent = b.ftAkm;
                    b.mobilityDomain = b.ftAkm ? 0x5a5a : -1;
                    b.rrm = b.rrmNeighborReport = b.btm = true;
                    b.stationCount = 3 + ap.index * 2;
                    b.channelUtilization = 12 + ap.index * 7;
                    b.phy = QStringLiteral("ax");
                    scan << b;
                }
            }
            // Neighbours on the same floor.
            const struct {
                const char *ssid;
                int channel;
                double dbm;
            } others[] = {{"Neighbour", 1, -71}, {"Neighbour", 40, -78}, {"Printer-Direct", 6, -66}, {"", 11, -82}, {"Lab", 149, -74}};
            int n = 0;
            for (const auto &o : others) {
                BssInfo b;
                b.bssid = QStringLiteral("02:6b:00:00:00:%1").arg(++n, 2, 10, QLatin1Char('0'));
                b.ssid = QString::fromLatin1(o.ssid);
                b.channel = o.channel;
                b.freqMhz = o.channel > 14 ? 5000 + 5 * o.channel : 2407 + 5 * o.channel;
                b.widthMhz = o.channel > 14 ? 40 : 20;
                b.centerFreqMhz = o.channel > 14 ? b.freqMhz + 10 : b.freqMhz;
                b.signalDbm = o.dbm - QLineF(QPointF(0, 0), pos).length() / 200 + storageLoss(pos);
                b.privacy = b.rsn = true;
                b.akms = {QStringLiteral("PSK")};
                b.phy = QStringLiteral("ac");
                scan << b;
            }
            return scan;
        };

        // A floor with offices along a corridor.
        QImage plan(1000, 520, QImage::Format_ARGB32);
        plan.fill(Qt::white);
        {
            QPainter p(&plan);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(70, 70, 70), 6));
            p.drawRect(QRectF(20, 20, 960, 480));
            p.setPen(QPen(QColor(70, 70, 70), 4));
            p.drawLine(QPointF(20, 250), QPointF(980, 250));
            p.drawLine(QPointF(20, 300), QPointF(980, 300));
            for (double x : {260.0, 480.0, 700.0}) {
                p.drawLine(QPointF(x, 20), QPointF(x, 250));
            }
            for (double x : {360.0, 760.0}) {
                p.drawLine(QPointF(x, 300), QPointF(x, 500));
            }
            p.setPen(QPen(Qt::white, 8));
            for (double x : {200.0, 420.0, 640.0, 900.0}) {
                p.drawLine(QPointF(x - 20, 250), QPointF(x + 20, 250));
            }
            for (double x : {300.0, 700.0, 900.0}) {
                p.drawLine(QPointF(x - 20, 300), QPointF(x + 20, 300));
            }
            QFont f = p.font();
            f.setPointSize(14);
            p.setFont(f);
            p.setPen(QColor(120, 120, 120));
            const struct {
                QRectF r;
                const char *name;
            } rooms[] = {{{20, 20, 240, 230}, "Office 1"},
                         {{260, 20, 220, 230}, "Office 2"},
                         {{480, 20, 220, 230}, "Meeting room"},
                         {{700, 20, 280, 230}, "Office 3"},
                         {{20, 300, 340, 200}, "Canteen"},
                         {{360, 300, 400, 200}, "Open plan"},
                         {{760, 300, 220, 200}, "Storage"}};
            for (const auto &room : rooms) {
                p.drawText(room.r.adjusted(10, 10, -10, -10), Qt::AlignLeft | Qt::AlignTop, QString::fromLatin1(room.name));
            }
        }
        QTemporaryDir tmp;
        {
            Survey survey;
            survey.setName(QStringLiteral("Office, ground floor"));
            survey.setFloorPlan(plan);
            survey.setScale(pixelsPerMetre);
            // Where someone walked: roughly spread over the rooms, never on a
            // grid, clear of the room names. A fixed seed keeps the picture stable.
            QRandomGenerator random(20261209);
            const double rows[] = {115, 200, 375, 450};
            for (int row = 0; row < 4; ++row) {
                for (int col = 0; col < 8; ++col) {
                    if (random.bounded(100) < 15) {
                        continue; // a spot that was skipped
                    }
                    const QPointF pos(std::clamp(80 + col * 120 + (random.bounded(80.0) - 40.0), 45.0, 955.0), rows[row] + (random.bounded(50.0) - 25.0));
                    survey.addPoint(pos, scanAt(pos), {});
                }
            }
            QVERIFY(survey.save(tmp.filePath(QStringLiteral("office.ssq")), nullptr));
            // scripts/screenshots.sh also refreshes the example survey of the application.
            if (const QString example = qEnvironmentVariable("SSQ_EXAMPLE_OUT"); !example.isEmpty()) {
                QVERIFY(survey.save(example, nullptr));
            }
        }

        // Two earlier speed tests in the history.
        KConfigGroup state = KSharedConfig::openStateConfig()->group(QStringLiteral("SpeedTest"));
        const QByteArray previousHistory = state.readEntry("History", QByteArray());
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QJsonArray history;
        for (const auto &[ago, down, up, ping] : {std::tuple{3600000, 612.4, 388.1, 4.0}, {600000, 574.9, 401.7, 3.0}}) {
            history.append(QJsonObject{{QStringLiteral("time"), now - ago},
                                       {QStringLiteral("server"), QStringLiteral("speedtest.lan")},
                                       {QStringLiteral("down"), down},
                                       {QStringLiteral("up"), up},
                                       {QStringLiteral("ping"), ping},
                                       {QStringLiteral("jitter"), 0.6},
                                       {QStringLiteral("iface"), QStringLiteral("wlan0")},
                                       {QStringLiteral("ssid"), QStringLiteral("Office")},
                                       {QStringLiteral("bssid"), QStringLiteral("02:5a:00:02:00:02")},
                                       {QStringLiteral("channel"), 44},
                                       {QStringLiteral("signal"), -49},
                                       {QStringLiteral("route"), QStringLiteral("wlan0")}});
        }
        state.writeEntry("History", QJsonDocument(history).toJson(QJsonDocument::Compact));
        writeConfigNow(state);

        WifiInterface iface = fakeInterface(4400, "wlan0");
        iface.ssid = QStringLiteral("Office");
        m_ifaces = {iface};
        MainWindow *window = fakeWindow();
        window->resize(1480, 830);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QVERIFY(window->openFile(tmp.filePath(QStringLiteral("office.ssq"))));
        // The example client is connected to the second office access point.
        auto *roam = window->findChild<RoamingMonitor *>();
        QVERIFY(roam);
        roam->setPollingEnabled(false);
        m_scanner->results = scanAt(QPointF(520, 280));
        StationInfo station;
        station.valid = true;
        station.bssid = QStringLiteral("02:5a:00:02:00:02");
        station.txBitrateMbps = 650;
        station.rxBitrateMbps = 585;
        for (auto &b : m_scanner->results) {
            b.associated = b.bssid == station.bssid;
            if (b.associated) {
                station.signalDbm = b.signalDbm;
            }
        }
        station.signalAvgDbm = station.signalDbm;
        station.beaconSignalAvgDbm = station.signalDbm;
        roam->processStation(station, now);
        finishScan(window, m_scanner->interface().ifindex);

        // Not this computer's routes, and the own LibreSpeed server of the history.
        auto *speed = window->findChild<SpeedTestView *>();
        QVERIFY(speed);
        speed->setRouteProvider([] {
            return QStringList{QStringLiteral("wlan0")};
        });
        auto *kind = speed->findChild<QComboBox *>(QStringLiteral("speedServerKind"));
        auto *url = speed->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"));
        QVERIFY(kind && url);
        kind->setCurrentIndex(kind->findData(int(SpeedTestServer::LibreSpeed)));
        url->setText(QStringLiteral("http://speedtest.lan:8080/"));

        auto *tabs = window->findChild<QTabWidget *>();
        const struct {
            const char *tab;
            const char *file;
        } shots[] = {{"Site Survey", "site-survey"},
                     {"Networks", "networks"},
                     {"Channels", "channels"},
                     {"Spectrum", "spectrum"},
                     {"Speed Test", "speed-test"}};
        for (const auto &shot : shots) {
            if (qstrcmp(shot.file, "site-survey") != 0) {
                window->resize(1472, 920);
            }
            tabs->setCurrentIndex(tabIndex(tabs, shot.tab));
            if (m_scanner->isScanning()) {
                finishScan(window, m_scanner->interface().ifindex);
            }
            roam->processStation(station, QDateTime::currentMSecsSinceEpoch());
            if (qstrcmp(shot.file, "site-survey") == 0) {
                auto *heat = window->findChild<QDockWidget *>(QStringLiteral("heatmapDock"));
                auto *points = window->findChild<QDockWidget *>(QStringLiteral("pointsDock"));
                QVERIFY(heat && points);
                window->resizeDocks({heat}, {370}, Qt::Horizontal);
                window->resizeDocks({heat, points}, {380, 320}, Qt::Vertical);
                window->actionCollection()->action(QStringLiteral("measure_mode"))->setChecked(true);
                auto *listing = points->findChild<QSplitter *>();
                QVERIFY(listing);
                auto *tree = qobject_cast<QTreeWidget *>(listing->widget(0));
                auto *details = qobject_cast<QTreeWidget *>(listing->widget(1));
                QVERIFY(tree && details && tree->topLevelItemCount() > 1);
                tree->setCurrentItem(tree->topLevelItem(1));
                listing->setSizes({128, 146});
                details->sortByColumn(3, Qt::DescendingOrder);
            }
            if (qstrcmp(shot.file, "speed-test") == 0) {
                SpeedTestResult result;
                result.timestampMs = now;
                result.server = QStringLiteral("speedtest.lan");
                result.downloadMbps = 583.7;
                result.uploadMbps = 394.4;
                result.pingMs = 3.0;
                result.jitterMs = 0.7;
                result.interfaceName = iface.name;
                result.routeInterface = iface.name;
                result.channel = 44;
                result.ssid = iface.ssid;
                result.bssid = station.bssid;
                result.signalDbm = station.signalDbm;
                Q_EMIT speed->speedTest()->finished(result);
            }
            if (qstrcmp(shot.file, "spectrum") == 0) {
                auto *view = window->findChild<SpectrumView *>();
                QVERIFY(view);
                auto *band = view->findChild<QComboBox *>(QStringLiteral("spectrumBand"));
                auto *graph = view->findChild<SweepGraph *>();
                auto *look = view->findChild<QTimer *>(QStringLiteral("spectrumDevices"));
                auto *sweeps = view->findChild<SweepView *>();
                QVERIFY(band && graph && look && sweeps);
                band->setCurrentIndex(band->findData(int(Band::Band24)));
                Q_EMIT band->activated(band->currentIndex());
                // The device itself says nothing, the measurements are made up below.
                m_analyzer.state->silent = true;
                m_analyzer.devices = {WiSpy::Device{QStringLiteral("one"), 0x1dd5, 0x5002}};
                look->setInterval(20);
                QTRY_VERIFY(graph->isVisible());
                // A name or two per channel keeps the graph readable.
                QList<BssInfo> networks = m_scanner->results;
                networks.removeIf([](const BssInfo &b) {
                    return b.ssid.isEmpty() || b.ssid == QLatin1String("Printer-Direct") || (b.ssid == QLatin1String("Office Guest")) != (b.channel == 11);
                });
                view->addScan({}, networks, now);
                addOfficeSweeps(graph, QDateTime::currentMSecsSinceEpoch());
                sweeps->refreshTable();
                // Density over half a minute, with the utilization below it.
                graph->setSpan(30000);
                auto *current = view->findChild<QToolButton *>(QStringLiteral("sweepCurrent"));
                auto *span = view->findChild<QComboBox *>(QStringLiteral("sweepSpan"));
                auto *threshold = view->findChild<QSpinBox *>(QStringLiteral("sweepThreshold"));
                auto *pages = sweeps->findChild<QTabWidget *>();
                QVERIFY(current && span && threshold && pages);
                current->setChecked(false);
                span->setCurrentIndex(span->findData(30)); // seconds
                threshold->setValue(-100);
                pages->setCurrentIndex(1);
            }
            QTest::qWait(200);
            if (qstrcmp(shot.file, "channels") == 0) {
                auto *band = tabs->currentWidget()->findChild<QComboBox *>();
                QVERIFY(band);
                band->setCurrentIndex(1); // 5 GHz, as if chosen by hand
                Q_EMIT band->activated(1);
                QTest::qWait(100);
            }
            QVERIFY(!window->grab().isNull());
            snapshot(window, QString::fromLatin1(shot.file));
        }
        // Leave the settings and the devices as the other cases expect them.
        m_analyzer.devices.clear();
        m_analyzer.state->silent = false;
        KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Spectrum"));
        url->clear();
        kind->setCurrentIndex(kind->findData(int(SpeedTestServer::Cloudflare)));
        state.writeEntry("History", previousHistory);
        writeConfigNow(state);
        discard(window);
    }

    void speedHistoryExportsAsCsv()
    {
        // The history as CSV, with the same protection against formulas
        // and separators as the other exports.
        SpeedTestResult a;
        a.timestampMs = QDateTime(QDate(2026, 12, 9), QTime(10, 0), QTimeZone::UTC).toMSecsSinceEpoch();
        a.server = QStringLiteral("speedtest.lan");
        a.downloadMbps = 612.345;
        a.uploadMbps = 388.1;
        a.pingMs = 4;
        a.jitterMs = 0.6;
        a.interfaceName = QStringLiteral("wlan0");
        a.ssid = QStringLiteral("=HYPERLINK(\"x\")");
        a.bssid = QStringLiteral("02:00:00:00:00:01");
        a.channel = 44;
        a.signalDbm = -49;
        a.routeInterface = QStringLiteral("wlan0");
        SpeedTestResult b; // a failed measurement: no numbers
        b.timestampMs = a.timestampMs - 60000;
        b.server = QStringLiteral("Cloudflare");
        b.ssid = QStringLiteral("Office, 2nd floor");
        const QStringList lines = QString::fromUtf8(SpeedTestView::historyCsv({a, b})).split(u'\n');
        QCOMPARE(lines.size(), 4); // header, two rows, empty after the last line break
        QCOMPARE(lines.at(0), QStringLiteral("time,server,download_mbps,upload_mbps,ping_ms,jitter_ms,interface,ssid,bssid,channel,signal_dbm,via"));
        const QDateTime local = QDateTime::fromMSecsSinceEpoch(a.timestampMs);
        QCOMPARE(lines.at(1),
                 local.toOffsetFromUtc(local.offsetFromUtc()).toString(Qt::ISODate)
                     + QStringLiteral(",speedtest.lan,612.35,388.10,4.0,0.6,wlan0,\"'=HYPERLINK(\"\"x\"\")\",02:00:00:00:00:01,44,-49,wlan0"));
        QVERIFY2(lines.at(2).endsWith(QStringLiteral(",Cloudflare,,,,,,\"Office, 2nd floor\",,,,")), qPrintable(lines.at(2)));

        // The button on the page runs the File > Export action.
        m_ifaces = {fakeInterface(4500, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *view = window->findChild<SpeedTestView *>();
        auto *button = view->findChild<QPushButton *>(QStringLiteral("speedExport"));
        QVERIFY(button);
        QAction *action = window->actionCollection()->action(QStringLiteral("export_speedtests"));
        QVERIFY(action);
        QSignalSpy triggered(action, &QAction::triggered);
        // Close the file dialog the action opens.
        QTimer::singleShot(0, this, [] {
            if (QWidget *dialog = QApplication::activeModalWidget()) {
                dialog->close();
            }
        });
        button->click();
        QCOMPARE(triggered.size(), 1);
        discard(window);
    }

    void timeGraphComesBackWithTheSurvey()
    {
        // Saving keeps the Time Graph; opening shows it paused, ending at
        // the right edge, with a message; Resume measures live again.
        QTemporaryDir tmp;
        const QString path = writeSurvey(tmp, "with-graph.ssq", 2);
        m_ifaces = {fakeInterface(4600, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *tabs = window->findChild<QTabWidget *>();
        tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        m_scanner->results = someResults();
        finishScan(window, m_scanner->interface().ifindex);
        QVERIFY(window->openFile(path));
        tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        finishScan(window, m_scanner->interface().ifindex); // measured with this survey open
        window->actionCollection()->action(KStandardAction::name(KStandardAction::Save))->trigger(); // to the opened path, no dialog
        discard(window);
        Survey saved;
        QVERIFY(saved.load(path, nullptr));
        QCOMPARE(saved.timeGraph().size(), 1);
        QCOMPARE(saved.points().size(), 2);

        m_ifaces = {fakeInterface(4601, "wlfake0")};
        MainWindow *again = fakeWindow();
        auto *graph = again->findChild<TimeGraph *>();
        auto *pause = again->findChild<QToolButton *>(QStringLiteral("timePause"));
        auto *message = again->findChild<KMessageWidget *>();
        QVERIFY(graph && pause && message);
        QVERIFY(again->openFile(path));
        QVERIFY(pause->isChecked());
        QVERIFY(graph->isPaused());
        QVERIFY(message->text().contains(QLocale().toString(saved.timeGraphEnd(), QLocale::ShortFormat)));
        auto *againTabs = again->findChild<QTabWidget *>();
        againTabs->setCurrentIndex(tabIndex(againTabs, "Time Graph"));
        QCOMPARE(graph->visibleBssids(), QStringList{QStringLiteral("02:00:00:00:00:02")});
        auto *live = again->findChild<QTimer *>(QStringLiteral("liveScanTimer"));
        QVERIFY(!live->isActive());
        // Resume is in the message itself, so it works from every page.
        againTabs->setCurrentIndex(tabIndex(againTabs, "Site Survey"));
        auto *resume = again->findChild<QAction *>(QStringLiteral("resumeTimeGraph"));
        QVERIFY(resume && message->actions().contains(resume));
        resume->trigger();
        QCOMPARE(againTabs->currentIndex(), tabIndex(againTabs, "Time Graph"));
        QVERIFY(!pause->isChecked());
        QVERIFY(!graph->isPaused());
        QVERIFY(live->isActive());
        QTRY_VERIFY(!message->isVisible());
        QVERIFY(!message->actions().contains(resume));
        // Resuming on the Time Graph page itself also ends the message.
        QVERIFY(again->openFile(path));
        QVERIFY(message->actions().contains(resume));
        pause->setChecked(false);
        QTRY_VERIFY(!message->isVisible());
        QVERIFY(!again->findChild<Survey *>()->isModified());
        discard(again);
    }

    void firstStartOpensTheExample()
    {
        // A new installation shows the made-up office, still starting on
        // Networks; the empty page can open it again; New leaves it.
        KConfigGroup general = KSharedConfig::openConfig()->group(QStringLiteral("General"));
        const QString interface = general.readEntry("Interface", QString());
        general.deleteEntry("ExampleShown");
        general.deleteEntry("Interface");
        writeConfigNow(general);
        QPointer<MainWindow> window = new MainWindow;
        window->resize(1200, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *survey = window->findChild<Survey *>();
        QVERIFY(window->isExample());
        QVERIFY(survey->points().size() > 10);
        QVERIFY(!survey->floorPlan().isNull());
        QVERIFY(!survey->isModified());
        QVERIFY(window->windowTitle().contains(i18nc("@title:window", "Example Survey")));
        auto *message = window->findChild<KMessageWidget *>();
        QVERIFY(message);
        QTRY_VERIFY(message->isVisible());
        QCOMPARE(window->findChild<QTabWidget *>()->currentIndex(), 0);
        // Measure Mode is on, so a click on the plan does something.
        auto *measure = window->actionCollection()->action(QStringLiteral("measure_mode"));
        QVERIFY(measure->isChecked());
        QVERIFY(window->findChild<FloorPlanView *>()->measureMode());

        // New leaves the example and its message; the empty page opens it again.
        window->actionCollection()->action(KStandardAction::name(KStandardAction::New))->trigger();
        QVERIFY(!window->isExample());
        QVERIFY(survey->points().isEmpty());
        QTRY_VERIFY(!message->isVisible());
        auto *open = window->findChild<QPushButton *>(QStringLiteral("openExample"));
        QVERIFY(open);
        measure->setChecked(false);
        open->click();
        QVERIFY(window->isExample());
        QVERIFY(measure->isChecked());
        QCOMPARE(window->findChild<QTabWidget *>()->tabText(window->findChild<QTabWidget *>()->currentIndex()).remove(QLatin1Char('&')),
                 i18nc("@title:tab", "Site Survey"));
        discard(window);

        // Only once; and not for someone who used an earlier version.
        QPointer<MainWindow> second = new MainWindow;
        QVERIFY(!second->isExample());
        discard(second);
        general.deleteEntry("ExampleShown");
        general.writeEntry("Interface", QStringLiteral("wlan0"));
        writeConfigNow(general);
        QPointer<MainWindow> updated = new MainWindow;
        QVERIFY(!updated->isExample());
        discard(updated);
        if (interface.isEmpty()) {
            general.deleteEntry("Interface");
        } else {
            general.writeEntry("Interface", interface);
        }
        general.writeEntry("ExampleShown", true);
        writeConfigNow(general);
    }

    void timeGraphLegendByKeyboard()
    {
        // The legend works without a mouse, and a screen reader hears the
        // lines, the strongest one and the highlighted one.
        SignalHistory history;
        TimeGraph graph(&history);
        graph.resize(900, 420);
        graph.show();
        QVERIFY(QTest::qWaitForWindowExposed(&graph));
        QCOMPARE(graph.accessibleDescription(), graph.accessibleSummary());
        QVERIFY(graph.accessibleSummary().startsWith(i18nc("@info:accessible", "No access points in this band in the chosen time.")));
        QList<BssInfo> scan;
        for (int i = 0; i < 3; ++i) {
            BssInfo b;
            b.bssid = QStringLiteral("02:00:00:00:00:1%1").arg(i);
            b.ssid = QStringLiteral("Key%1").arg(i);
            b.freqMhz = 2412;
            b.channel = 1;
            b.signalDbm = -40 - 10 * i;
            scan << b;
        }
        history.addScan(scan, SignalHistory::monotonicNowMs());
        graph.refresh();
        const QStringList lines = graph.visibleBssids();
        QCOMPARE(lines.size(), 3);
        QVERIFY(graph.focusPolicy() & Qt::TabFocus);
        QTest::keyClick(&graph, Qt::Key_Down);
        QCOMPARE(graph.highlightedBssid(), lines.at(0));
        QTest::keyClick(&graph, Qt::Key_Down);
        QCOMPARE(graph.highlightedBssid(), lines.at(1));
        QTest::keyClick(&graph, Qt::Key_Up);
        QTest::keyClick(&graph, Qt::Key_Up);
        QCOMPARE(graph.highlightedBssid(), lines.at(2)); // wraps around
        QVERIFY(graph.accessibleDescription().contains(QStringLiteral("Key2")));
        QVERIFY(graph.accessibleDescription().contains(QStringLiteral("-60")));
        QVERIFY(graph.accessibleDescription().contains(QStringLiteral("-40"))); // the strongest
        QTest::keyClick(&graph, Qt::Key_Escape);
        QVERIFY(graph.highlightedBssid().isEmpty());
        QVERIFY(!graph.accessibleDescription().contains(i18nc("@info:accessible", "Highlighted: %1.", QString()).left(8)));
    }

    void spectrumExplainsTheFiveGigahertzGap()
    {
        // Between channels 64 and 100 there is no Wi-Fi: the 5 GHz spectrum
        // says so on hover and to a screen reader; 2.4 GHz does not.
        ChannelGraph graph;
        graph.resize(800, 400);
        graph.setBand(Band::Band5);
        graph.show();
        QVERIFY(QTest::qWaitForWindowExposed(&graph));
        const QString explanation = ChannelGraph::gapExplanation();
        QVERIFY(explanation.contains(QStringLiteral("5350")) && explanation.contains(QStringLiteral("5470")));
        QVERIFY(graph.accessibleDescription().contains(explanation));

        // The gap is drawn in red; hovering over it explains it.
        const QImage image = graph.grab().toImage();
        const int row = image.height() / 2;
        int first = -1;
        int last = -1;
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, row);
            if (c.red() > c.green() + 20 && c.red() > c.blue() + 20) {
                first = first < 0 ? x : first;
                last = x;
            }
        }
        QVERIFY2(last - first > 20, "the gap is drawn in red");
        const QPoint middle((first + last) / 2, row);
        QHelpEvent help(QEvent::ToolTip, middle, graph.mapToGlobal(middle));
        QCoreApplication::sendEvent(&graph, &help);
        QTRY_COMPARE(QToolTip::text(), explanation);
        QToolTip::hideText();

        graph.setBand(Band::Band24);
        QVERIFY(!graph.accessibleDescription().contains(explanation));
    }

    void spectrumShowsTheLoadPerChannel()
    {
        m_ifaces = {fakeInterface(4300, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *tabs = window->findChild<QTabWidget *>();
        tabs->setCurrentIndex(tabIndex(tabs, "Spectrum"));
        auto *view = window->findChild<SpectrumView *>();
        QVERIFY(view && view->isVisible());
        auto *table = view->findChild<QTreeWidget *>(QStringLiteral("spectrumTable"));
        auto *source = view->findChild<QLabel *>(QStringLiteral("spectrumSource"));
        auto *pause = view->findChild<QToolButton *>(QStringLiteral("spectrumPause"));
        auto *graph = view->findChild<SpectrumGraph *>();
        QVERIFY(table && source && pause && graph);
        auto *live = window->findChild<QTimer *>(QStringLiteral("liveScanTimer"));
        QVERIFY(live && live->isActive());

        // An adapter without measurements: what the access point reports.
        m_scanner->results = someResults();
        m_scanner->results.first().channelUtilization = 35;
        finishScan(window, m_scanner->interface().ifindex);
        QCOMPARE(table->topLevelItemCount(), 1);
        QVERIFY(table->topLevelItem(0)->text(SpectrumView::LoadColumn).contains(QStringLiteral("35")));
        const QString withoutMeasurements = source->text();

        // An adapter that measures: channel 11 is busy without any network.
        ChannelSurvey one;
        one.freqMhz = 2412;
        one.inUse = true;
        one.noiseDbm = -94;
        one.timeMs = 1000;
        one.busyMs = 300;
        one.rxMs = 250;
        one.txMs = 20;
        ChannelSurvey eleven;
        eleven.freqMhz = 2462;
        eleven.noiseDbm = -72;
        eleven.timeMs = 100;
        eleven.busyMs = 80;
        eleven.rxMs = 5;
        m_surveys = {one, eleven};
        m_scanner->requestScan();
        finishScan(window, m_scanner->interface().ifindex);
        QCOMPARE(table->topLevelItemCount(), 2);
        QVERIFY(source->text() != withoutMeasurements);
        QVERIFY(table->topLevelItem(0)->text(SpectrumView::RemarkColumn).isEmpty());
        QVERIFY(!table->topLevelItem(1)->text(SpectrumView::RemarkColumn).isEmpty());
        QVERIFY2(graph->accessibleDescription().contains(QStringLiteral("80")), qPrintable(graph->accessibleDescription()));
        const QImage image = graph->grab().toImage();
        int orange = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                orange += image.pixelColor(x, y) == QColor(0xf6, 0x74, 0x00) ? 1 : 0;
            }
        }
        QVERIFY2(orange > 200, "the part that is not Wi-Fi is drawn");
        snapshot(window, QStringLiteral("spectrum-measured"));

        // Pause freezes the page and stops scanning.
        pause->click();
        QVERIFY(!live->isActive());
        m_surveys.clear();
        m_scanner->requestScan();
        finishScan(window, m_scanner->interface().ifindex);
        QCOMPARE(table->topLevelItemCount(), 2);
        pause->click();
        QVERIFY(live->isActive());
        discard(window);
    }

    void analyzerShowsTheRealSpectrum()
    {
        m_ifaces = {fakeInterface(4300, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        m_scanner->results = someResults();
        finishScan(window, m_scanner->interface().ifindex);
        auto *tabs = window->findChild<QTabWidget *>();
        tabs->setCurrentIndex(tabIndex(tabs, "Spectrum"));
        auto *view = window->findChild<SpectrumView *>();
        auto *sources = view->findChild<QComboBox *>(QStringLiteral("spectrumSourceBox"));
        auto *band = view->findChild<QComboBox *>(QStringLiteral("spectrumBand"));
        auto *graph = view->findChild<SweepGraph *>();
        auto *table = view->findChild<QTreeWidget *>(QStringLiteral("sweepTable"));
        auto *source = view->findChild<QLabel *>(QStringLiteral("spectrumSource"));
        auto *pause = view->findChild<QToolButton *>(QStringLiteral("spectrumPause"));
        auto *clear = view->findChild<QToolButton *>(QStringLiteral("spectrumClear"));
        auto *look = view->findChild<QTimer *>(QStringLiteral("spectrumDevices"));
        QVERIFY(sources && band && graph && table && source && pause && clear && look);
        QCOMPARE(sources->count(), 1);
        QVERIFY(!graph->isVisible());
        look->setInterval(20);

        // Plugged in: shown right away.
        m_analyzer.devices = {WiSpy::Device{QStringLiteral("one"), 0x1dd5, 0x5001}};
        QTRY_VERIFY(graph->isVisible());
        QCOMPARE(sources->currentIndex(), 1);
        QTRY_VERIFY(graph->history().sweeps().size() > 60);
        QTRY_VERIFY(table->topLevelItemCount() == 14);
        QTRY_VERIFY(table->topLevelItem(8)->text(SweepView::RemarkColumn).size() > 0); // the oven
        QVERIFY(table->topLevelItem(0)->text(SweepView::RemarkColumn).isEmpty()); // the network
        QVERIFY(!graph->accessibleDescription().isEmpty());
        QVERIFY(source->text().contains(QStringLiteral("DBx2")));
        snapshot(window, QStringLiteral("spectrum-analyzer"));

        // Paused and on another page the device is left alone.
        pause->click();
        QCOMPARE(int(m_analyzer.state->open), 0);
        const auto kept = graph->history().sweeps().size();
        QVERIFY(kept > 0);
        clear->click();
        QVERIFY(graph->history().isEmpty());
        pause->click();
        QTRY_VERIFY(!graph->history().isEmpty());
        tabs->setCurrentIndex(0);
        QCOMPARE(int(m_analyzer.state->open), 0);
        tabs->setCurrentIndex(tabIndex(tabs, "Spectrum"));
        look->setInterval(20);
        QTRY_COMPARE(int(m_analyzer.state->open), 1);

        // The other band, and one the device cannot measure.
        band->setCurrentIndex(1);
        Q_EMIT band->activated(1);
        QTRY_VERIFY(!graph->history().isEmpty() && graph->history().latest().startKhz == 5150000);
        band->setCurrentIndex(2);
        Q_EMIT band->activated(2);
        QCOMPARE(int(m_analyzer.state->open), 0);
        QVERIFY(graph->history().isEmpty());
        band->setCurrentIndex(0);
        Q_EMIT band->activated(0);
        QTRY_VERIFY(!graph->history().isEmpty());

        // The own choice for the adapter stays.
        sources->setCurrentIndex(0);
        Q_EMIT sources->activated(0);
        QVERIFY(!graph->isVisible());
        QCOMPARE(int(m_analyzer.state->open), 0);
        QTest::qWait(60);
        QCOMPARE(sources->currentIndex(), 0);
        sources->setCurrentIndex(1);
        Q_EMIT sources->activated(1);
        QTRY_COMPARE(int(m_analyzer.state->open), 1);

        // Unplugged: the message, then back to the adapter.
        m_analyzer.state->unplugged = true;
        QTRY_COMPARE(source->text(), QStringLiteral("unplugged"));
        m_analyzer.devices.clear();
        QTRY_COMPARE(sources->count(), 1);
        QVERIFY(!graph->isVisible());
        m_analyzer.state->unplugged = false;

        // A model that is not supported says so.
        m_analyzer.devices = {WiSpy::Device{QStringLiteral("two"), 0x1dd5, 0x7777}};
        QTRY_VERIFY(source->text().contains(QStringLiteral("1dd5:7777")));
        QCOMPARE(int(m_analyzer.state->open), 0);
        m_analyzer.devices.clear();
        discard(window);
    }

    void analyzerGraphLayersAndAxes()
    {
        const auto key = QStringLiteral("Spectrum");
        KSharedConfig::openConfig()->deleteGroup(key);
        const qint64 start = QDateTime(QDate(2026, 12, 28), QTime(8, 30, 0)).toMSecsSinceEpoch();
        const auto labels = [](const QList<SweepGraph::Tick> &ticks) {
            QStringList result;
            for (const auto &t : ticks) {
                result << t.label;
            }
            return result;
        };
        const auto button = [](SweepView &view, const char *name) {
            return view.findChild<QToolButton *>(QLatin1StringView(name));
        };
        {
            SweepView view;
            view.resize(900, 700);
            auto *graph = view.graph();
            auto *axis = view.findChild<QComboBox *>(QStringLiteral("sweepAxis"));
            QVERIFY(axis);
            QCOMPARE(graph->layers(), SweepGraph::Layers(SweepGraph::Current | SweepGraph::Density));

            // A signal of -50 dBm in half of the sweeps, one every 200 ms.
            Sweep s{2400000, 1000000, QList<float>(95, -104)};
            for (int i = 0; i < 100; ++i) {
                std::fill(s.dbm.begin() + 36, s.dbm.begin() + 45, i % 2 ? -104.0f : -49.5f);
                graph->add(s, start + i * 200);
            }
            // 08:30:19.8 is on top, two minutes fit in the picture.
            QCOMPARE(labels(graph->timeTicks(4)),
                     QStringList({QStringLiteral("08:30:00"), QStringLiteral("08:29:30"), QStringLiteral("08:29:00"), QStringLiteral("08:28:30")}));
            QCOMPARE(graph->timeTicks(4).first().position, double(start));

            // Half of the time there: red from the signal down, and only when asked for.
            const auto coloured = [&] {
                const QImage image = view.grab().toImage();
                int count = 0;
                for (int y = 0; y < image.height(); ++y) {
                    for (int x = 0; x < image.width(); ++x) {
                        count += image.pixelColor(x, y) == SweepGraph::densityColor(50) ? 1 : 0;
                    }
                }
                return count;
            };
            QVERIFY(coloured() > 100);
            button(view, "sweepDensity")->click();
            QCOMPARE(graph->layers(), SweepGraph::Layers(SweepGraph::Current));
            QVERIFY(coloured() < 20);
            button(view, "sweepMaximum")->click();
            QVERIFY(graph->layers().testFlag(SweepGraph::Maximum));

            QCOMPARE(labels(graph->frequencyTicks(12)).first(), QStringLiteral("2410"));
            QCOMPARE(labels(graph->frequencyTicks(30)).first(), QStringLiteral("2405"));
            axis->setCurrentIndex(1);
            Q_EMIT axis->activated(1);
            QCOMPARE(labels(graph->frequencyTicks(12)).last(), QStringLiteral("14"));
            axis->setCurrentIndex(2);
            Q_EMIT axis->activated(2);
            QCOMPARE(labels(graph->frequencyTicks(12)).size(), 16);
            QCOMPARE(graph->frequencyTicks(12).last().position, 2480.0); // channel 26
            // No Zigbee in 5 GHz: the frequency, until 2.4 GHz is back.
            view.setBand(Band::Band5);
            QCOMPARE(axis->count(), 2);
            QCOMPARE(axis->currentIndex(), 0);
            QCOMPARE(labels(graph->frequencyTicks(12)).first(), QStringLiteral("5200"));
            view.setBand(Band::Band24);
            QCOMPARE(axis->currentIndex(), 2);
            QVERIFY(graph->timeTicks(4).isEmpty());
        }
        // The choices are remembered.
        SweepView again;
        QCOMPARE(again.graph()->layers(), SweepGraph::Layers(SweepGraph::Current | SweepGraph::Maximum));
        QCOMPARE(again.graph()->axis(), SweepGraph::Axis::ZigbeeChannels);
        KSharedConfig::openConfig()->deleteGroup(key);
    }

    void analyzerLooksBackInTime()
    {
        const auto key = QStringLiteral("Spectrum");
        KSharedConfig::openConfig()->deleteGroup(key);
        SweepView view;
        view.resize(1000, 800);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *graph = view.graph();
        auto *navigator = view.findChild<SweepNavigator *>();
        auto *live = view.findChild<QToolButton *>(QStringLiteral("sweepLive"));
        auto *span = view.findChild<QComboBox *>(QStringLiteral("sweepSpan"));
        auto *table = view.findChild<QTreeWidget *>(QStringLiteral("sweepTable"));
        QVERIFY(navigator && live && span && table);
        QCOMPARE(graph->span(), 120000);
        QTest::keyClick(navigator, Qt::Key_Down); // nothing measured yet
        QVERIFY(graph->isLive());

        // Ten minutes, a sweep per second; only in the third a strong signal.
        const qint64 start = 1000000000;
        Sweep s{2400000, 1000000, QList<float>(95, -104)};
        for (int i = 1; i <= 600; ++i) {
            s.dbm[37] = i > 120 && i <= 180 ? -40.0f : -104.0f;
            graph->add(s, start + i * 1000);
        }
        QCOMPARE(navigator->range(), 600000);
        QVERIFY(graph->isLive() && !live->isEnabled());
        QCOMPARE(graph->history().sweeps().size(), 120);
        QCOMPARE(graph->history().maximum().at(37), -104.0f);

        // Looking back: everything follows, and new measurements do not move it.
        graph->setEnd(start + 180000);
        QVERIFY(!graph->isLive() && live->isEnabled());
        QCOMPARE(graph->history().sweeps().size(), 120);
        QCOMPARE(graph->history().maximum().at(37), -40.0f);
        QCOMPARE(graph->history().activePercent(37), 50.0);
        QCOMPARE(graph->history().latest().dbm.at(37), -40.0f);
        QVERIFY(table->topLevelItem(5)->text(SweepView::MaximumColumn).contains(QStringLiteral("40")));
        snapshot(&view, QStringLiteral("spectrum-looking-back"));
        s.dbm[37] = -104;
        graph->add(s, start + 601000);
        QCOMPARE(graph->end(), start + 180000);
        QCOMPARE(graph->history().sweeps().size(), 120);
        QCOMPARE(graph->recording().entries().size(), 601);
        live->click();
        QVERIFY(graph->isLive() && !live->isEnabled());
        QCOMPARE(graph->end(), start + 601000);

        // With the keyboard, not beyond what there is, and with the mouse.
        QTest::keyClick(navigator, Qt::Key_PageDown);
        QCOMPARE(graph->end(), start + 481000);
        QTest::keyClick(navigator, Qt::Key_Up);
        QCOMPARE(graph->end(), start + 493000);
        QTest::keyClick(navigator, Qt::Key_End);
        QCOMPARE(graph->end(), start + 121000);
        QTest::keyClick(navigator, Qt::Key_Home);
        QVERIFY(graph->isLive());
        QTest::mouseClick(navigator, Qt::LeftButton, {}, {navigator->width() - 20, navigator->height() / 2});
        QVERIFY(!graph->isLive());
        QVERIFY(graph->end() > start + 300000 && graph->end() < start + 450000);

        // Another length, remembered; the end stays.
        auto *threshold = view.findChild<QSpinBox *>(QStringLiteral("sweepThreshold"));
        QVERIFY(threshold);
        graph->setEnd(start + 180000);
        const QString before = table->topLevelItem(5)->text(SweepView::ActiveColumn);
        threshold->setValue(-105);
        QVERIFY(table->topLevelItem(5)->text(SweepView::ActiveColumn).contains(QStringLiteral("100")));
        QVERIFY(before != table->topLevelItem(5)->text(SweepView::ActiveColumn));
        const qint64 end = graph->end();
        span->setCurrentIndex(0);
        Q_EMIT span->activated(0);
        QCOMPARE(graph->end(), end);
        QCOMPARE(graph->history().sweeps().size(), 30);
        SweepView again;
        QCOMPARE(again.graph()->span(), 30000);
        QCOMPARE(again.findChild<QSpinBox *>(QStringLiteral("sweepThreshold"))->value(), -105);
        view.clear();
        QVERIFY(graph->isLive() && !live->isEnabled() && graph->recording().isEmpty());
        KSharedConfig::openConfig()->deleteGroup(key);
    }

    void analyzerComparesWithSignalShapes()
    {
        KSharedConfig::openConfig()->deleteGroup(QStringLiteral("Spectrum"));
        SweepView view;
        view.resize(1000, 800);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        auto *graph = view.graph();
        auto *list = view.findChild<QListWidget *>(QStringLiteral("sweepShapes"));
        auto *text = view.findChild<QLabel *>(QStringLiteral("sweepShapeText"));
        auto *pages = view.findChild<QTabWidget *>(QStringLiteral("sweepPages"));
        QVERIFY(list && text && pages);
        pages->setCurrentIndex(3);
        QCOMPARE(list->count(), SignalShapes::in(Band::Band24).size() + 1);
        QVERIFY(graph->shape().outline.isEmpty());
        const auto choose = [&](const QString &id) {
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->data(Qt::UserRole).toString() == id) {
                    list->setCurrentRow(i);
                }
            }
            return graph->shape().id == id;
        };
        const Sweep s{2400000, 1000000, QList<float>(95, -104)};
        graph->add(s, 1000000);
        QVERIFY(choose(QStringLiteral("zigbee")));
        QVERIFY(text->text().contains(graph->shape().name));
        QCOMPARE(graph->shapePosition(), QPointF(2425, -50));
        QTest::keyClick(graph, Qt::Key_Right);
        QTest::keyClick(graph, Qt::Key_Down);
        QCOMPARE(graph->shapePosition(), QPointF(2426, -51));
        QTest::mouseClick(graph, Qt::LeftButton, {}, {graph->width() / 2, 60});
        QVERIFY(graph->shapePosition().x() > 2440 && graph->shapePosition().x() < 2460);
        QVERIFY(choose(QStringLiteral("microwave")));
        snapshot(&view, QStringLiteral("spectrum-shapes"));
        // Bluetooth is always in the same place.
        QVERIFY(choose(QStringLiteral("bluetooth")));
        QTest::keyClick(graph, Qt::Key_Right);
        QTest::keyClick(graph, Qt::Key_Up);
        QCOMPARE(graph->shapePosition(), QPointF(2441, -49));
        // Another band has other examples and starts without one.
        view.setBand(Band::Band5);
        QCOMPARE(list->count(), SignalShapes::in(Band::Band5).size() + 1);
        QVERIFY(graph->shape().outline.isEmpty());
        QVERIFY(choose(QStringLiteral("wifi-80")));
        QVERIFY(choose(QString()));
        QVERIFY(graph->shape().outline.isEmpty());
    }

    void analyzerKeepsOwnSignalShapes()
    {
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        const QString path = folder + QStringLiteral("/signal-shapes.json");
        QFile::remove(path);
        QFile::remove(path + QStringLiteral(".damaged"));
        Sweep s{2400000, 1000000, QList<float>(95, -100)};
        std::fill(s.dbm.begin() + 50, s.dbm.begin() + 56, -50.0f);
        {
            SweepView view;
            view.resize(1100, 850);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            auto *graph = view.graph();
            graph->add(s, 1000000);
            view.findChild<QTabWidget *>(QStringLiteral("sweepPages"))->setCurrentIndex(3);
            auto *list = view.findChild<QListWidget *>(QStringLiteral("sweepShapes"));
            auto *create = view.findChild<QPushButton *>(QStringLiteral("sweepNewShape"));
            auto *remove = view.findChild<QPushButton *>(QStringLiteral("sweepDeleteShape"));
            auto *save = view.findChild<QPushButton *>(QStringLiteral("sweepSaveShape"));
            auto *cancel = view.findChild<QPushButton *>(QStringLiteral("sweepCancelShape"));
            auto *name = view.findChild<QLineEdit *>(QStringLiteral("sweepShapeName"));
            auto *from = view.findChild<QDoubleSpinBox *>(QStringLiteral("sweepShapeFrom"));
            auto *to = view.findChild<QDoubleSpinBox *>(QStringLiteral("sweepShapeTo"));
            QVERIFY(list && create && remove && save && cancel && name && from && to);
            const int before = list->count();
            QVERIFY(!remove->isVisible());
            create->click();
            QVERIFY(save->isVisible() && !save->isEnabled() && !list->isEnabled());
            // Dragging in the graph fills in the frequencies.
            const int y = 80;
            QTest::mousePress(graph, Qt::LeftButton, {}, {graph->width() / 2, y});
            QMouseEvent move(QEvent::MouseMove,
                             QPointF(graph->width() / 2.0 + 150, y),
                             graph->mapToGlobal(QPointF(graph->width() / 2.0 + 150, y)),
                             Qt::NoButton,
                             Qt::LeftButton,
                             {});
            QApplication::sendEvent(graph, &move);
            QTest::mouseRelease(graph, Qt::LeftButton, {}, {graph->width() / 2 + 150, y});
            QVERIFY(graph->rangeTo() > graph->rangeFrom() + 5);
            QVERIFY(std::abs(from->value() - graph->rangeFrom()) < 0.1 && std::abs(to->value() - graph->rangeTo()) < 0.1);
            // Nothing there: said, not saved.
            from->setValue(2410);
            to->setValue(2430);
            name->setText(QStringLiteral("Camera"));
            save->click();
            QVERIFY(save->isVisible() && !QFile::exists(path));
            from->setValue(2445);
            to->setValue(2462);
            QCOMPARE(graph->rangeFrom(), 2445.0);
            snapshot(&view, QStringLiteral("spectrum-new-shape"));
            save->click();
            QVERIFY(!save->isVisible() && list->isEnabled());
            QCOMPARE(list->count(), before + 1);
            QCOMPARE(graph->shape().name, QStringLiteral("Camera"));
            QVERIFY(remove->isVisible());
            create->click();
            cancel->click();
            QCOMPARE(list->count(), before + 1);
        }
        // Kept, only for its own band, and deleted after confirmation.
        {
            SweepView view;
            view.show();
            auto *list = view.findChild<QListWidget *>(QStringLiteral("sweepShapes"));
            view.setBand(Band::Band5);
            QCOMPARE(list->count(), SignalShapes::in(Band::Band5).size() + 1);
            view.setBand(Band::Band24);
            QCOMPARE(list->item(1)->text(), QStringLiteral("Camera"));
            list->setCurrentRow(1);
            for (const bool confirm : {false, true}) {
                answerNextDialog(confirm ? KStandardGuiItem::del().text() : KStandardGuiItem::cancel().text());
                view.findChild<QPushButton *>(QStringLiteral("sweepDeleteShape"))->click();
                QCOMPARE(list->count(), SignalShapes::in(Band::Band24).size() + (confirm ? 1 : 2));
            }
        }
        // A damaged file is set aside, not overwritten.
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("damaged");
        file.close();
        SweepView view;
        QCOMPARE(view.findChild<QListWidget *>(QStringLiteral("sweepShapes"))->count(), SignalShapes::in(Band::Band24).size() + 1);
        QVERIFY(!QFile::exists(path) && QFile::exists(path + QStringLiteral(".damaged")));
        QFile::remove(path + QStringLiteral(".damaged"));
    }

    void analyzerDrawsTheChosenNetworks()
    {
        const auto network = [](const char *bssid, const char *ssid, int channel, int mhz, double dbm) {
            BssInfo b;
            b.bssid = QLatin1StringView(bssid);
            b.ssid = QLatin1StringView(ssid);
            b.channel = channel;
            b.freqMhz = mhz;
            b.signalDbm = dbm;
            return b;
        };
        const auto first = network("00:00:5e:00:53:01", "Example", 1, 2412, -50);
        const auto second = network("00:00:5e:00:53:02", "Guest", 6, 2437, -60);
        const auto third = network("00:00:5e:00:53:03", "", 11, 2462, -70);
        const auto other = network("00:00:5e:00:53:04", "Example", 36, 5180, -55);
        SweepView view;
        view.resize(1000, 800);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        view.findChild<QTabWidget *>(QStringLiteral("sweepPages"))->setCurrentIndex(2);
        auto *table = view.findChild<QTreeWidget *>(QStringLiteral("sweepNetworks"));
        auto *filter = view.findChild<QLineEdit *>(QStringLiteral("sweepNetworkFilter"));
        auto *all = view.findChild<QToolButton *>(QStringLiteral("sweepNetworksAll"));
        auto *none = view.findChild<QToolButton *>(QStringLiteral("sweepNetworksNone"));
        QVERIFY(table && filter && all && none);
        const auto drawn = [&] {
            QStringList names;
            for (const auto &b : view.graph()->networks()) {
                names << b.bssid.right(2);
            }
            names.sort();
            return names.join(u' ');
        };
        view.setNetworks({first, second, other});
        QCOMPARE(table->topLevelItemCount(), 2); // of this band
        QCOMPARE(drawn(), QStringLiteral("01 02 04"));
        // The strongest first; not that one.
        table->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
        QCOMPARE(drawn(), QStringLiteral("02 04"));
        // The choice survives a scan, and a new network appears.
        view.setNetworks({first, second, third, other});
        QCOMPARE(drawn(), QStringLiteral("02 03 04"));
        QCOMPARE(table->topLevelItem(0)->checkState(0), Qt::Unchecked);
        // None: a new one stays away too. With a search only what it found.
        none->click();
        QCOMPARE(drawn(), QString());
        view.setNetworks({first, second, third, network("00:00:5e:00:53:05", "New", 1, 2412, -40)});
        QCOMPARE(drawn(), QString());
        filter->setText(QStringLiteral("gue"));
        QCOMPARE(table->topLevelItemCount(), 1);
        all->click();
        filter->clear();
        QCOMPARE(table->topLevelItemCount(), 4);
        QCOMPARE(drawn(), QStringLiteral("02"));
        snapshot(&view, QStringLiteral("spectrum-networks"));
        all->click();
        QCOMPARE(drawn(), QStringLiteral("01 02 03 05"));
    }

    void drawnViewsDescribeTheirValues()
    {
        // What is only drawn (spectrum, signal chart, stars, gauge, score)
        // is also there as text for a screen reader.
        m_ifaces = {fakeInterface(4300, "wlfake0")};
        MainWindow *window = fakeWindow();
        m_scanner->results = someResults();
        finishScan(window, m_scanner->interface().ifindex);
        auto *spectrum = window->findChild<ChannelGraph *>();
        QVERIFY(spectrum);
        QVERIFY(!spectrum->accessibleName().isEmpty());
        QCOMPARE(spectrum->accessibleDescription(), spectrum->accessibleSummary());
        QVERIFY2(spectrum->accessibleDescription().contains(QStringLiteral("Example")), qPrintable(spectrum->accessibleDescription()));
        QVERIFY(spectrum->accessibleDescription().contains(QStringLiteral("-50")));
        auto *chart = window->findChild<SignalChart *>();
        QVERIFY(chart && !chart->accessibleName().isEmpty());
        QCOMPARE(chart->accessibleDescription(), i18nc("@info:accessible", "No signal measured yet."));
        auto *gauge = window->findChild<QWidget *>(QStringLiteral("speedGauge"));
        QVERIFY(gauge && !gauge->accessibleName().isEmpty() && !gauge->accessibleDescription().isEmpty());
        const auto ratings = window->findChildren<ChannelRatingView *>();
        QVERIFY(!ratings.isEmpty());
        bool rated = false;
        for (auto *view : ratings) {
            QVERIFY(view->focusPolicy() & Qt::TabFocus);
            for (int i = 0; i < view->topLevelItemCount(); ++i) {
                const QString text = view->topLevelItem(i)->data(ChannelRatingView::RatingColumn, Qt::AccessibleTextRole).toString();
                QVERIFY(!text.isEmpty());
                rated = true;
            }
        }
        QVERIFY(rated);
        discard(window);
    }

    void everyPageWorksWithoutMouse()
    {
        // Ctrl+PageDown reaches every page, and Tab reaches every control
        // on it, including the drawn graphs that can be operated.
        m_ifaces = {fakeInterface(4301, "wlfake0")};
        MainWindow *window = fakeWindow();
        m_scanner->results = someResults();
        finishScan(window, m_scanner->interface().ifindex);
        window->activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto *tabs = window->findChild<QTabWidget *>();
        QVERIFY(tabs);
        tabs->setCurrentIndex(0);
        tabs->tabBar()->setFocus();
        QStringList missing;
        for (int page = 0; page < tabs->count(); ++page) {
            QCOMPARE(tabs->currentIndex(), page);
            QWidget *current = tabs->currentWidget();
            QSet<QWidget *> wanted;
            for (auto *w : current->findChildren<QWidget *>()) {
                if (w->isVisibleTo(window) && w->isEnabled() && (w->focusPolicy() & Qt::TabFocus) && !w->focusProxy()
                    && !qobject_cast<QAbstractScrollArea *>(w->parentWidget())) {
                    wanted.insert(w);
                }
            }
            QSet<QWidget *> reached;
            tabs->tabBar()->setFocus();
            // Once round the whole window: the focus ends on the tab bar again.
            for (int i = 0; i < 400 && !reached.contains(wanted); ++i) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
                reached.insert(QApplication::focusWidget());
                if (QApplication::focusWidget() == tabs->tabBar()) {
                    break;
                }
            }
            for (auto *w : std::as_const(wanted)) {
                if (!reached.contains(w)) {
                    missing << QStringLiteral("%1: %2 %3 %4")
                                   .arg(tabs->tabText(page),
                                        QString::fromLatin1(w->metaObject()->className()),
                                        w->objectName(),
                                        w->accessibleName().isEmpty() && qobject_cast<QAbstractButton *>(w) ? qobject_cast<QAbstractButton *>(w)->text()
                                                                                                            : w->accessibleName());
                }
            }
            tabs->tabBar()->setFocus();
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_PageDown, Qt::ControlModifier);
        }
        QVERIFY2(missing.isEmpty(), qPrintable(missing.join(u'\n')));
        QCOMPARE(tabs->currentIndex(), 0); // wrapped around to the first page
        discard(window);
    }

    void timeGraphWithoutAdapter()
    {
        // R8: the live timer must not ask for a scan without an interface;
        // that would replace the "no interface" message every 5 seconds.
        m_ifaces = {};
        MainWindow *window = fakeWindow();
        QCOMPARE(m_scanner->interface().ifindex, 0);
        auto *tabs = window->findChild<QTabWidget *>();
        auto *live = window->findChild<QTimer *>(QStringLiteral("liveScanTimer"));
        tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        const int starts = m_scanner->starts;
        QSignalSpy scanFailed(m_scanner, &Scanner::scanFailed);
        QSignalSpy fired(live, &QTimer::timeout);
        live->setInterval(10);
        QVERIFY(fired.wait(2000));
        live->stop();
        QCOMPARE(m_scanner->starts, starts);
        QCOMPARE(scanFailed.size(), 0);
        discard(window);
    }

    void noScansDuringSpeedTest()
    {
        // R5: a scan takes the adapter off its channel; neither the live scan
        // nor "Scan Continuously" may scan while a speed test runs.
        TestHttpServer server;
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        finishScan(window, 4100);
        auto *tabs = window->findChild<QTabWidget *>();
        auto *view = window->findChild<SpeedTestView *>();
        auto *live = window->findChild<QTimer *>(QStringLiteral("liveScanTimer"));
        auto *autoTimer = window->findChild<QTimer *>(QStringLiteral("autoScanTimer"));
        QVERIFY(view && live && autoTimer);
        tabs->setCurrentWidget(view);
        view->findChild<QComboBox *>(QStringLiteral("speedServerKind"))->setCurrentIndex(1);
        view->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"))->setText(server.baseUrl().toString());
        SpeedTest *test = view->speedTest();
        test->setPhaseDurationMs(3000);
        test->setPingCount(2);
        test->setStreams(1);
        test->setChunkBytes(1048576, 262144);
        QSignalSpy done(test, &SpeedTest::finished);
        view->findChild<QPushButton *>(QStringLiteral("speedStart"))->click();
        QVERIFY(test->isRunning());

        const int starts = m_scanner->starts;
        tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        QVERIFY(!live->isActive());
        window->actionCollection()->action(QStringLiteral("auto_scan"))->setChecked(true);
        QSignalSpy fired(autoTimer, &QTimer::timeout);
        autoTimer->setInterval(10);
        QVERIFY(fired.wait(2000));
        QCOMPARE(m_scanner->starts, starts);
        window->actionCollection()->action(QStringLiteral("auto_scan"))->setChecked(false);

        // After the test the live scan picks up again.
        QVERIFY(done.wait(30000));
        QVERIFY(live->isActive());
        discard(window);
    }

    void channelRatingListsCandidates()
    {
        // The rating table beside the spectrum shows every ranked channel in
        // channel order, with the quietest one recommended.
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        BssInfo busy;
        busy.bssid = QStringLiteral("02:00:00:00:00:03");
        busy.ssid = QStringLiteral("Busy");
        busy.freqMhz = 2412;
        busy.channel = 1;
        busy.signalDbm = -40;
        m_scanner->results = someResults() + QList<BssInfo>{busy};
        finishScan(window, 4100);
        auto *tabs = window->findChild<QTabWidget *>();
        tabs->setCurrentIndex(tabIndex(tabs, "Channels"));
        auto *rating = window->findChild<ChannelRatingView *>();
        QVERIFY(rating);
        QCOMPARE(rating->topLevelItemCount(), 3); // 2.4 GHz: 1, 6 and 11
        QStringList channels;
        for (int i = 0; i < 3; ++i) {
            channels << rating->topLevelItem(i)->text(ChannelRatingView::ChannelColumn);
        }
        QCOMPARE(channels, (QStringList{QStringLiteral("1"), QStringLiteral("6"), QStringLiteral("11")}));
        auto *one = rating->topLevelItem(0);
        auto *eleven = rating->topLevelItem(2);
        QCOMPARE(one->text(ChannelRatingView::CountColumn), QStringLiteral("2"));
        QVERIFY(!one->data(ChannelRatingView::RatingColumn, ChannelRatingView::RecommendedRole).toBool());
        QVERIFY(eleven->data(ChannelRatingView::RatingColumn, ChannelRatingView::RecommendedRole).toBool());
        QCOMPARE(eleven->data(ChannelRatingView::RatingColumn, ChannelRatingView::StarsRole).toDouble(), 10.0);
        snapshot(window, QStringLiteral("channel-rating"));
        discard(window);
    }

    void placeholdersInSsidStayLiteral()
    {
        // B9: an SSID with "%1" must not swallow the BSSID or channel in the
        // label of the access point list.
        Survey survey;
        BssInfo b;
        b.bssid = QStringLiteral("02:00:00:00:00:09");
        b.ssid = QStringLiteral("%1 %2");
        b.freqMhz = 2437;
        b.channel = 6;
        b.signalDbm = -50;
        survey.addPoint(QPointF(10, 10), {b}, StationInfo{});
        HeatmapPanel panel(&survey);
        panel.selectBssid(b.bssid);
        QStringList items;
        for (auto *combo : panel.findChildren<QComboBox *>()) {
            for (int i = 0; i < combo->count(); ++i) {
                items << combo->itemText(i);
            }
        }
        QVERIFY2(items.contains(QStringLiteral("%1 %2 — 02:00:00:00:00:09 (ch 6)")), qPrintable(items.join(QLatin1Char('|'))));
    }

    void speedTextRoundsBeforeChoosingUnit()
    {
        QLocale::setDefault(QLocale::c());
        QCOMPARE(SpeedTestView::speedText(93.44), QStringLiteral("93.4 Mbps"));
        QCOMPARE(SpeedTestView::speedText(99.96), QStringLiteral("100 Mbps"));
        QCOMPARE(SpeedTestView::speedText(940.2), QStringLiteral("940 Mbps"));
        QCOMPARE(SpeedTestView::speedText(999.96), QStringLiteral("1.00 Gbps"));
        QCOMPARE(SpeedTestView::speedText(1204), QStringLiteral("1.20 Gbps"));
        QCOMPARE(SpeedTestView::speedText(NAN), QStringLiteral("– Mbps"));
    }

    void hostileSpeedTestHistoryIsValidated()
    {
        // R9: the state file is not trusted. Out of range numbers must not
        // reach integer conversions (UBSan) and are not shown as results.
        KConfigGroup group = KSharedConfig::openStateConfig()->group(QStringLiteral("SpeedTest"));
        const QByteArray saved = group.readEntry("History", QByteArray());
        group.writeEntry("History", QByteArray(R"([
            {"time": 1e300, "down": 50},
            {"time": "soon", "down": 50},
            {"time": -5, "down": 50},
            {"time": 1765100000000, "down": -3, "up": 1e300, "ping": "x", "jitter": 2,
             "signal": 1e300, "channel": 1e12, "ssid": "Example", "route": "wlan0"},
            {"time": 1765100000000, "down": 120.4, "up": 30, "ping": 12, "jitter": 1.5,
             "signal": -61.4, "channel": 36, "ssid": "Example"},
            "not an object", 17, null
        ])"));
        writeConfigNow(group);
        QLocale::setDefault(QLocale::c());
        SpeedTestView view;
        QCOMPARE(view.history().size(), 2);
        QTreeWidgetItem *hostile = view.historyList()->topLevelItem(0);
        QCOMPARE(hostile->text(1), QStringLiteral("– Mbps"));
        QCOMPARE(hostile->text(2), QStringLiteral("– Mbps"));
        QCOMPARE(hostile->text(6), QStringLiteral("–"));
        QCOMPARE(hostile->text(7), QStringLiteral("–"));
        QCOMPARE(hostile->text(4), QStringLiteral("2.0 ms"));
        QTreeWidgetItem *good = view.historyList()->topLevelItem(1);
        QCOMPARE(good->text(1), QStringLiteral("120 Mbps"));
        QCOMPARE(good->text(6), QStringLiteral("36"));
        QCOMPARE(good->text(7), QStringLiteral("-61 dBm"));
        group.writeEntry("History", saved);
        writeConfigNow(group);
    }

    void aboutWindowIsTheSimpleOne()
    {
        // Help > About opens one plain window like the sister applications:
        // mascot, version, makers (Infodatek), licence and website, instead
        // of the KDE dialog with tabs.
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        QAction *about = window->actionCollection()->action(KStandardAction::name(KStandardAction::AboutApp));
        QVERIFY(about);
        about->trigger();
        AboutDialog *dialog = nullptr;
        QTRY_VERIFY((dialog = window->findChild<AboutDialog *>()) != nullptr);
        QTRY_VERIFY(dialog->isVisible());
        for (QWidget *top : QApplication::topLevelWidgets()) {
            QVERIFY2(!top->inherits("KAboutApplicationDialog") || !top->isVisible(), "the KDE About dialog opened as well");
        }
        const QString text = dialog->textLabel()->text();
        QVERIFY(text.contains(QStringLiteral("SignalSquirrel 0")));
        QVERIFY(text.contains(QStringLiteral("Infodatek")));
        QVERIFY(text.contains(QStringLiteral("GNU General Public License")));
        QVERIFY(text.contains(AboutDialog::homepage()));
        QVERIFY(text.contains(QStringLiteral("Qt ")));
        QVERIFY(!dialog->findChild<QLabel *>(QStringLiteral("aboutMascot"))->pixmap().isNull());
        QVERIFY(dialog->textLabel()->openExternalLinks());
        snapshot(dialog, QStringLiteral("about"));
        dialog->accept();
        QTRY_VERIFY(window->findChild<AboutDialog *>() == nullptr);
        discard(window);
    }

    void rateLimitCountsDownOnStart()
    {
        // A server that answers 429 with Retry-After: Start counts down and
        // stays disabled for that server until the wait is over, also after a
        // restart; another server can be tested meanwhile.
        TestHttpServer server;
        server.status = 429;
        server.retryAfter = "90";
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *tabs = window->findChild<QTabWidget *>();
        auto *view = window->findChild<SpeedTestView *>();
        tabs->setCurrentWidget(view);
        qint64 now = QDateTime(QDate(2026, 12, 9), QTime(10, 0)).toMSecsSinceEpoch();
        view->setClock([&now] {
            return now;
        });
        auto *kind = view->findChild<QComboBox *>(QStringLiteral("speedServerKind"));
        auto *url = view->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"));
        auto *start = view->findChild<QPushButton *>(QStringLiteral("speedStart"));
        kind->setCurrentIndex(1);
        url->setText(server.baseUrl().toString());
        SpeedTest *test = view->speedTest();
        test->setPhaseDurationMs(400);
        test->setPingCount(2);
        QSignalSpy failed(test, &SpeedTest::failed);
        start->click();
        QVERIFY(failed.wait(10000));

        QCOMPARE(view->waitRemainingMs(), qint64(90000));
        QVERIFY(!start->isEnabled());
        QVERIFY2(start->text().contains(QStringLiteral("1:30")), qPrintable(start->text()));
        bool told = false;
        for (auto *label : view->findChildren<QLabel *>()) {
            told = told || label->text().contains(QStringLiteral("10:01"));
        }
        QVERIFY2(told, "the page says from when the server can be tested again");
        // A password in the address is not written down with the wait, and the
        // wait also applies to the address without it.
        const KConfigGroup waitState = KSharedConfig::openStateConfig()->group(QStringLiteral("SpeedTest"));
        const QString stored = waitState.readEntry("WaitServer", QString());
        QVERIFY(!stored.isEmpty());
        QUrl secret = server.baseUrl();
        secret.setUserInfo(QStringLiteral("alex:hunter2"));
        const auto warned = [view] {
            const auto labels = view->findChildren<QLabel *>();
            return std::any_of(labels.cbegin(), labels.cend(), [](const QLabel *label) {
                return label->text().contains(SpeedTestView::credentialsWarning().toHtmlEscaped());
            });
        };
        QVERIFY(!warned());
        url->setText(secret.toString());
        QVERIFY(warned());
        QCOMPARE(view->waitRemainingMs(), qint64(90000));
        url->setText(server.baseUrl().toString());
        QVERIFY(!warned());
        // Clicking or starting otherwise does nothing during the wait.
        view->startTest();
        QVERIFY(!test->isRunning());

        now += 89500;
        QTRY_VERIFY(start->text().contains(QStringLiteral("0:01")));
        // Cloudflare did not ask to wait.
        kind->setCurrentIndex(0);
        QVERIFY(start->isEnabled());
        QCOMPARE(view->waitRemainingMs(), qint64(0));
        kind->setCurrentIndex(1);
        QVERIFY(!start->isEnabled());

        // The wait is remembered across a restart.
        discard(window);
        MainWindow *again = fakeWindow();
        auto *reopened = again->findChild<SpeedTestView *>();
        reopened->setClock([&now] {
            return now;
        });
        QCOMPARE(reopened->waitRemainingMs(), qint64(500));
        auto *startAgain = reopened->findChild<QPushButton *>(QStringLiteral("speedStart"));
        QVERIFY(!startAgain->isEnabled());
        now += 500;
        QTRY_VERIFY(startAgain->isEnabled());
        QCOMPARE(startAgain->text().remove(QLatin1Char('&')), i18nc("@action:button", "Start Test"));
        // A clock set far back does not mean a wait of days.
        now -= qint64(10) * 24 * 60 * 60 * 1000;
        QVERIFY(reopened->waitRemainingMs() <= SpeedTest::MaxRetryAfterMs);
        KConfigGroup state = KSharedConfig::openStateConfig()->group(QStringLiteral("SpeedTest"));
        state.deleteEntry("WaitServer");
        state.deleteEntry("WaitUntil");
        writeConfigNow(state);
        discard(again);
    }

    void manyCloudflareTestsWarn()
    {
        // From five Cloudflare tests in an hour the page warns that Cloudflare
        // may block the address and points to an own LibreSpeed server.
        const qint64 now = QDateTime(QDate(2026, 12, 9), QTime(10, 0)).toMSecsSinceEpoch();
        const QString cloudflare = SpeedTestServer::cloudflare().displayName();
        QJsonArray history;
        for (int i = 0; i < 4; ++i) {
            history.append(QJsonObject{{QStringLiteral("time"), double(now - (i + 1) * 5 * 60 * 1000)}, {QStringLiteral("server"), cloudflare}});
        }
        // Older than an hour, or another server: not counted.
        history.append(QJsonObject{{QStringLiteral("time"), double(now - 2 * SpeedTestView::HourMs)}, {QStringLiteral("server"), cloudflare}});
        history.append(QJsonObject{{QStringLiteral("time"), double(now - 60000)}, {QStringLiteral("server"), QStringLiteral("speedtest.lan")}});
        KConfigGroup state = KSharedConfig::openStateConfig()->group(QStringLiteral("SpeedTest"));
        state.writeEntry("History", QJsonDocument(history).toJson(QJsonDocument::Compact));
        writeConfigNow(state);

        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *view = window->findChild<SpeedTestView *>();
        qint64 clock = now;
        view->setClock([&clock] {
            return clock;
        });
        view->findChild<QComboBox *>(QStringLiteral("speedServerKind"))->setCurrentIndex(0);
        // Compared with the texts themselves, so the test passes in any language.
        const auto shows = [&view](const QString &text) {
            for (auto *label : view->findChildren<QLabel *>()) {
                if (label->text().contains(text.toHtmlEscaped())) {
                    return true;
                }
            }
            return false;
        };
        const auto warned = [&] {
            return shows(SpeedTestView::manyTestsWarning(view->recentCloudflareTests()));
        };
        const auto tipped = [&] {
            return shows(SpeedTestView::surveyTip());
        };
        QCOMPARE(view->recentCloudflareTests(), 4);
        QVERIFY(!warned());
        QVERIFY(tipped());

        // One more test in the history: five within the hour.
        history.append(QJsonObject{{QStringLiteral("time"), double(now - 1000)}, {QStringLiteral("server"), cloudflare}});
        state.writeEntry("History", QJsonDocument(history).toJson(QJsonDocument::Compact));
        writeConfigNow(state);
        discard(window);
        window = fakeWindow();
        view = window->findChild<SpeedTestView *>();
        view->setClock([&clock] {
            return clock;
        });
        QCOMPARE(view->recentCloudflareTests(), SpeedTestView::ManyCloudflareTests);
        QVERIFY(warned());
        // Not for an own server.
        view->findChild<QComboBox *>(QStringLiteral("speedServerKind"))->setCurrentIndex(1);
        QVERIFY(!warned());
        view->findChild<QComboBox *>(QStringLiteral("speedServerKind"))->setCurrentIndex(0);
        // An hour later the old tests no longer count.
        clock += SpeedTestView::HourMs;
        view->setClock([&clock] {
            return clock;
        });
        QCOMPARE(view->recentCloudflareTests(), 0);
        QVERIFY(!warned());
        state.deleteEntry("History");
        writeConfigNow(state);
        discard(window);
    }

    void speedServerRowKeepsItsShape()
    {
        // Switching between Cloudflare and an own server must not move the
        // server list or resize Start: the list stays next to its label with
        // the same width, Start keeps one size at the right edge, and the
        // address field has a fixed width instead of filling the row.
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *tabs = window->findChild<QTabWidget *>();
        auto *view = window->findChild<SpeedTestView *>();
        QVERIFY(view);
        tabs->setCurrentWidget(view);
        auto *kind = view->findChild<QComboBox *>(QStringLiteral("speedServerKind"));
        auto *url = view->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"));
        auto *start = view->findChild<QPushButton *>(QStringLiteral("speedStart"));

        kind->setCurrentIndex(1);
        QTRY_VERIFY(url->isVisible());
        QApplication::processEvents();
        url->setText(QStringLiteral("http://speedtest.example/"));
        snapshot(window, QStringLiteral("speed-row-own"));
        const QRect ownKind = kind->geometry();
        const QRect ownStart = start->geometry();
        const int urlWidth = url->width();

        kind->setCurrentIndex(0);
        QTRY_VERIFY(!url->isVisible());
        QApplication::processEvents();
        QCOMPARE(kind->geometry(), ownKind);
        QCOMPARE(start->geometry(), ownStart);
        snapshot(window, QStringLiteral("speed-row-cloudflare"));

        // Start ends where the history list below ends: the right edge.
        QCOMPARE(start->geometry().right(), view->historyList()->geometry().right());
        // Wider than its text, but far from the whole row.
        QVERIFY(start->width() > start->sizeHint().width());
        QVERIFY(start->width() < view->width() / 3);
        // The address field does not grow with the window.
        window->resize(1600, 800);
        kind->setCurrentIndex(1);
        QTRY_VERIFY(url->isVisible());
        QCOMPARE(url->width(), urlWidth);
        QVERIFY(urlWidth < view->width() / 2);
        discard(window);
    }

    void speedTestRunsAndIsRemembered()
    {
        // A complete run against a local LibreSpeed stand-in; the result is
        // listed with the interface the traffic went through, and still there
        // after a restart. Nothing reaches the internet.
        TestHttpServer server;
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *tabs = window->findChild<QTabWidget *>();
        auto *view = window->findChild<SpeedTestView *>();
        QVERIFY(view);
        tabs->setCurrentWidget(view);
        const int before = view->historyList()->topLevelItemCount();

        // Cloudflare while the default route is a cable: the page says so.
        view->setRouteProvider([] {
            return QStringList{QStringLiteral("eth0")};
        });
        auto *kind = view->findChild<QComboBox *>(QStringLiteral("speedServerKind"));
        kind->setCurrentIndex(0);
        bool warned = false;
        for (auto *label : view->findChildren<QLabel *>()) {
            warned = warned || (label->text().contains(QStringLiteral("eth0")) && label->text().contains(QStringLiteral("wlfake0")));
        }
        QVERIFY(warned);

        // Own server without an address: Start is disabled.
        kind->setCurrentIndex(1);
        auto *url = view->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"));
        auto *start = view->findChild<QPushButton *>(QStringLiteral("speedStart"));
        url->clear();
        QVERIFY(!start->isEnabled());
        url->setText(server.baseUrl().toString());
        QVERIFY(start->isEnabled());

        SpeedTest *test = view->speedTest();
        test->setPhaseDurationMs(400);
        test->setPingCount(2);
        test->setStreams(2);
        test->setChunkBytes(1048576, 262144);
        QSignalSpy done(test, &SpeedTest::finished);
        start->click();
        QVERIFY(test->isRunning());
        QVERIFY(done.wait(15000));
        QCOMPARE(view->historyList()->topLevelItemCount(), before + 1);
        QTreeWidgetItem *row = view->historyList()->topLevelItem(0);
        QCOMPARE(row->text(8), interfaceLabel(loopbackName())); // the route to the server, not the default route
        QCOMPARE(row->text(9), QStringLiteral("127.0.0.1"));
        snapshot(window, QStringLiteral("speed-test"));
        discard(window);

        MainWindow *again = fakeWindow();
        auto *reopened = again->findChild<SpeedTestView *>();
        QCOMPARE(reopened->historyList()->topLevelItemCount(), before + 1);
        QCOMPARE(reopened->history().first().routeInterface, loopbackName());
        QVERIFY(reopened->history().first().downloadMbps > 0);
        // The server choice is remembered too.
        QCOMPARE(reopened->findChild<QLineEdit *>(QStringLiteral("speedServerUrl"))->text(), server.baseUrl().toString());
        discard(again);
    }

    void adapterThatComesAndGoesIsFollowed()
    {
        // Review N10: NetworkManager reports a device change; a removed adapter
        // is no longer used, a replugged one (new index) is selected again.
        m_ifaces = {fakeInterface(4100, "wlfake0")};
        MainWindow *window = fakeWindow();
        QCOMPARE(m_scanner->interface().ifindex, 4100);
        QAction *scan = window->actionCollection()->action(QStringLiteral("scan_now"));

        m_ifaces.clear();
#ifdef Q_OS_WIN
        // Windows reports adapters through the WLAN notifications.
        Q_EMIT window->findChild<Nl80211Monitor *>()->interfacesChanged();
#else
        Q_EMIT NetworkManager::notifier()->deviceRemoved(QStringLiteral("/org/freedesktop/NetworkManager/Devices/99"));
#endif
        QTRY_COMPARE(m_scanner->interface().ifindex, 0);
        QVERIFY(!scan->isEnabled());

        m_ifaces = {fakeInterface(4107, "wlfake0")};
#ifdef Q_OS_WIN
        Q_EMIT window->findChild<Nl80211Monitor *>()->interfacesChanged();
#else
        Q_EMIT NetworkManager::notifier()->deviceAdded(QStringLiteral("/org/freedesktop/NetworkManager/Devices/100"));
#endif
        QTRY_COMPARE(m_scanner->interface().ifindex, 4107);
        QVERIFY(m_scanner->isScanning()); // a fresh picture of the new adapter
        discard(window);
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

    void timeGraphStaysWithItsSurvey()
    {
        // Signals measured at one place never end up in the survey of another.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4610, "wlfake0"), fakeInterface(4611, "wlfake1")};
        MainWindow *window = fakeWindow();
        auto *tabs = window->findChild<QTabWidget *>();
        auto *graph = window->findChild<TimeGraph *>();
        auto *pause = window->findChild<QToolButton *>(QStringLiteral("timePause"));
        auto *survey = window->findChild<Survey *>();
        QAction *save = window->actionCollection()->action(KStandardAction::name(KStandardAction::Save));
        const auto scan = [&] {
            m_scanner->requestScan();
            finishScan(window, m_scanner->interface().ifindex);
        };
        const auto showGraph = [&] {
            tabs->setCurrentIndex(tabIndex(tabs, "Time Graph"));
        };
        m_scanner->results = someResults();
        finishScan(window, m_scanner->interface().ifindex);
        showGraph();
        QCOMPARE(graph->visibleBssids().size(), 1);

        // Another survey without a graph: what was measured before is gone.
        const QString plain = writeSurvey(tmp, "plain.ssq", 1);
        QVERIFY(window->openFile(plain));
        showGraph();
        QVERIFY(graph->visibleBssids().isEmpty());
        QVERIFY(!graph->isPaused());
        save->trigger();
        Survey file;
        QVERIFY(file.load(plain, nullptr));
        QVERIFY(file.timeGraph().isEmpty());

        // A survey with a saved hour.
        const QString other = QStringLiteral("02:00:00:00:00:77");
        const QDateTime end(QDate(2026, 6, 1), QTime(12, 0), QTimeZone::UTC);
        const QString withGraph = writeSurvey(tmp, "with-graph.ssq", 1);
        {
            Survey s;
            QVERIFY(s.load(withGraph, nullptr));
            SignalHistory::Series series;
            series.bssid = other;
            series.ssid = QStringLiteral("Elsewhere");
            series.channel = 1;
            series.points = {{-60000, -50.0}, {0, -52.0}};
            s.setTimeGraph({series}, end);
            QVERIFY(s.save(withGraph, nullptr));
        }
        QVERIFY(window->openFile(withGraph));
        showGraph();
        QCOMPARE(graph->visibleBssids(), QStringList{other});
        // Scans and another adapter leave the saved hour alone, also in the file.
        scan();
        auto *select = qobject_cast<KSelectAction *>(window->actionCollection()->action(QStringLiteral("interface")));
        Q_EMIT select->indexTriggered(m_scanner->interface().ifindex == 4610 ? 1 : 0);
        scan();
        QCOMPARE(graph->visibleBssids(), QStringList{other});
        QVERIFY(survey->addPoint({10, 10}, someResults(), {}) > 0);
        save->trigger();
        QVERIFY(file.load(withGraph, nullptr));
        QCOMPARE(file.points().size(), 2);
        QCOMPARE(file.timeGraph().size(), 1);
        QCOMPARE(file.timeGraph().first().bssid, other);
        QCOMPARE(file.timeGraph().first().points.size(), 2);
        QCOMPARE(file.timeGraphEnd().toMSecsSinceEpoch(), end.toMSecsSinceEpoch());

        // Resume measures live, without the saved hour in between.
        pause->setChecked(false);
        QVERIFY(graph->visibleBssids().isEmpty());
        scan();
        QCOMPARE(graph->visibleBssids(), QStringList{QStringLiteral("02:00:00:00:00:02")});
        save->trigger();
        QVERIFY(file.load(withGraph, nullptr));
        QCOMPARE(file.timeGraph().size(), 1);
        QCOMPARE(file.timeGraph().first().bssid, QStringLiteral("02:00:00:00:00:02"));

        // New: an empty graph that measures, also when a saved one was shown.
        QVERIFY(window->openFile(withGraph));
        QVERIFY(graph->isPaused());
        window->actionCollection()->action(KStandardAction::name(KStandardAction::New))->trigger();
        showGraph();
        QVERIFY(!graph->isPaused());
        QVERIFY(graph->visibleBssids().isEmpty());

        // The first floor plan starts a survey as well.
        scan();
        QCOMPARE(graph->visibleBssids().size(), 1);
        QImage plan(100, 80, QImage::Format_RGB32);
        plan.fill(Qt::white);
        const QString image = tmp.filePath(QStringLiteral("plan.png"));
        QVERIFY(plan.save(image));
        window->openFloorPlan(image);
        QCOMPARE(survey->floorPlan().size(), QSize(100, 80));
        showGraph();
        QVERIFY(graph->visibleBssids().isEmpty());

        // Clear also removes the saved hour, which is a change to save.
        QVERIFY(window->openFile(withGraph));
        QVERIFY(!survey->timeGraph().isEmpty());
        window->findChild<QToolButton *>(QStringLiteral("timeClear"))->click();
        QVERIFY(survey->timeGraph().isEmpty());
        QVERIFY(survey->isModified());
        discard(window);
    }

    void floorPlanFromPdfWithPages()
    {
        QTemporaryDir tmp;
        const QString path = tmp.filePath(QStringLiteral("building.pdf"));
        {
            QPdfWriter writer(path);
            writer.setPageMargins(QMarginsF());
            QPainter painter(&writer);
            painter.fillRect(QRect(0, 0, writer.width(), writer.height()), Qt::red);
            QVERIFY(writer.newPage());
            painter.fillRect(QRect(0, 0, writer.width(), writer.height()), Qt::blue);
        }
        m_ifaces = {fakeInterface(4625, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *survey = window->findChild<Survey *>();
        survey->clear();
        const auto answer = [this](bool accept) {
            QTimer::singleShot(200, this, [accept] {
                auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                auto *pages = dialog->findChild<QListWidget *>(QStringLiteral("pdfPages"));
                QVERIFY(pages);
                QCOMPARE(pages->count(), 2);
                pages->setCurrentRow(1);
                if (const QString dir = qEnvironmentVariable("SSQ_SCREENSHOT_DIR"); !dir.isEmpty()) {
                    dialog->grab().save(dir + QStringLiteral("/pdf-pages.png"));
                }
                dialog->done(accept ? QDialog::Accepted : QDialog::Rejected);
            });
        };
        answer(false);
        window->openFloorPlan(path);
        QVERIFY(survey->floorPlan().isNull());
        answer(true);
        window->openFloorPlan(path);
        const QImage plan = survey->floorPlan();
        QVERIFY(!plan.isNull());
        QCOMPARE(plan.pixelColor(plan.rect().center()), QColor(Qt::blue));
        QCOMPARE(survey->name(), QStringLiteral("building"));
        discard(window);
    }

    void deleteOnlyWorksOnTheSurveyPage()
    {
        // Del on another page must not remove a point nobody sees.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4620, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        auto *tabs = window->findChild<QTabWidget *>();
        QAction *remove = window->actionCollection()->action(QStringLiteral("delete_point"));
        QVERIFY(!remove->isEnabled());
        Q_EMIT window->findChild<FloorPlanView *>()->pointActivated(1);
        QVERIFY(remove->isEnabled());
        tabs->setCurrentIndex(0);
        QVERIFY(!remove->isEnabled());
        tabs->setCurrentIndex(tabIndex(tabs, "Site Survey"));
        QVERIFY(remove->isEnabled());
        remove->trigger();
        QCOMPARE(window->findChild<Survey *>()->points().size(), 1);
        QVERIFY(!remove->isEnabled());
        discard(window);
    }

    void unpluggedAdapterDropsTheMeasurement()
    {
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4630, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        finishScan(window, 4630);
        auto *view = window->findChild<FloorPlanView *>();
        Q_EMIT view->measureRequested(QPointF(100, 100));
        QVERIFY(m_scanner->isScanning());
        const auto replug = [&](const QList<WifiInterface> &interfaces) {
            m_ifaces = interfaces;
#ifdef Q_OS_WIN
            Q_EMIT window->findChild<Nl80211Monitor *>()->interfacesChanged();
#else
            Q_EMIT NetworkManager::notifier()->deviceRemoved(QStringLiteral("/org/freedesktop/NetworkManager/Devices/99"));
#endif
        };
        replug({});
        QTRY_COMPARE(m_scanner->interface().ifindex, 0);
        // The window no longer says to stay at this spot.
        QVERIFY2(window->statusBar()->currentMessage().isEmpty(), qPrintable(window->statusBar()->currentMessage()));
        // Back again: its first scan is not the measurement from before.
        m_scanner->results = someResults();
        replug({fakeInterface(4631, "wlfake0")});
        QTRY_COMPARE(m_scanner->interface().ifindex, 4631);
        finishScan(window, 4631);
        QCOMPARE(window->findChild<Survey *>()->points().size(), 2);
        // And a new measurement is possible.
        Q_EMIT view->measureRequested(QPointF(100, 100));
        finishScan(window, 4631);
        QCOMPARE(window->findChild<Survey *>()->points().size(), 3);
        discard(window);
    }

    void eventListIsBounded()
    {
        m_ifaces = {fakeInterface(4640, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *roaming = window->findChild<RoamingMonitor *>();
        QTreeWidget *list = nullptr;
        for (auto *candidate : window->findChildren<QTreeWidget *>()) {
            if (candidate->objectName() == QStringLiteral("mlmeEvents")) {
                list = candidate;
            }
        }
        QVERIFY(roaming && list);
        MlmeEvent event;
        event.type = MlmeEvent::Authenticate;
        for (int i = 0; i < RoamingMonitor::MaxEvents + 5; ++i) {
            event.statusCode = i;
            Q_EMIT roaming->eventAdded(event);
        }
        QCOMPARE(list->topLevelItemCount(), RoamingMonitor::MaxEvents);
        // The oldest ones went.
        QVERIFY(list->topLevelItem(0)->text(3).contains(QStringLiteral("5")));
        discard(window);
    }

    void lostEventsAreReported()
    {
        m_ifaces = {fakeInterface(4650, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *message = window->findChild<KMessageWidget *>();
        Q_EMIT window->findChild<Nl80211Monitor *>()->eventsLost();
        QCOMPARE(message->messageType(), KMessageWidget::Warning);
        QTRY_VERIFY(message->isVisible());
        discard(window);
    }

    void tagsInAnSsidAreShownInTooltips()
    {
        // The status bar and the Time Graph show names from the air as they are.
        m_ifaces = {fakeInterface(4660, "wlfake0")};
        MainWindow *window = fakeWindow();
        auto *status = window->findChild<KSqueezedTextLabel *>();
        const QString hostile = QStringLiteral("<h1>FREE</h1><img src=x>").repeated(20);
        status->setText(hostile);
        QTRY_VERIFY(status->isSqueezed());
        QHelpEvent help(QEvent::ToolTip, QPoint(2, 2), status->mapToGlobal(QPoint(2, 2)));
        QApplication::sendEvent(status, &help);
        QVERIFY(QToolTip::text().contains(QStringLiteral("&lt;h1&gt;FREE")));
        QVERIFY(!QToolTip::text().contains(QStringLiteral("<h1>")));
        QToolTip::hideText();
        discard(window);

        SignalHistory history;
        SignalHistory::Series series;
        series.bssid = QStringLiteral("<h1>big</h1>");
        series.ssid = QStringLiteral("<u>x</u>");
        series.channel = 1;
        series.points = {{-1000, -60.0}, {0, -60.0}};
        history.restore({series}, SignalHistory::monotonicNowMs());
        TimeGraph graph(&history);
        graph.resize(600, 300);
        graph.show();
        QVERIFY(QTest::qWaitForWindowExposed(&graph));
        graph.setBand(Band::Band24);
        graph.setPaused(true);
        QString tip;
        for (int y = 0; y < graph.height() && tip.isEmpty(); y += 4) {
            const QPoint pos(graph.width() - 14, y);
            QHelpEvent over(QEvent::ToolTip, pos, graph.mapToGlobal(pos));
            QApplication::sendEvent(&graph, &over);
            tip = QToolTip::text();
        }
        QVERIFY(tip.contains(QStringLiteral("&lt;h1&gt;big")));
        QVERIFY(!tip.contains(QStringLiteral("<h1>")));
        QToolTip::hideText();
    }

    void damagedFloorPlanKeepsTheOriginalFile()
    {
        // The plan cannot be read: Save must not write the survey back without it.
        QTemporaryDir tmp;
        const QString path = tmp.filePath(QStringLiteral("<b>damaged.ssq"));
        QFile file(path);
#ifdef Q_OS_WIN
        file.setFileName(tmp.filePath(QStringLiteral("damaged.ssq")));
#endif
        const QByteArray content = R"({"format":"signalsquirrel","version":2,"floorPlan":"bm90IGFuIGltYWdl","points":[{"id":1,"x":1,"y":1,"samples":[]}]})";
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(content) == content.size());
        file.close();
        m_ifaces = {fakeInterface(4670, "wlfake0")};
        MainWindow *window = fakeWindow();
        bool told = false;
        QTimer closer;
        closer.setInterval(20);
        connect(&closer, &QTimer::timeout, this, [&] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                for (const auto *label : dialog->findChildren<QLabel *>()) {
                    told = told || label->text().contains(QFileInfo(file.fileName()).fileName().toHtmlEscaped());
                }
                dialog->close();
            }
        });
        closer.start();
        QVERIFY(window->openFile(file.fileName()));
        QVERIFY(told);
        QCOMPARE(window->findChild<Survey *>()->points().size(), 1);
        // Save asks for a name (the dialog is closed again) and leaves the file alone.
        window->actionCollection()->action(KStandardAction::name(KStandardAction::Save))->trigger();
        closer.stop();
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), content);
        discard(window);
    }

    void cancelledOpenDoesNotAskAboutChanges()
    {
        // The file comes first: Cancel there must not have saved or discarded anything.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4680, "wlfake0")};
        MainWindow *window = fakeWindow();
        const QString path = writeSurvey(tmp, "a.ssq", 1);
        QVERIFY(window->openFile(path));
        auto *survey = window->findChild<Survey *>();
        QVERIFY(survey->addPoint({10, 10}, someResults(), {}) > 0);
        QStringList dialogs;
        QTimer closer;
        closer.setInterval(20);
        connect(&closer, &QTimer::timeout, this, [&dialogs] {
            if (auto *dialog = QApplication::activeModalWidget()) {
                dialogs << QString::fromLatin1(dialog->metaObject()->className());
                dialog->close();
            }
        });
        closer.start();
        window->actionCollection()->action(KStandardAction::name(KStandardAction::Open))->trigger();
        closer.stop();
        QCOMPARE(dialogs, QStringList{QStringLiteral("QFileDialog")});
        QVERIFY(survey->isModified());
        QCOMPARE(survey->points().size(), 2);
        discard(window);
    }

    void heatmapExportReplacesTheFileAsAWhole()
    {
        // Written next to the old file and then renamed: a full disk leaves the old one.
        QTemporaryDir tmp;
        m_ifaces = {fakeInterface(4690, "wlfake0")};
        MainWindow *window = fakeWindow();
        QVERIFY(window->openFile(writeSurvey(tmp, "a.ssq", 2)));
        const QString path = tmp.filePath(QStringLiteral("heatmap.png"));
        QTimer picker;
        picker.setInterval(20);
        connect(&picker, &QTimer::timeout, this, [&path] {
            if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
                dialog->setOption(QFileDialog::DontConfirmOverwrite);
                // Typed, not selectFile(): that depends on the folder being read already.
                dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"))->setText(path);
                QMetaObject::invokeMethod(dialog, "accept");
            }
        });
        picker.start();
        QAction *action = window->actionCollection()->action(QStringLiteral("export_heatmap"));
        QVERIFY(action);
        action->trigger();
        QCOMPARE(QImage(path).size(), QSize(400, 300));
#ifndef Q_OS_WIN
        // A second name for the old file still has the old content afterwards.
        QFile old(path);
        QVERIFY(old.open(QIODevice::WriteOnly) && old.write("old") == 3);
        old.close();
        const QString second = tmp.filePath(QStringLiteral("second"));
        QCOMPARE(::link(QFile::encodeName(path).constData(), QFile::encodeName(second).constData()), 0);
        action->trigger();
        QCOMPARE(QImage(path).size(), QSize(400, 300));
        QFile kept(second);
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("old"));
#endif
        picker.stop();
        discard(window);
    }

    void deviceScanOnOpeningCanBeSwitchedOff()
    {
        // The scan contacts every address in the network. With the choice off,
        // opening the page does nothing and the choice is remembered.
        qunsetenv("SSQ_DEVICE_SCAN");
        const auto restore = qScopeGuard([] {
            qputenv("SSQ_DEVICE_SCAN", "manual");
            KConfigGroup group = KSharedConfig::openConfig()->group(QStringLiteral("Devices"));
            group.deleteEntry("ScanWhenOpened");
            writeConfigNow(group);
        });
        // This interface does not exist, so a scan that does start only gives an error.
        DevicesView view;
        view.setInterface(QStringLiteral("wlnone0"));
        auto *automatic = view.findChild<QCheckBox *>(QStringLiteral("scanDevicesWhenOpened"));
        QVERIFY(automatic && automatic->isChecked());
        const auto status = [](const DevicesView &page) {
            QStringList texts;
            for (const auto *label : page.findChildren<QLabel *>()) {
                texts << label->text();
            }
            return texts;
        };
        automatic->setChecked(false);
        DevicesView again;
        again.setInterface(QStringLiteral("wlnone0"));
        QVERIFY(!again.findChild<QCheckBox *>(QStringLiteral("scanDevicesWhenOpened"))->isChecked());
        const QStringList before = status(again);
        again.scanIfNeverScanned();
        QCOMPARE(status(again), before);
        automatic->setChecked(true);
        view.scanIfNeverScanned();
        QVERIFY(status(view) != before); // it tried
    }

    void networkModelSurvivesDuplicates()
    {
        // The kernel can list a BSSID twice after a channel change. The next
        // result without the duplicate gives the right rows again.
        const auto bss = [](const char *bssid, double signal) {
            BssInfo b;
            b.bssid = QString::fromLatin1(bssid);
            b.signalDbm = signal;
            return b;
        };
        NetworkModel model;
        model.setResults({bss("02:00:00:00:00:01", -50), bss("02:00:00:00:00:01", -55), bss("02:00:00:00:00:02", -60)});
        QCOMPARE(model.rowCount(), 3);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        model.setResults({bss("02:00:00:00:00:01", -51), bss("02:00:00:00:00:02", -61)});
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(resets.count(), 1);
        QSet<QString> unique;
        for (const auto &b : model.results()) {
            unique.insert(b.bssid);
        }
        QCOMPARE(unique.size(), 2);
        // From here on updates keep the rows again.
        model.setResults({bss("02:00:00:00:00:02", -62), bss("02:00:00:00:00:01", -52)});
        QCOMPARE(resets.count(), 1);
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
