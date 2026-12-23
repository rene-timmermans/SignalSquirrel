// SPDX-License-Identifier: GPL-3.0-or-later
#include "mainwindow.h"

#include "aboutdialog.h"
#include "analysisview.h"
#include "channelgraph.h"
#include "channelplan.h"
#include "channelrating.h"
#include "devicesview.h"
#include "diagnostics.h"
#include "filenames.h"
#include "floorplanview.h"
#include "flowlayout.h"
#include "handbookwindow.h"
#include "heatmap.h"
#include "heatmappanel.h"
#include "language.h"
#include "networkmodel.h"
#include "nl80211.h"
#include "pdfpagedialog.h"
#include "pdfplan.h"
#include "roamingmonitor.h"
#include "scanner.h"
#include "signalchart.h"
#include "spectrumview.h"
#include "speedtestview.h"
#include "survey.h"
#include "timegraph.h"

#include <KActionCollection>
#include <KBusyIndicatorWidget>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KMessageWidget>
#include <KSelectAction>
#include <KSharedConfig>
#include <KSqueezedTextLabel>
#include <KStandardAction>
#include <KStandardShortcut>
#include <KToggleAction>
#ifndef Q_OS_WIN
#include <NetworkManagerQt/Manager>
#endif

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QHelpEvent>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextDocument>
#include <QTextStream>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace
{
constexpr int AutoScanIntervalMs = 15000;
// While the time graph or the spectrum is shown: a point every few seconds, with room for the scan itself.
constexpr int LiveScanIntervalMs = 5000;
const auto SurveyFilter = []() {
    return i18n("SignalSquirrel Survey (*.ssq)");
};

QString timeString(qint64 ms)
{
    return QDateTime::fromMSecsSinceEpoch(ms).toString(u"HH:mm:ss.zzz"_s);
}

QString dbmString(double v)
{
    return std::isnan(v) ? u"–"_s : i18nc("@item signal", "%1 dBm", boundedRound(v));
}

QIcon severityIcon(Finding::Severity s)
{
    switch (s) {
    case Finding::Ok:
        return QIcon::fromTheme(u"data-success"_s);
    case Finding::Info:
        return QIcon::fromTheme(u"data-information"_s);
    case Finding::Warning:
        return QIcon::fromTheme(u"data-warning"_s);
    case Finding::Error:
        return QIcon::fromTheme(u"data-error"_s);
    }
    return {};
}

// A dialog with a path or an error text in it. Those can hold tags, so the text
// is escaped and passed as rich text instead of leaving the choice to Qt.
void showError(QWidget *parent, const QString &text)
{
    KMessageBox::error(parent, Qt::convertFromPlainText(text, Qt::WhiteSpaceNormal));
}

// KSqueezedTextLabel puts the whole text in its tooltip when it does not fit,
// and a tooltip renders tags. The text holds the SSID: show it as it is.
class PlainSqueezedLabel : public KSqueezedTextLabel
{
public:
    using KSqueezedTextLabel::KSqueezedTextLabel;

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            QToolTip::showText(help->globalPos(), isSqueezed() ? Qt::convertFromPlainText(fullText()) : QString(), this);
            return true;
        }
        return KSqueezedTextLabel::event(event);
    }
};

// Appends the extension, asking before it replaces an existing file.
QString withSuffix(QWidget *parent, const QString &path, const QString &suffix)
{
    return FileNames::withSuffix(path, suffix, [parent](const QString &existing) {
        return KMessageBox::warningContinueCancel(
                   parent,
                   Qt::convertFromPlainText(i18n("%1 already exists. Do you want to replace it?", existing), Qt::WhiteSpaceNormal),
                   i18nc("@title:window", "Replace File"),
                   KStandardGuiItem::overwrite())
            == KMessageBox::Continue;
    });
}
// Local time with its UTC offset written out ("+01:00"), so a CSV is
// unambiguous in another time zone and around a DST change.
QDateTime withOffset(const QDateTime &time)
{
    return time.toOffsetFromUtc(time.offsetFromUtc());
}

// Sorts by the numeric value in Qt::UserRole when a column has one, so that
// channel 36 follows channel 6 and -45 dBm follows -100 dBm.
class SortableItem : public QTreeWidgetItem
{
public:
    using QTreeWidgetItem::QTreeWidgetItem;

    bool operator<(const QTreeWidgetItem &other) const override
    {
        const int column = treeWidget() ? treeWidget()->sortColumn() : 0;
        const QVariant a = data(column, Qt::UserRole);
        const QVariant b = other.data(column, Qt::UserRole);
        if (a.isValid() && b.isValid()) {
            return a.toDouble() < b.toDouble();
        }
        return text(column).compare(other.text(column), Qt::CaseInsensitive) < 0;
    }
};
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : MainWindow(Backend{}, parent)
{
}

MainWindow::MainWindow(const Backend &backend, QWidget *parent)
    : KXmlGuiWindow(parent)
    , m_survey(new Survey(this))
    , m_monitor(new Nl80211Monitor(this))
    , m_scanner(backend.createScanner ? backend.createScanner(m_monitor, this) : new Scanner(m_monitor, this))
    , m_roaming(new RoamingMonitor(this))
    , m_networkModel(new NetworkModel(this))
    , m_networkProxy(new QSortFilterProxyModel(this))
    , m_listInterfaces(backend.interfaces ? backend.interfaces : [](QString *error) {
        return Nl80211::interfaces(error);
    })
    , m_channelSurveys(backend.channelSurveys ? backend.channelSurveys : [](int ifindex) {
        return Nl80211::channelSurveys(ifindex);
    })
    , m_restart(backend.restart ? backend.restart : [](const QStringList &arguments) {
        QProcess process;
        process.setProgram(QCoreApplication::applicationFilePath());
        process.setArguments(arguments);
        process.setProcessEnvironment(Language::originalEnvironment());
        return process.startDetached();
    })
{
    QString error;
    if (!m_monitor->start(&error)) {
        qWarning() << "Wi-Fi event monitor:" << error;
    }

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_message = new KMessageWidget(central);
    m_message->setWordWrap(true);
    m_message->setCloseButtonVisible(true);
    m_message->setPosition(KMessageWidget::Header);
    m_message->hide();
    layout->addWidget(m_message);

    m_tabs = new QTabWidget(central);
    m_tabs->setDocumentMode(true);
    // Networks first: it is useful straight away, without a floor plan.
    m_tabs->addTab(createNetworksPage(), QIcon::fromTheme(u"network-wireless"_s), i18nc("@title:tab", "Networks"));
    m_analysisView = new AnalysisView;
    connect(m_analysisView, &AnalysisView::explanationRequested, this, [this] {
        showHandbook()->showTopic(u"ch-analysis"_s);
    });
    m_tabs->addTab(m_analysisView, QIcon::fromTheme(u"view-statistics"_s), i18nc("@title:tab", "Analysis"));
    m_devicesView = new DevicesView;
    m_tabs->addTab(m_devicesView, QIcon::fromTheme(u"network-workgroup"_s), i18nc("@title:tab", "Devices"));
    m_surveyPage = createSurveyPage();
    m_tabs->addTab(m_surveyPage, QIcon::fromTheme(u"map-flat"_s), i18nc("@title:tab", "Site Survey"));
    m_tabs->addTab(createChannelsPage(), QIcon::fromTheme(u"office-chart-area"_s), i18nc("@title:tab", "Channels"));
    m_spectrumView = new SpectrumView(backend.analyzers);
    connect(m_spectrumView, &SpectrumView::explanationRequested, this, [this] {
        showHandbook()->showTopic(u"ch-spectrum"_s);
    });
    m_tabs->addTab(m_spectrumView,
                   QIcon::fromTheme(u"view-object-histogram-linear"_s, QIcon::fromTheme(u"office-chart-bar"_s)),
                   i18nc("@title:tab", "Spectrum"));
    m_timePage = createTimeGraphPage();
    m_tabs->addTab(m_timePage, QIcon::fromTheme(u"office-chart-line"_s), i18nc("@title:tab", "Time Graph"));
    m_speedTestView = new SpeedTestView;
    m_speedTestView->setContextProvider([this] {
        SpeedTestResult context;
        const auto iface = m_scanner->interface();
        context.interfaceName = iface.name;
        const StationInfo station = iface.ifindex > 0 ? Nl80211::station(iface.ifindex) : StationInfo{};
        if (station.valid) {
            context.bssid = station.bssid;
            context.signalDbm = station.signalDbm;
            context.ssid = m_roaming->currentSsid();
            for (const auto &b : std::as_const(m_lastScan)) {
                if (b.bssid == station.bssid) {
                    context.channel = b.channel;
                    if (context.ssid.isEmpty()) {
                        context.ssid = b.ssid;
                    }
                }
            }
        }
        return context;
    });
    // No scans while the speed test runs; the live scan resumes afterwards.
    connect(m_speedTestView->speedTest(), &SpeedTest::phaseChanged, this, [this] {
        if (m_liveScanTimer) {
            updateLiveScan();
        }
    });
    m_tabs->addTab(m_speedTestView, QIcon::fromTheme(u"speedometer"_s, QIcon::fromTheme(u"network-transmit-receive"_s)), i18nc("@title:tab", "Speed Test"));
    m_tabs->addTab(createRoamingPage(), QIcon::fromTheme(u"network-wireless-hotspot"_s), i18nc("@title:tab", "Roaming"));
    m_tabs->addTab(createDiagnosticsPage(), QIcon::fromTheme(u"tools-report-bug"_s), i18nc("@title:tab", "Diagnostics"));
    layout->addWidget(m_tabs);
    setCentralWidget(central);

    createDocks();

    // Status bar
    m_busy = new KBusyIndicatorWidget(this);
    m_busy->setVisible(false);
    m_statusScan = new QLabel(this);
    // A long SSID must not hold the window wide: the text is cut off with an
    // ellipsis, and the tooltip shows all of it.
    m_statusLink = new PlainSqueezedLabel(this);
    m_statusLink->setTextElideMode(Qt::ElideRight);
    m_statusLink->setTextFormat(Qt::PlainText); // holds the SSID, which may contain tags
    statusBar()->addWidget(m_statusLink, 1);
    statusBar()->addPermanentWidget(m_busy);
    statusBar()->addPermanentWidget(m_statusScan);

    setupActions();

    // Wiring
    connect(m_scanner, &Scanner::scanStarted, this, [this] {
        m_busy->setVisible(true);
        m_statusScan->setText(i18nc("@info:status", "Scanning…"));
        m_scanAction->setEnabled(false);
    });
    connect(m_scanner, &Scanner::scanFinished, this, &MainWindow::onScanFinished);
    connect(m_scanner, &Scanner::scanFailed, this, &MainWindow::onScanFailed);
    connect(m_scanner, &Scanner::scanCancelled, this, [this] {
        m_busy->setVisible(false);
        m_scanAction->setEnabled(true);
        m_statusScan->clear();
    });
    // Adapters come and go (USB, rfkill, a driver reload): list them again.
    m_interfaceRefresh.setSingleShot(true);
    m_interfaceRefresh.setInterval(1000); // NetworkManager reports a device before nl80211 is ready
    connect(&m_interfaceRefresh, &QTimer::timeout, this, &MainWindow::populateInterfaces);
#ifdef Q_OS_WIN
    connect(m_monitor, &Nl80211Monitor::interfacesChanged, &m_interfaceRefresh, qOverload<>(&QTimer::start));
#else
    connect(NetworkManager::notifier(), &NetworkManager::Notifier::deviceAdded, &m_interfaceRefresh, qOverload<>(&QTimer::start));
    connect(NetworkManager::notifier(), &NetworkManager::Notifier::deviceRemoved, &m_interfaceRefresh, qOverload<>(&QTimer::start));
#endif
    connect(m_monitor, &Nl80211Monitor::mlmeEvent, m_roaming, &RoamingMonitor::handleMlmeEvent);
    connect(m_monitor, &Nl80211Monitor::eventsLost, this, [this] {
        showMessage(i18n("Wi-Fi events came in faster than they could be read and some were lost. The roaming log may be incomplete."),
                    KMessageWidget::Warning);
    });
    connect(m_roaming, &RoamingMonitor::stationUpdated, this, &MainWindow::updateLinkStatus);
    connect(m_roaming, &RoamingMonitor::roamRecorded, this, &MainWindow::appendRoam);
    connect(m_roaming, &RoamingMonitor::roamUpdated, this, &MainWindow::updateRoam);
    connect(m_roaming, &RoamingMonitor::eventAdded, this, &MainWindow::appendEvent);
    connect(m_roaming, &RoamingMonitor::stickyClientDetected, this, &MainWindow::refreshDiagnostics);
    m_eventScroll.setSingleShot(true);
    m_eventScroll.setInterval(100);
    connect(&m_eventScroll, &QTimer::timeout, m_eventList, &QTreeWidget::scrollToBottom);
    connect(m_roaming, &RoamingMonitor::cleared, this, [this] {
        m_roamList->clear();
        m_eventList->clear();
        refreshDiagnostics();
    });

    connect(m_survey, &Survey::floorPlanChanged, this, [this] {
        m_view->setFloorPlan(m_survey->floorPlan());
        m_surveyStack->setCurrentIndex(m_survey->floorPlan().isNull() ? 0 : 1);
        refreshHeatmap();
    });
    connect(m_survey, &Survey::changed, this, [this] {
        m_heatmapPanel->refreshNetworks();
        refreshPointList();
        refreshHeatmap();
        refreshDiagnostics();
    });
    connect(m_survey, &Survey::modifiedChanged, this, &MainWindow::updateCaption);

    connect(m_view, &FloorPlanView::measureRequested, this, &MainWindow::startMeasurement);
    connect(m_view, &FloorPlanView::pointActivated, this, &MainWindow::selectPoint);
    connect(m_view, &FloorPlanView::deletePointRequested, this, &MainWindow::deletePoint);
    connect(m_heatmapPanel, &HeatmapPanel::settingsChanged, this, [this] {
        refreshHeatmap();
        refreshPointList();
        refreshDiagnostics();
    });
    connect(m_heatmapPanel, &HeatmapPanel::opacityChanged, m_view, &FloorPlanView::setHeatmapOpacity);

    m_autoScanTimer = new QTimer(this);
    m_autoScanTimer->setObjectName(u"autoScanTimer"_s);
    m_autoScanTimer->setInterval(AutoScanIntervalMs);
    connect(m_autoScanTimer, &QTimer::timeout, this, [this] {
        // A scan takes the adapter off its channel and would distort a
        // running speed test.
        if (!m_scanner->isScanning() && !speedTestRunning()) {
            m_scanner->requestScan();
        }
    });

    setupGUI(Default);
    setupHelpMenu();
    // setupGUI() restores the docks; hide them unless the survey page is shown.
    updateSurveyDocks();
    updateCaption();
    // A new installation starts with the example survey; someone who used an
    // earlier version (an interface is remembered) does not get it after an
    // update. Read before populateInterfaces(), which remembers the interface.
    KConfigGroup general = KSharedConfig::openConfig()->group(u"General"_s);
    const bool firstStart = backend.exampleOnFirstStart && !general.readEntry("ExampleShown", false) && !general.hasKey("Interface");
    populateInterfaces();
    if (firstStart) {
        general.writeEntry("ExampleShown", true);
        // Not openExample(): nothing to ask yet, and no virtual queryClose() in a constructor.
        loadExample();
    }

#ifdef Q_OS_WIN
    // Without the WLAN service there are no adapters either, and that message says enough.
    if (!m_monitor->isRunning() && !m_interfaces.isEmpty()) {
        showMessage(i18n("Cannot follow Wi-Fi events (%1). Roaming detection falls back to polling.", error), KMessageWidget::Warning);
    }
#else
    if (!m_monitor->isRunning()) {
        showMessage(i18n("Cannot listen to nl80211 events (%1). Roaming detection falls back to polling.", error), KMessageWidget::Warning);
    }
#endif
}

MainWindow::~MainWindow()
{
    // The handbook is a top-level window of its own, not a child.
    delete m_handbook;
}

// ---------------------------------------------------------------------------
// UI construction

void MainWindow::setupActions()
{
    KActionCollection *ac = actionCollection();

    KStandardAction::openNew(this, &MainWindow::newSurvey, ac);
    KStandardAction::open(this, &MainWindow::openSurvey, ac);
    KStandardAction::save(this, &MainWindow::saveSurvey, ac);
    KStandardAction::saveAs(this, &MainWindow::saveSurveyAs, ac);
    KStandardAction::quit(this, &QWidget::close, ac);

    KStandardAction::zoomIn(m_view, &FloorPlanView::zoomIn, ac);
    KStandardAction::zoomOut(m_view, &FloorPlanView::zoomOut, ac);
    KStandardAction::fitToPage(m_view, &FloorPlanView::zoomToFit, ac);
    KStandardAction::actualSize(m_view, &FloorPlanView::zoomActualSize, ac);

    auto *loadPlan = ac->addAction(u"load_floorplan"_s, this, &MainWindow::loadFloorPlan);
    loadPlan->setText(i18nc("@action", "Load &Floor Plan…"));
    loadPlan->setIcon(QIcon::fromTheme(u"insert-image"_s));
    ac->setDefaultShortcut(loadPlan, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I));

    m_measureAction = new KToggleAction(QIcon::fromTheme(u"crosshairs"_s), i18nc("@action", "&Measure Mode"), this);
    m_measureAction->setToolTip(i18n("Click on the floor plan to take a measurement at that spot"));
    ac->addAction(u"measure_mode"_s, m_measureAction);
    ac->setDefaultShortcut(m_measureAction, QKeySequence(Qt::Key_M));
    connect(m_measureAction, &KToggleAction::toggled, m_view, &FloorPlanView::setMeasureMode);
    connect(m_measureAction, &KToggleAction::toggled, this, [this](bool on) {
        if (on) {
            showSurveyPage();
        }
    });

    // Pages without a mouse, with the shortcuts of tabs elsewhere in KDE.
    auto *nextPage = ac->addAction(u"next_page"_s, this, [this] {
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
    });
    nextPage->setText(i18nc("@action", "&Next Page"));
    nextPage->setIcon(QIcon::fromTheme(u"go-next-view-page"_s));
    ac->setDefaultShortcuts(nextPage, KStandardShortcut::tabNext());
    auto *previousPage = ac->addAction(u"previous_page"_s, this, [this] {
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) % m_tabs->count());
    });
    previousPage->setText(i18nc("@action", "&Previous Page"));
    previousPage->setIcon(QIcon::fromTheme(u"go-previous-view-page"_s));
    ac->setDefaultShortcuts(previousPage, KStandardShortcut::tabPrev());

    m_scanAction = ac->addAction(u"scan_now"_s, m_scanner, &Scanner::requestScan);
    m_scanAction->setText(i18nc("@action", "&Scan Now"));
    m_scanAction->setIcon(QIcon::fromTheme(u"view-refresh"_s));
    ac->setDefaultShortcut(m_scanAction, QKeySequence(Qt::Key_F5));

    m_autoScanAction = new KToggleAction(QIcon::fromTheme(u"chronometer"_s), i18nc("@action", "Scan &Continuously"), this);
    m_autoScanAction->setToolTip(i18n("Scan every %1 seconds", AutoScanIntervalMs / 1000));
    ac->addAction(u"auto_scan"_s, m_autoScanAction);
    connect(m_autoScanAction, &KToggleAction::toggled, this, [this](bool on) {
        if (on) {
            m_autoScanTimer->start();
            if (!m_scanner->isScanning() && !speedTestRunning()) {
                m_scanner->requestScan();
            }
        } else {
            m_autoScanTimer->stop();
        }
    });

    m_deletePointAction = ac->addAction(u"delete_point"_s, this, [this] {
        deletePoint(m_selectedPoint);
    });
    m_deletePointAction->setText(i18nc("@action", "&Delete Measurement Point"));
    m_deletePointAction->setIcon(QIcon::fromTheme(u"edit-delete"_s));
    m_deletePointAction->setEnabled(false);
    ac->setDefaultShortcut(m_deletePointAction, QKeySequence::Delete);

    m_interfaceAction = new KSelectAction(QIcon::fromTheme(u"network-wireless"_s), i18nc("@action", "&Interface"), this);
    m_interfaceAction->setToolBarMode(KSelectAction::ComboBoxMode);
    m_interfaceAction->setToolTip(i18n("Wireless interface used for scanning and roaming diagnostics"));
    ac->addAction(u"interface"_s, m_interfaceAction);
    connect(m_interfaceAction, &KSelectAction::indexTriggered, this, [this](int index) {
        if (index >= 0 && index < m_interfaces.size()) {
            selectInterface(m_interfaces.at(index));
        }
    });

    auto *exportHeatmap = ac->addAction(u"export_heatmap"_s, this, &MainWindow::exportHeatmap);
    exportHeatmap->setText(i18nc("@action", "Export &Heatmap as Image…"));
    exportHeatmap->setIcon(QIcon::fromTheme(u"image-x-generic"_s));

    auto *exportPoints = ac->addAction(u"export_points"_s, this, &MainWindow::exportPointsCsv);
    exportPoints->setText(i18nc("@action", "Export &Measurements as CSV…"));
    exportPoints->setIcon(QIcon::fromTheme(u"text-csv"_s));

    auto *exportRoaming = ac->addAction(u"export_roaming"_s, this, &MainWindow::exportRoamingCsv);
    exportRoaming->setText(i18nc("@action", "Export &Roaming Log as CSV…"));
    exportRoaming->setIcon(QIcon::fromTheme(u"text-csv"_s));

    auto *exportSpeedTests = ac->addAction(u"export_speedtests"_s, this, &MainWindow::exportSpeedTestsCsv);
    exportSpeedTests->setText(i18nc("@action", "Export &Speed Test History as CSV…"));
    exportSpeedTests->setIcon(QIcon::fromTheme(u"text-csv"_s));
    connect(m_speedTestView, &SpeedTestView::exportRequested, exportSpeedTests, &QAction::trigger);

    auto *clearRoaming = ac->addAction(u"clear_roaming"_s, m_roaming, &RoamingMonitor::clear);
    clearRoaming->setText(i18nc("@action", "&Clear Roaming Log"));
    clearRoaming->setIcon(QIcon::fromTheme(u"edit-clear-history"_s));

    auto *chartWindow = new KSelectAction(QIcon::fromTheme(u"view-time-schedule"_s), i18nc("@action", "Chart &Time Span"), this);
    const QList<int> spans{60, 300, 900, 3600};
    for (int s : spans) {
        chartWindow->addAction(s < 3600 ? i18np("%1 minute", "%1 minutes", s / 60) : i18np("%1 hour", "%1 hours", s / 3600));
    }
    chartWindow->setCurrentItem(1);
    ac->addAction(u"chart_window"_s, chartWindow);
    connect(chartWindow, &KSelectAction::indexTriggered, this, [this, spans](int index) {
        m_chart->setWindowSeconds(spans.value(index, 300));
    });

    // Panels: closed docks can always be brought back from the View menu.
    QAction *heatmapPanel = m_heatmapDock->toggleViewAction();
    heatmapPanel->setText(i18nc("@action:inmenu", "Show &Heatmap Panel"));
    heatmapPanel->setIcon(QIcon::fromTheme(u"view-sidetree"_s));
    ac->addAction(u"show_heatmap_panel"_s, heatmapPanel);
    QAction *pointsPanel = m_pointsDock->toggleViewAction();
    pointsPanel->setText(i18nc("@action:inmenu", "Show &Measurement Points Panel"));
    pointsPanel->setIcon(QIcon::fromTheme(u"view-list-details"_s));
    ac->addAction(u"show_points_panel"_s, pointsPanel);

    // Language: replaces KDE's generic dialog, which lists languages this
    // application has no translation for.
    auto *language = new KSelectAction(QIcon::fromTheme(u"preferences-desktop-locale"_s), i18nc("@action", "&Language"), this);
    const auto choices = Language::choices();
    const QString current = Language::current();
    for (const auto &choice : choices) {
        QAction *item = language->addAction(choice.name);
        item->setData(choice.code);
        if (choice.code == current) {
            language->setCurrentAction(item);
        }
    }
    if (!language->currentAction()) {
        language->setCurrentItem(0);
    }
    ac->addAction(u"options_language"_s, language);
    connect(language, &KSelectAction::actionTriggered, this, [this](QAction *item) {
        changeLanguage(item->data().toString());
    });
}

void MainWindow::setupHelpMenu()
{
    KActionCollection *ac = actionCollection();
    // Not part of this application: no KDE bug tracker, no donations, no
    // What's This texts, and the language is chosen in Settings > Language.
    for (const auto name : {KStandardAction::ReportBug, KStandardAction::Donate, KStandardAction::WhatsThis, KStandardAction::SwitchApplicationLanguage}) {
        if (QAction *action = ac->action(KStandardAction::name(name))) {
            action->setVisible(false);
            action->setEnabled(false);
        }
    }
    // The handbook ships with the application instead of docs.kde.org.
    if (QAction *contents = ac->action(KStandardAction::name(KStandardAction::HelpContents))) {
        disconnect(contents, &QAction::triggered, nullptr, nullptr);
        contents->setText(i18nc("@action:inmenu", "SignalSquirrel &Handbook"));
        connect(contents, &QAction::triggered, this, &MainWindow::showHandbook);
    }
    // One plain About window in the style of the sister applications instead
    // of the KDE dialog with tabs.
    if (QAction *aboutApp = ac->action(KStandardAction::name(KStandardAction::AboutApp))) {
        disconnect(aboutApp, &QAction::triggered, nullptr, nullptr);
        connect(aboutApp, &QAction::triggered, this, [this] {
            auto *dialog = new AboutDialog(this);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        });
    }
}

HandbookWindow *MainWindow::showHandbook()
{
    if (!m_handbook) {
        m_handbook = new HandbookWindow;
    }
    m_handbook->show();
    m_handbook->raise();
    m_handbook->activateWindow();
    return m_handbook;
}

void MainWindow::changeLanguage(const QString &code)
{
    if (code == Language::current()) {
        return;
    }
    Language::setCurrent(code);
    const auto answer = KMessageBox::questionTwoActions(this,
                                                        i18n("SignalSquirrel restarts to show every part of the window in the new language. Restart now?"),
                                                        i18nc("@title:window", "Change Language"),
                                                        KGuiItem(i18nc("@action:button", "Restart Now"), u"view-refresh"_s),
                                                        KGuiItem(i18nc("@action:button", "Later"), u"chronometer"_s));
    if (answer != KMessageBox::PrimaryAction || !queryClose()) {
        return;
    }
    const QStringList arguments = m_currentPath.isEmpty() ? QStringList() : QStringList{m_currentPath};
    if (!m_restart(arguments)) {
        showMessage(i18n("Could not restart SignalSquirrel. The new language is used the next time it starts."), KMessageWidget::Warning);
        return;
    }
    // queryClose() saved or discarded the changes; do not ask a second time.
    m_survey->setModified(false);
    close();
}

QWidget *MainWindow::createSurveyPage()
{
    m_surveyStack = new QStackedWidget(this);

    // Placeholder shown until a floor plan is loaded.
    auto *placeholder = new QWidget(m_surveyStack);
    auto *pl = new QVBoxLayout(placeholder);
    pl->addStretch();
    auto *icon = new QLabel(placeholder);
    icon->setPixmap(QIcon::fromTheme(u"map-flat"_s).pixmap(128));
    icon->setAlignment(Qt::AlignCenter);
    icon->setEnabled(false);
    auto *title = new QLabel(i18nc("@info:placeholder", "No floor plan loaded"), placeholder);
    QFont tf = title->font();
    tf.setPointSizeF(tf.pointSizeF() * 1.4);
    title->setFont(tf);
    title->setAlignment(Qt::AlignCenter);
    title->setEnabled(false);
    auto *explanation =
        new QLabel(i18nc("@info:placeholder", "Load an image or PDF file of the floor plan, enable Measure Mode and click where you are standing."),
                   placeholder);
    explanation->setAlignment(Qt::AlignCenter);
    explanation->setWordWrap(true);
    explanation->setEnabled(false);
    auto *button = new QPushButton(QIcon::fromTheme(u"insert-image"_s), i18nc("@action:button", "Load Floor Plan…"), placeholder);
    connect(button, &QPushButton::clicked, this, &MainWindow::loadFloorPlan);
    auto *exampleButton = new QPushButton(QIcon::fromTheme(u"document-open"_s), i18nc("@action:button", "Open Example"), placeholder);
    exampleButton->setObjectName(u"openExample"_s);
    exampleButton->setToolTip(i18nc("@info:tooltip", "A survey of a made-up office, to see how SignalSquirrel works"));
    connect(exampleButton, &QPushButton::clicked, this, [this] {
        openExample();
        showSurveyPage();
    });
    auto *buttonRow = new QHBoxLayout;
    buttonRow->addStretch();
    buttonRow->addWidget(button);
    buttonRow->addWidget(exampleButton);
    buttonRow->addStretch();
    pl->addWidget(icon);
    pl->addWidget(title);
    pl->addWidget(explanation);
    pl->addSpacing(12);
    pl->addLayout(buttonRow);
    pl->addStretch();

    m_view = new FloorPlanView(m_surveyStack);
    m_surveyStack->addWidget(placeholder);
    m_surveyStack->addWidget(m_view);
    return m_surveyStack;
}

QWidget *MainWindow::createNetworksPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_networkFilter = new QLineEdit(page);
    m_networkFilter->setPlaceholderText(i18nc("@info:placeholder", "Filter by SSID, BSSID, channel or security…"));
    m_networkFilter->setClearButtonEnabled(true);
    auto *filterRow = new QHBoxLayout;
    filterRow->setContentsMargins(6, 6, 6, 6);
    filterRow->addWidget(m_networkFilter);
    layout->addLayout(filterRow);

    m_networkProxy->setSourceModel(m_networkModel);
    m_networkProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_networkProxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    m_networkProxy->setFilterKeyColumn(-1);
    m_networkProxy->setSortRole(NetworkModel::SortRole);
    connect(m_networkFilter, &QLineEdit::textChanged, m_networkProxy, &QSortFilterProxyModel::setFilterFixedString);

    m_networkView = new QTreeView(page);
    m_networkView->setObjectName(u"networkView"_s);
    m_networkView->setModel(m_networkProxy);
    m_networkView->setRootIsDecorated(false);
    m_networkView->setUniformRowHeights(true);
    m_networkView->setSortingEnabled(true);
    m_networkView->setAlternatingRowColors(true);
    m_networkView->setFrameShape(QFrame::NoFrame);
    m_networkView->sortByColumn(NetworkModel::Signal, Qt::DescendingOrder);
    m_networkView->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_networkView->header()->setStretchLastSection(false);
    m_networkView->setToolTip(i18n("Double-click an access point to show its coverage on the heatmap"));
    connect(m_networkView, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) {
        const QString bssid = index.data(NetworkModel::BssidRole).toString();
        if (!m_survey->catalogue().contains(bssid)) {
            showMessage(i18n("%1 has not been seen at any measurement point yet.", bssid), KMessageWidget::Information);
            return;
        }
        m_heatmapPanel->selectBssid(bssid);
        showSurveyPage();
    });
    layout->addWidget(m_networkView);
    return page;
}

QWidget *MainWindow::createRoamingPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);

    m_linkSummary = new QLabel(page);
    m_linkSummary->setTextFormat(Qt::RichText);
    m_linkSummary->setWordWrap(true);
    m_linkSummary->setContentsMargins(8, 6, 8, 0);
    m_linkSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_linkSummary);

    auto *splitter = new QSplitter(Qt::Vertical, page);
    m_chart = new SignalChart(m_roaming, splitter);
    splitter->addWidget(m_chart);

    auto *bottom = new QTabWidget(splitter);
    bottom->setDocumentMode(true);

    m_roamList = new QTreeWidget(bottom);
    m_roamList->setRootIsDecorated(false);
    m_roamList->setAlternatingRowColors(true);
    m_roamList->setFrameShape(QFrame::NoFrame);
    m_roamList->setHeaderLabels({i18nc("@title:column", "Time"),
                                 i18nc("@title:column", "From"),
                                 i18nc("@title:column", "To"),
                                 i18nc("@title:column", "Method"),
                                 i18nc("@title:column", "Duration"),
                                 i18nc("@title:column", "Authorized"),
                                 i18nc("@title:column", "Signal Before"),
                                 i18nc("@title:column", "Signal After"),
                                 i18nc("@title:column", "Notes")});
    m_roamList->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    bottom->addTab(m_roamList, QIcon::fromTheme(u"network-wireless-hotspot"_s), i18nc("@title:tab", "Roams"));

    m_eventList = new QTreeWidget(bottom);
    m_eventList->setObjectName(u"mlmeEvents"_s);
    m_eventList->setRootIsDecorated(false);
    m_eventList->setAlternatingRowColors(true);
    m_eventList->setFrameShape(QFrame::NoFrame);
    m_eventList->setHeaderLabels(
        {i18nc("@title:column", "Time"), i18nc("@title:column", "Event"), i18nc("@title:column", "BSSID"), i18nc("@title:column", "Details")});
    m_eventList->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    bottom->addTab(m_eventList, QIcon::fromTheme(u"view-list-text"_s), i18nc("@title:tab", "MLME Events"));

    splitter->addWidget(bottom);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter);
    return page;
}

QWidget *MainWindow::createChannelsPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The controls continue on a next line in a narrow window.
    auto *row = new FlowLayout(nullptr, 12);
    row->setContentsMargins(6, 6, 6, 6);
    m_channelBand = new QComboBox(page);
    m_channelBand->addItem(u"2.4 GHz"_s, int(Band::Band24));
    m_channelBand->addItem(u"5 GHz"_s, int(Band::Band5));
    m_channelBand->addItem(u"6 GHz"_s, int(Band::Band6));
    m_channelWidth = new QComboBox(page);
    for (int w : {20, 40, 80, 160}) {
        m_channelWidth->addItem(i18nc("@item:inlistbox channel width", "%1 MHz", w), w);
    }
    m_channelWidth->setToolTip(i18n("Channel width you plan to use; the advice looks for free blocks of this width"));
    m_channelHighlight = new QComboBox(page);
    m_channelHighlight->setMinimumContentsLength(16);
    m_channelHighlight->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto *hidden = new QCheckBox(i18nc("@option:check", "Show hidden networks"), page);
    hidden->setChecked(true);

    auto addLabeled = [&](const QString &text, QWidget *w) {
        auto *label = new QLabel(text, page);
        label->setBuddy(w);
        row->addGroup({label, w});
    };
    addLabeled(i18nc("@label:listbox", "Band:"), m_channelBand);
    addLabeled(i18nc("@label:listbox", "Plan for width:"), m_channelWidth);
    addLabeled(i18nc("@label:listbox", "Highlight:"), m_channelHighlight);
    row->addWidget(hidden);
    layout->addLayout(row);

    m_channelAdvice = new QLabel(page);
    m_channelAdvice->setTextFormat(Qt::RichText);
    m_channelAdvice->setWordWrap(true);
    m_channelAdvice->setContentsMargins(8, 0, 8, 6);
    layout->addWidget(m_channelAdvice);

    // The spectrum and, beside it, every candidate channel with its rating.
    auto *split = new QSplitter(Qt::Horizontal, page);
    m_channelGraph = new ChannelGraph(split);
    m_channelRating = new ChannelRatingView(split);
    split->addWidget(m_channelGraph);
    split->addWidget(m_channelRating);
    // The table gets the width of its columns, the spectrum the rest. In a
    // narrow window the spectrum gives way first, then the table scrolls.
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 0);
    split->setChildrenCollapsible(false);
    layout->addWidget(split, 1);

    connect(m_channelBand, &QComboBox::activated, this, [this] {
        m_channelBandChosen = true;
        refreshChannels();
    });
    connect(m_channelWidth, &QComboBox::currentIndexChanged, this, &MainWindow::refreshChannels);
    connect(m_channelHighlight, &QComboBox::currentIndexChanged, this, [this] {
        m_channelGraph->setHighlightedSsid(m_channelHighlight->currentData().toString());
    });
    connect(hidden, &QCheckBox::toggled, m_channelGraph, &ChannelGraph::setShowHidden);
    return page;
}

void MainWindow::refreshChannels()
{
    // Start on the band of the current connection until the user picks one.
    if (!m_channelBandChosen) {
        for (const auto &b : std::as_const(m_lastScan)) {
            if (b.associated) {
                const int idx = m_channelBand->findData(int(b.band()));
                if (idx >= 0) {
                    m_channelBand->setCurrentIndex(idx);
                }
            }
        }
    }
    const auto band = Band(m_channelBand->currentData().toInt());

    // Network counts per band in the band selector.
    QHash<int, int> counts;
    for (const auto &b : std::as_const(m_lastScan)) {
        ++counts[int(b.band())];
    }
    for (int i = 0; i < m_channelBand->count(); ++i) {
        const auto bnd = Band(m_channelBand->itemData(i).toInt());
        const QString name = bnd == Band::Band24 ? u"2.4 GHz"_s : (bnd == Band::Band5 ? u"5 GHz"_s : u"6 GHz"_s);
        m_channelBand->setItemText(i, i18ncp("@item:inlistbox band (network count)", "%2 (%1 network)", "%2 (%1 networks)", counts.value(int(bnd)), name));
    }

    // 2.4 GHz planning is always 20 MHz.
    m_channelWidth->setEnabled(band != Band::Band24);
    const int width = band == Band::Band24 ? 20 : m_channelWidth->currentData().toInt();

    // Shapes and colours first, the highlight list reuses the colours.
    m_channelGraph->setBand(band);
    m_channelGraph->setNetworks(m_lastScan);
    {
        const QString current = m_channelHighlight->currentData().toString();
        const QSignalBlocker blocker(m_channelHighlight);
        m_channelHighlight->clear();
        m_channelHighlight->addItem(i18nc("@item:inlistbox no highlight", "All networks"), QString());
        QStringList ssids;
        for (const auto &b : std::as_const(m_lastScan)) {
            if (b.band() == band && !b.ssid.isEmpty() && !ssids.contains(b.ssid)) {
                ssids << b.ssid;
            }
        }
        ssids.sort(Qt::CaseInsensitive);
        for (const auto &ssid : std::as_const(ssids)) {
            QPixmap swatch(12, 12);
            swatch.fill(m_channelGraph->colorForSsid(ssid));
            m_channelHighlight->addItem(QIcon(swatch), ssid, ssid);
        }
        m_channelHighlight->setCurrentIndex(std::max(0, m_channelHighlight->findData(current)));
    }

    const auto ranked = ChannelPlan::rank(m_lastScan, band, width);
    m_channelGraph->setHighlightedSsid(m_channelHighlight->currentData().toString());
    m_channelGraph->setRecommendations(ranked);
    m_channelRating->setCandidates(ranked, band, width);

    if (ranked.isEmpty()) {
        m_channelAdvice->setText(i18n("No %1 MHz channels available in this band.", width));
        return;
    }
    QStringList parts;
    for (int i = 0; i < std::min<qsizetype>(3, ranked.size()); ++i) {
        const auto &c = ranked.at(i);
        QString item = i18nc("@info channel advice item: channel, interference, overlapping network count",
                             "<b>%1</b> (%2, %3)",
                             c.channel,
                             c.overlapping == 0 ? i18n("free") : i18n("%1 dBm", boundedRound(c.interferenceDbm)),
                             i18np("%1 network", "%1 networks", c.overlapping));
        if (c.dfs) {
            item += i18nc("@info suffix for radar channels", " DFS");
        }
        parts << item;
    }
    QString advice = i18nc("@info", "Least used %1 MHz channels: %2", width, parts.join(u", "_s));
    if (band == Band::Band24) {
        advice += u"<br/>"_s + i18n("Only 1, 6 and 11 are considered: other 2.4 GHz channels overlap with them.");
    } else if (std::any_of(ranked.cbegin(), ranked.cbegin() + std::min<qsizetype>(3, ranked.size()), [](const auto &c) {
                   return c.dfs;
               })) {
        advice += u"<br/>"_s + i18n("DFS channels need radar detection: the AP waits up to a minute before transmitting and must move on radar.");
    }
    m_channelAdvice->setText(advice);
}

QWidget *MainWindow::createTimeGraphPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // The choices continue on a next line in a narrow window; Pause and
    // Clear stay at the right.
    auto *row = new QHBoxLayout;
    row->setContentsMargins(6, 6, 6, 6);
    auto *choices = new FlowLayout(nullptr, 12);
    m_timeBand = new QComboBox(page);
    m_timeBand->setObjectName(u"timeBand"_s);
    m_timeBand->addItem(u"2.4 GHz"_s, int(Band::Band24));
    m_timeBand->addItem(u"5 GHz"_s, int(Band::Band5));
    m_timeBand->addItem(u"6 GHz"_s, int(Band::Band6));
    auto *span = new QComboBox(page);
    const QList<int> spans{60, 300, 900, 3600};
    for (int sec : spans) {
        span->addItem(sec < 3600 ? i18np("%1 minute", "%1 minutes", sec / 60) : i18np("%1 hour", "%1 hours", sec / 3600), sec);
    }
    span->setCurrentIndex(1);
    auto *hidden = new QCheckBox(i18nc("@option:check", "Show hidden networks"), page);
    hidden->setChecked(true);
    m_timePause = new QToolButton(page);
    m_timePause->setObjectName(u"timePause"_s);
    m_timePause->setCheckable(true);
    m_timePause->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_timePause->setIcon(QIcon::fromTheme(u"media-playback-pause"_s));
    m_timePause->setText(i18nc("@action:button", "Pause"));
    m_timePause->setToolTip(
        i18n("Stop scanning and freeze the graph. While this page is shown and not paused, SignalSquirrel scans every %1 seconds; each scan briefly takes the "
             "adapter off its channel.",
             LiveScanIntervalMs / 1000));
    auto *clear = new QToolButton(page);
    clear->setObjectName(u"timeClear"_s);
    clear->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    clear->setIcon(QIcon::fromTheme(u"edit-clear-history"_s));
    clear->setText(i18nc("@action:button", "Clear"));

    auto addLabeled = [&](const QString &text, QWidget *w) {
        auto *label = new QLabel(text, page);
        label->setBuddy(w);
        choices->addGroup({label, w});
    };
    addLabeled(i18nc("@label:listbox", "Band:"), m_timeBand);
    addLabeled(i18nc("@label:listbox", "Time span:"), span);
    choices->addWidget(hidden);
    row->addLayout(choices, 1);
    row->addWidget(m_timePause, 0, Qt::AlignTop);
    row->addWidget(clear, 0, Qt::AlignTop);
    layout->addLayout(row);

    m_timeGraph = new TimeGraph(&m_history, page);
    layout->addWidget(m_timeGraph, 1);

    m_liveScanTimer = new QTimer(this);
    m_liveScanTimer->setObjectName(u"liveScanTimer"_s);
    m_liveScanTimer->setInterval(LiveScanIntervalMs);
    connect(m_liveScanTimer, &QTimer::timeout, this, [this] {
        if (!m_scanner->isScanning() && !m_measurementPending && !speedTestRunning() && m_scanner->interface().ifindex > 0) {
            m_scanner->requestScan();
        }
    });

    connect(m_timeBand, &QComboBox::activated, this, [this] {
        m_timeBandChosen = true;
        refreshTimeGraph();
    });
    connect(span, &QComboBox::currentIndexChanged, this, [this, span] {
        m_timeGraph->setWindowSeconds(span->currentData().toInt());
        refreshTimeGraph();
    });
    connect(hidden, &QCheckBox::toggled, m_timeGraph, &TimeGraph::setShowHidden);
    connect(m_timePause, &QToolButton::toggled, this, [this](bool paused) {
        if (!paused && m_savedGraphShown) {
            // The saved hour and what is measured now are different moments,
            // often different places: never one graph.
            m_savedGraphShown = false;
            m_history.clear();
            refreshTimeGraph();
        }
        m_timeGraph->setPaused(paused);
        m_timePause->setIcon(QIcon::fromTheme(paused ? u"media-playback-start"_s : u"media-playback-pause"_s));
        m_timePause->setText(paused ? i18nc("@action:button", "Resume") : i18nc("@action:button", "Pause"));
        updateLiveScan();
        // Live again: the message about the saved hour no longer applies.
        if (!paused && m_message->actions().contains(m_resumeAction)) {
            m_message->animatedHide();
            m_message->clearActions();
        }
    });
    m_resumeAction = new QAction(QIcon::fromTheme(u"media-playback-start"_s), i18nc("@action:button", "Resume"), this);
    m_resumeAction->setObjectName(u"resumeTimeGraph"_s);
    connect(m_resumeAction, &QAction::triggered, this, [this] {
        // Live measuring only runs while the Time Graph is shown: go there.
        m_tabs->setCurrentWidget(m_timePage);
        m_timePause->setChecked(false);
    });
    connect(clear, &QToolButton::clicked, this, [this] {
        m_history.clear();
        if (!m_survey->timeGraph().isEmpty()) {
            m_survey->setTimeGraph({}, {});
            m_survey->setModified(true); // the file still has it
        }
        refreshTimeGraph();
    });
    return page;
}

void MainWindow::restartTimeGraph()
{
    m_history.clear();
    if (m_savedGraphShown) {
        m_savedGraphShown = false;
        m_timePause->setChecked(false); // paused by opening the survey, not by the user
    }
    refreshTimeGraph();
}

void MainWindow::refreshTimeGraph()
{
    const qint64 from = m_timeGraph->now() - SignalHistory::MaxAgeMs;
    if (!m_timeBandChosen) {
        for (const auto &b : std::as_const(m_lastScan)) {
            if (b.associated) {
                const int idx = m_timeBand->findData(int(b.band()));
                if (idx >= 0) {
                    m_timeBand->setCurrentIndex(idx);
                }
            }
        }
    }
    for (int i = 0; i < m_timeBand->count(); ++i) {
        const auto bnd = Band(m_timeBand->itemData(i).toInt());
        const QString name = bnd == Band::Band24 ? u"2.4 GHz"_s : (bnd == Band::Band5 ? u"5 GHz"_s : u"6 GHz"_s);
        m_timeBand->setItemText(i,
                                i18ncp("@item:inlistbox band (network count)", "%2 (%1 network)", "%2 (%1 networks)", m_history.countInBand(bnd, from), name));
    }
    m_timeGraph->setBand(Band(m_timeBand->currentData().toInt()));
}

bool MainWindow::speedTestRunning() const
{
    return m_speedTestView && m_speedTestView->speedTest()->isRunning();
}

void MainWindow::changeEvent(QEvent *event)
{
    KXmlGuiWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange && m_liveScanTimer) {
        updateLiveScan();
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    KXmlGuiWindow::showEvent(event);
    if (m_liveScanTimer) {
        updateLiveScan();
    }
}

void MainWindow::hideEvent(QHideEvent *event)
{
    KXmlGuiWindow::hideEvent(event);
    if (m_liveScanTimer) {
        updateLiveScan();
    }
}

// Scan on a short interval only while the time graph is looked at, and not
// during a speed test.
void MainWindow::updateLiveScan()
{
    const QWidget *page = m_tabs->currentWidget();
    const bool wanted = (page == m_timePage && !m_timePause->isChecked()) || (page == m_spectrumView && !m_spectrumView->isPaused());
    const bool live = wanted && isVisible() && !isMinimized() && !speedTestRunning();
    if (live && !m_liveScanTimer->isActive()) {
        m_liveScanTimer->start();
        if (!m_scanner->isScanning() && !m_measurementPending && m_scanner->interface().ifindex > 0) {
            m_scanner->requestScan();
        }
    } else if (!live) {
        m_liveScanTimer->stop();
    }
}

QWidget *MainWindow::createDiagnosticsPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(6, 6, 6, 6);
    auto *label = new QLabel(i18nc("@label:listbox", "Network:"), page);
    m_diagnosticsScope = new QComboBox(page);
    m_diagnosticsScope->setMinimumContentsLength(20);
    label->setBuddy(m_diagnosticsScope);
    row->addWidget(label);
    row->addWidget(m_diagnosticsScope);
    row->addStretch();
    layout->addLayout(row);
    connect(m_diagnosticsScope, &QComboBox::currentIndexChanged, this, &MainWindow::refreshDiagnostics);

    m_diagnostics = new QTreeWidget(page);
    m_diagnostics->setRootIsDecorated(false);
    m_diagnostics->setWordWrap(true);
    m_diagnostics->setFrameShape(QFrame::NoFrame);
    m_diagnostics->setAlternatingRowColors(true);
    m_diagnostics->setHeaderLabels({i18nc("@title:column", "Finding"), i18nc("@title:column", "Scope"), i18nc("@title:column", "Details")});
    m_diagnostics->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_diagnostics->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_diagnostics->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    layout->addWidget(m_diagnostics);
    return page;
}

void MainWindow::createDocks()
{
    auto *heatDock = new QDockWidget(i18nc("@title:window", "Heatmap"), this);
    m_heatmapDock = heatDock;
    heatDock->setObjectName(u"heatmapDock"_s);
    m_heatmapPanel = new HeatmapPanel(m_survey, heatDock);
    heatDock->setWidget(m_heatmapPanel);
    addDockWidget(Qt::RightDockWidgetArea, heatDock);

    auto *pointsDock = new QDockWidget(i18nc("@title:window", "Measurement Points"), this);
    m_pointsDock = pointsDock;
    pointsDock->setObjectName(u"pointsDock"_s);
    auto *splitter = new QSplitter(Qt::Vertical, pointsDock);
    m_pointList = new QTreeWidget(splitter);
    m_pointList->setRootIsDecorated(false);
    m_pointList->setHeaderLabels({i18nc("@title:column", "#"), i18nc("@title:column", "Time"), i18nc("@title:column", "Value")});
    m_pointList->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    connect(m_pointList, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (item) {
            selectPoint(item->data(0, Qt::UserRole).toInt());
        }
    });
    m_pointDetails = new QTreeWidget(splitter);
    m_pointDetails->setObjectName(u"pointDetails"_s);
    m_pointDetails->setRootIsDecorated(false);
    m_pointDetails->setAlternatingRowColors(true);
    m_pointDetails->setHeaderLabels(
        {i18nc("@title:column", "SSID"), i18nc("@title:column", "BSSID"), i18nc("@title:column", "Ch"), i18nc("@title:column", "Signal")});
    m_pointDetails->setSortingEnabled(true);
    m_pointDetails->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    splitter->addWidget(m_pointList);
    splitter->addWidget(m_pointDetails);
    pointsDock->setWidget(splitter);
    addDockWidget(Qt::RightDockWidgetArea, pointsDock);

    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::updateSurveyDocks);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::updateDeleteAction);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::updateAnalysis);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::updateLiveScan);
    connect(m_spectrumView, &SpectrumView::pausedChanged, this, &MainWindow::updateLiveScan);
    // The device scan sends a packet to every address of the subnet; only
    // when the user opens the page, and again on request.
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        if (m_tabs->currentWidget() == m_devicesView) {
            m_devicesView->scanIfNeverScanned();
        }
    });
}

// The survey docks are only useful next to the floor plan; give the other
// pages the full width and restore whatever the user had open on return.
//
// KMainWindow saves the dock layout as it is at that moment, including docks
// hidden here, so the docks hidden for another page are remembered separately.
// Without that, a panel closed this way would stay closed after a restart.
void MainWindow::updateSurveyDocks()
{
    KConfigGroup group = KSharedConfig::openConfig()->group(u"SurveyPanels"_s);
    if (!m_surveyDocksRestored) {
        m_surveyDocksRestored = true;
        // Up to 0.3.0 this was not remembered and a panel hidden for another
        // page was saved as closed; bring both back once.
        const bool known = group.hasKey("HiddenForOtherPage");
        const QStringList names = group.readEntry("HiddenForOtherPage", QStringList());
        for (auto *dock : {m_heatmapDock, m_pointsDock}) {
            if ((!known || names.contains(dock->objectName())) && dock->isHidden()) {
                m_hiddenDocks << dock;
            }
        }
    }

    if (m_tabs->currentWidget() == m_surveyPage) {
        for (auto *dock : std::as_const(m_hiddenDocks)) {
            dock->show();
        }
        m_hiddenDocks.clear();
    } else {
        for (auto *dock : {m_heatmapDock, m_pointsDock}) {
            // isHidden(), not isVisible(): this also runs before the window is shown.
            if (!dock->isHidden() && !dock->isFloating()) {
                m_hiddenDocks << dock;
                dock->hide();
            }
        }
    }

    QStringList names;
    for (const auto *dock : std::as_const(m_hiddenDocks)) {
        names << dock->objectName();
    }
    group.writeEntry("HiddenForOtherPage", names);
}

void MainWindow::showSurveyPage()
{
    m_tabs->setCurrentWidget(m_surveyPage);
}

// ---------------------------------------------------------------------------
// Interfaces

void MainWindow::populateInterfaces()
{
    const WifiInterface previous = m_scanner->interface();
    const bool hadInterfaces = !m_interfaces.isEmpty();
    QString error;
    m_interfaces = m_listInterfaces(&error);
    QStringList names;
    for (const auto &i : std::as_const(m_interfaces)) {
        const QString label = interfaceLabel(i.name);
        names << (i.ssid.isEmpty() ? label : i18nc("@item interface (connected ssid)", "%1 (%2)", label, i.ssid));
    }
    m_interfaceAction->setItems(names);

    if (m_interfaces.isEmpty()) {
        if (previous.ifindex > 0) {
            // The adapter went away: stop using its old index.
            m_scanner->setInterface({});
            m_roaming->setInterface({});
            m_devicesView->setInterface(QString());
            dropMeasurement();
        }
        showMessage(error.isEmpty() ? i18n("No wireless interface in station mode was found.") : i18n("Cannot list wireless interfaces: %1", error),
                    KMessageWidget::Error);
        m_scanAction->setEnabled(false);
        return;
    }
    if (!hadInterfaces) {
        m_message->animatedHide(); // the "no interface" message no longer applies
        m_scanAction->setEnabled(true);
    }

    // Keep the interface in use when it is still there, else the remembered one.
    const QString remembered = previous.name.isEmpty() ? KSharedConfig::openConfig()->group(u"General"_s).readEntry("Interface", QString()) : previous.name;
    int index = 0;
    for (int i = 0; i < m_interfaces.size(); ++i) {
        if (m_interfaces[i].name == remembered) {
            index = i;
            break;
        }
        if (remembered.isEmpty() && !m_interfaces[i].ssid.isEmpty()) {
            index = i;
        }
    }
    m_interfaceAction->setCurrentItem(index);
    const WifiInterface &chosen = m_interfaces.at(index);
    if (chosen.name != previous.name || chosen.ifindex != previous.ifindex) {
        selectInterface(chosen); // new, replugged (new index) or a different adapter
    }
}

// A measurement waiting for a scan of an interface that is no longer used.
void MainWindow::dropMeasurement()
{
    if (m_measurementPending) {
        m_measurementPending = false;
        m_measurementNeedsNewScan = false;
        refreshPointList();
        statusBar()->clearMessage();
    }
}

void MainWindow::selectInterface(const WifiInterface &iface)
{
    dropMeasurement();
    m_scanner->setInterface(iface);
    m_roaming->setInterface(iface);
    m_devicesView->setInterface(iface.name);
    if (m_tabs->currentWidget() == m_devicesView) {
        m_devicesView->scanIfNeverScanned();
    }
    KSharedConfig::openConfig()->group(u"General"_s).writeEntry("Interface", iface.name);

    QString error;
    m_lastScan = m_scanner->cachedResults(&error);
    m_networkModel->setResults(m_lastScan);
    refreshChannels();
    m_spectrumView->clear(); // another adapter counts differently
    m_spectrumView->addScan(iface.ifindex > 0 ? m_channelSurveys(iface.ifindex) : QList<ChannelSurvey>{}, m_lastScan, SignalHistory::monotonicNowMs());
    if (!m_savedGraphShown) {
        // Lines of another adapter would mix two places or two antennas.
        m_history.clear();
        m_history.addScan(m_lastScan, SignalHistory::monotonicNowMs());
    }
    refreshTimeGraph();
    m_roaming->setLatestScan(m_lastScan);
    refreshDiagnostics();
    // The kernel cache usually only holds the associated BSS; get a full picture.
    m_scanner->requestScan();
}

// ---------------------------------------------------------------------------
// Files

void MainWindow::openExample()
{
    if (queryClose()) {
        loadExample();
    }
}

void MainWindow::loadExample()
{
    QFile file(u":/example/office.ssq"_s);
    QString error;
    if (!file.open(QIODevice::ReadOnly) || !m_survey->loadFromData(file.readAll(), &error)) {
        showMessage(i18n("Could not open the example survey: %1", error.isEmpty() ? file.errorString() : error), KMessageWidget::Error);
        return;
    }
    m_currentPath.clear();
    m_example = true;
    restartTimeGraph();
    resetSurveyState();
    updateCaption();
    // Clicking the plan adds a point right away, as after loading a plan of
    // your own; without switching away from the page that is open now.
    {
        const QSignalBlocker blocker(m_measureAction);
        m_measureAction->setChecked(true);
    }
    m_view->setMeasureMode(true);
    m_exampleMessage = i18n(
        "An example survey of a made-up office is open on the Site Survey page. Load your own floor plan, or choose File > New to "
        "remove the example.");
    showMessage(m_exampleMessage, KMessageWidget::Information);
}

void MainWindow::leaveExample()
{
    if (m_example && m_message->text() == m_exampleMessage) {
        m_message->animatedHide();
    }
    m_example = false;
}

bool MainWindow::isExample() const
{
    return m_example;
}

void MainWindow::updateCaption()
{
    const QString name = m_example ? i18nc("@title:window", "Example Survey")
        : m_currentPath.isEmpty()  ? i18nc("@title:window", "Untitled Survey")
                                   : QFileInfo(m_currentPath).completeBaseName();
    setCaption(name, m_survey->isModified());
}

bool MainWindow::queryClose()
{
    if (!m_survey->isModified()) {
        return true;
    }
    const auto answer = KMessageBox::warningTwoActionsCancel(this,
                                                             i18n("The survey has unsaved changes. Do you want to save them?"),
                                                             i18nc("@title:window", "Unsaved Changes"),
                                                             KStandardGuiItem::save(),
                                                             KStandardGuiItem::discard());
    if (answer == KMessageBox::PrimaryAction) {
        return saveSurvey();
    }
    return answer == KMessageBox::SecondaryAction;
}

void MainWindow::newSurvey()
{
    if (!queryClose()) {
        return;
    }
    m_currentPath.clear();
    leaveExample();
    m_survey->clear();
    restartTimeGraph(); // the signals of the previous place do not belong to the new survey
    resetSurveyState();
    updateCaption();
}

void MainWindow::openSurvey()
{
    // The file first: cancelling this dialog must not have cost unsaved work.
    const QString path = QFileDialog::getOpenFileName(this, i18nc("@title:window", "Open Survey"), QString(), SurveyFilter());
    if (!path.isEmpty() && queryClose()) {
        openFile(path);
    }
}

bool MainWindow::openFile(const QString &path)
{
    QString error;
    if (!m_survey->load(path, &error)) {
        showError(this, i18n("Could not open %1:\n%2", path, error));
        return false;
    }
    m_currentPath = path;
    leaveExample();
    resetSurveyState();
    // A saved Time Graph comes back paused, ending at the right edge.
    if (m_survey->timeGraph().isEmpty()) {
        restartTimeGraph();
    } else {
        m_savedGraphShown = true;
        m_history.restore(m_survey->timeGraph(), SignalHistory::monotonicNowMs());
        m_timePause->setChecked(true);
        m_timeGraph->setPaused(true); // also when it was paused already
        refreshTimeGraph();
        m_timeGraph->refresh();
        showMessage(i18n("The Time Graph is paused and shows the hour saved with this survey, up to %1. Click Resume to measure live again.",
                         QLocale().toString(m_survey->timeGraphEnd(), QLocale::ShortFormat)),
                    KMessageWidget::Information);
        m_message->addAction(m_resumeAction);
    }
    if (m_survey->isFloorPlanDamaged()) {
        // Save must not replace the file by one without the plan.
        m_currentPath.clear();
        showError(this,
                  i18n("The floor plan in %1 is damaged and cannot be shown. The measurements are there. To keep the original file as it is, Save asks for a "
                       "new name.",
                       path));
    }
    updateCaption();
    showSurveyPage();
    return true;
}

bool MainWindow::saveSurvey()
{
    if (m_currentPath.isEmpty()) {
        return saveSurveyAs();
    }
    return saveTo(m_currentPath);
}

bool MainWindow::saveSurveyAs()
{
    QString path = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Save Survey"), m_currentPath, SurveyFilter());
    path = withSuffix(this, path, u"ssq"_s);
    if (path.isEmpty()) {
        return false;
    }
    return saveTo(path);
}

bool MainWindow::saveTo(const QString &path)
{
    QString error;
    // The last hour of the Time Graph goes with the survey. A saved hour that is
    // still shown stays as it was, with its own time.
    if (!m_savedGraphShown && !m_history.series().isEmpty()) {
        m_survey->setTimeGraph(m_history.relativeTo(SignalHistory::monotonicNowMs()), QDateTime::currentDateTime());
    }
    if (!m_survey->save(path, &error)) {
        showError(this, i18n("Could not save %1:\n%2", path, error));
        return false;
    }
    m_currentPath = path;
    leaveExample();
    m_survey->setModified(false);
    updateCaption();
    return true;
}

void MainWindow::loadFloorPlan()
{
    QStringList patterns{u"*.pdf"_s};
    const auto formats = QImageReader::supportedImageFormats();
    for (const auto &f : formats) {
        if (f != "pdf") { // Qt PDF, when installed, adds it as an image format
            patterns << u"*."_s + QString::fromLatin1(f);
        }
    }
    const QString path = QFileDialog::getOpenFileName(this,
                                                      i18nc("@title:window", "Load Floor Plan"),
                                                      QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                                                      i18n("Images and PDF files (%1)", patterns.join(u' ')));
    if (!path.isEmpty()) {
        openFloorPlan(path);
    }
}

void MainWindow::openFloorPlan(const QString &path)
{
    QSize originalSize;
    QString error;
    QImage image;
    if (PdfPlan::isPdf(path)) {
        PdfPlan pdf;
        if (pdf.load(path, &error)) {
            int page = 0;
            if (pdf.pageCount() > 1) {
                PdfPageDialog dialog(pdf, this);
                if (dialog.exec() != QDialog::Accepted) {
                    return;
                }
                page = dialog.page();
            }
            // A detailed drawing takes a few seconds.
            QApplication::setOverrideCursor(Qt::WaitCursor);
            image = pdf.render(page);
            QApplication::restoreOverrideCursor();
            if (image.isNull()) {
                error = i18n("Page %1 of the PDF file cannot be shown.", QString::number(page + 1));
            }
        }
    } else {
        image = Survey::readFloorPlan(path, &originalSize, &error);
    }
    if (image.isNull()) {
        showError(this, i18n("Could not load %1:\n%2", path, error));
        return;
    }
    // A floor plan of your own starts your own survey instead of changing the example.
    if (m_example) {
        if (!queryClose()) {
            return;
        }
        m_currentPath.clear();
        leaveExample();
        m_survey->clear();
        updateCaption();
    }
    if (!m_survey->points().isEmpty()
        && KMessageBox::warningContinueCancel(this,
                                              i18np("The survey already has %1 measurement point. Its position will not match a different floor plan.",
                                                    "The survey already has %1 measurement points. Their positions will not match a different floor plan.",
                                                    m_survey->points().size()),
                                              i18nc("@title:window", "Replace Floor Plan"))
            != KMessageBox::Continue) {
        return;
    }
    if (m_survey->floorPlan().isNull() && m_survey->points().isEmpty()) {
        restartTimeGraph(); // the first floor plan starts a survey
    }
    m_survey->setFloorPlan(image);
    resetSurveyState();
    if (m_survey->name().isEmpty()) {
        m_survey->setName(QFileInfo(path).completeBaseName());
    }
    showSurveyPage();
    m_measureAction->setChecked(true);
    if (originalSize.isValid()) {
        showMessage(i18n("The image of %1 × %2 pixels is larger than a floor plan can be and was scaled down to %3 × %4 pixels.",
                         originalSize.width(),
                         originalSize.height(),
                         image.width(),
                         image.height()),
                    KMessageWidget::Information);
    }
}

// ---------------------------------------------------------------------------
// Survey

void MainWindow::startMeasurement(const QPointF &pos)
{
    if (m_measurementPending) {
        statusBar()->showMessage(i18n("A measurement is still in progress."), 3000);
        return;
    }
    m_measurementPending = true;
    m_pendingPos = pos;
    refreshPointList();
    statusBar()->showMessage(i18n("Measuring, stay at this spot…"));
    m_measurementNeedsNewScan = m_scanner->isScanning();
    if (!m_measurementNeedsNewScan) {
        m_scanner->requestScan();
    }
}

void MainWindow::resetSurveyState()
{
    m_measurementPending = false;
    m_measurementNeedsNewScan = false;
    m_selectedPoint = -1;
    updateDeleteAction();
    m_view->setSelectedPoint(-1);
    refreshPointList();
    updatePointDetails();
}

void MainWindow::deletePoint(int id)
{
    if (id < 0) {
        return;
    }
    m_survey->removePoint(id);
    if (m_selectedPoint == id) {
        m_selectedPoint = -1;
        updateDeleteAction();
        updatePointDetails();
    }
}

// Del works in the whole window: only where the point that goes is in sight.
void MainWindow::updateDeleteAction()
{
    m_deletePointAction->setEnabled(m_selectedPoint >= 0 && m_tabs->currentWidget() == m_surveyPage);
}

void MainWindow::selectPoint(int id)
{
    if (m_selectedPoint == id) {
        return;
    }
    m_selectedPoint = id;
    updateDeleteAction();
    m_view->setSelectedPoint(id);
    for (int i = 0; i < m_pointList->topLevelItemCount(); ++i) {
        auto *item = m_pointList->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toInt() == id) {
            const QSignalBlocker blocker(m_pointList);
            m_pointList->setCurrentItem(item);
        }
    }
    updatePointDetails();
}

void MainWindow::updatePointDetails()
{
    m_pointDetails->clear();
    const MeasurementPoint *p = m_survey->point(m_selectedPoint);
    if (!p) {
        return;
    }
    QList<QTreeWidgetItem *> items;
    for (const auto &s : p->samples) {
        auto *item =
            new SortableItem({s.ssid.isEmpty() ? i18n("(hidden)") : s.ssid, s.bssid, QString::number(channelFromFrequency(s.freqMhz)), dbmString(s.signalDbm)});
        item->setData(2, Qt::UserRole, channelFromFrequency(s.freqMhz));
        item->setData(3, Qt::UserRole, s.signalDbm);
        if (s.bssid == p->linkBssid) {
            QFont f = item->font(0);
            f.setBold(true);
            for (int c = 0; c < 4; ++c) {
                item->setFont(c, f);
            }
        }
        item->setForeground(3, Heatmap::colorFor(s.signalDbm, Heatmap::Metric::StrongestSignal).darker(115));
        items << item;
    }
    std::sort(items.begin(), items.end(), [](QTreeWidgetItem *a, QTreeWidgetItem *b) {
        return a->data(3, Qt::UserRole).toDouble() > b->data(3, Qt::UserRole).toDouble();
    });
    m_pointDetails->addTopLevelItems(items);
}

void MainWindow::refreshPointList()
{
    const auto settings = m_heatmapPanel->settings();
    QList<PointMarker> markers;
    {
        const QSignalBlocker blocker(m_pointList);
        m_pointList->clear();
        for (const auto &p : m_survey->points()) {
            const double v = Heatmap::valueAt(p, settings);
            PointMarker m;
            m.id = p.id;
            m.pos = p.pos;
            m.color = std::isnan(v) ? QColor(Qt::gray) : Heatmap::colorFor(v, settings.metric);
            if (m_heatmapPanel->showValues()) {
                m.label = std::isnan(v) ? u"–"_s : QString::number(boundedRound(v));
            }
            markers << m;

            auto *item = new QTreeWidgetItem({QString::number(p.id), p.time.toString(u"HH:mm:ss"_s), Heatmap::formatValue(v, settings.metric)});
            item->setData(0, Qt::UserRole, p.id);
            item->setForeground(2, m.color.darker(115));
            m_pointList->addTopLevelItem(item);
            if (p.id == m_selectedPoint) {
                m_pointList->setCurrentItem(item);
            }
        }
    }
    if (m_measurementPending) {
        PointMarker pending;
        pending.id = -1;
        pending.pos = m_pendingPos;
        pending.pending = true;
        markers << pending;
    }
    m_view->setMarkers(markers);
}

void MainWindow::refreshHeatmap()
{
    if (m_survey->floorPlan().isNull()) {
        return;
    }
    QApplication::setOverrideCursor(Qt::BusyCursor);
    m_view->setHeatmap(Heatmap::render(m_survey->floorPlan().size(), m_survey->points(), m_heatmapPanel->settings()));
    m_view->setHeatmapOpacity(m_heatmapPanel->opacity());
    QApplication::restoreOverrideCursor();
}

// ---------------------------------------------------------------------------
// Scanning

void MainWindow::onScanFinished(const QList<BssInfo> &results, bool fresh)
{
    m_busy->setVisible(false);
    m_scanAction->setEnabled(true);
    m_lastScan = results;
    m_networkModel->setResults(results);
    refreshChannels();
    if (const int ifindex = m_scanner->interface().ifindex; ifindex > 0) {
        m_spectrumView->addScan(m_channelSurveys(ifindex), results, SignalHistory::monotonicNowMs());
    }
    if (!m_savedGraphShown) {
        m_history.addScan(results, SignalHistory::monotonicNowMs());
    }
    refreshTimeGraph();
    m_roaming->setLatestScan(results);
    updateAnalysis();
    m_statusScan->setText(i18ncp("@info:status", "%1 access point", "%1 access points", results.size()));

    if (m_measurementPending && m_measurementNeedsNewScan) {
        m_measurementNeedsNewScan = false;
        m_scanner->requestScan();
    } else if (m_measurementPending && !fresh && Survey::usableSampleCount(results) == 0) {
        // The scan did not finish and the cached results are too old to
        // describe this spot: an empty point would look like a dead zone.
        m_measurementPending = false;
        refreshPointList();
        statusBar()->clearMessage();
        showMessage(i18n("The scan did not complete in time and no recent results were available, so no measurement was recorded. Try again."),
                    KMessageWidget::Warning);
    } else if (m_measurementPending) {
        m_measurementPending = false;
        const StationInfo link = Nl80211::station(m_scanner->interface().ifindex);
        const int id = m_survey->addPoint(m_pendingPos, results, link);
        if (id < 0) {
            refreshPointList();
            statusBar()->clearMessage();
            showMessage(i18n("This survey is full: it holds %1 measurement points. Start a new survey for more.", Survey::MaxPoints), KMessageWidget::Warning);
            return;
        }
        selectPoint(id);
        statusBar()->showMessage(fresh ? i18n("Measurement %1 recorded.", id)
                                       : i18n("Measurement %1 recorded from cached results; the scan did not complete in time.", id),
                                 5000);
    } else {
        refreshDiagnostics();
    }
}

void MainWindow::onScanFailed(const QString &message)
{
    m_busy->setVisible(false);
    m_scanAction->setEnabled(true);
    m_statusScan->setText(i18nc("@info:status", "Scan failed"));
    if (m_measurementPending) {
        m_measurementPending = false;
        m_measurementNeedsNewScan = false;
        refreshPointList();
    }
    showMessage(message, KMessageWidget::Error);
#ifdef Q_OS_WIN
    if (message.contains(Nl80211::locationDeniedMessage())) {
        // One action, made on the first refusal and used again after that.
        auto *settings = m_message->findChild<QAction *>(u"openLocationSettings"_s);
        if (!settings) {
            settings = new QAction(QIcon::fromTheme(u"preferences-system-privacy"_s), i18nc("@action:button", "Open Location Settings"), m_message);
            settings->setObjectName(u"openLocationSettings"_s);
            connect(settings, &QAction::triggered, this, [] {
                QDesktopServices::openUrl(QUrl(u"ms-settings:privacy-location"_s));
            });
        }
        m_message->addAction(settings);
    }
#endif
}

// ---------------------------------------------------------------------------
// Roaming

void MainWindow::updateAnalysis()
{
    // Only while the page is visible: the link is polled twice a second. The
    // history starts again on return, so the rates are always recent.
    if (m_tabs->currentWidget() != m_analysisView) {
        m_rateHistory.clear();
        return;
    }
    const StationInfo station = m_rateHistory.add(m_roaming->currentStation(), monotonicMs());
    m_analysisView->setResult(ConnectionAnalysis::analyse(station, m_roaming->currentSsid(), m_lastScan, m_rateHistory.idle()));
}

void MainWindow::updateLinkStatus(const StationInfo &station)
{
    updateAnalysis();
    const auto iface = m_scanner->interface();
    if (!station.valid) {
        m_statusLink->setText(i18nc("@info:status", "%1: not connected", interfaceLabel(iface.name)));
        m_linkSummary->setText(i18n("<b>Not connected.</b> Roaming events are still recorded once the interface associates."));
        return;
    }
    const QString ssid = m_roaming->currentSsid();
    BssInfo bss;
    for (const auto &b : std::as_const(m_lastScan)) {
        if (b.bssid == station.bssid) {
            bss = b;
        }
    }
    m_statusLink->setText(i18nc("@info:status interface: ssid, bssid, channel, signal, bitrate",
                                "%1: %2 · %3 · channel %4 · %5 · %6 Mbit/s",
                                interfaceLabel(iface.name),
                                ssid,
                                station.bssid,
                                bss.channel ? QString::number(bss.channel) : u"?"_s,
                                dbmString(station.signalDbm),
                                QString::number(station.txBitrateMbps, 'f', 0)));

    auto flag = [&](bool v) {
        return v ? u"✔"_s : u"✘"_s;
    };
    // More than nine placeholders: use the substitution API.
    m_linkSummary->setText(ki18n("<b>%1</b> on %2 · signal %3 (avg %4) · TX %5 Mbit/s, RX %6 Mbit/s · retries %7, failed %8, beacon loss %9<br/>"
                                 "Current AP: 802.11k %10 · 802.11v %11 · 802.11r %12 · %13")
                               .subs(ssid.toHtmlEscaped())
                               .subs(station.bssid)
                               .subs(dbmString(station.signalDbm))
                               .subs(dbmString(station.signalAvgDbm))
                               .subs(QString::number(station.txBitrateMbps, 'f', 1))
                               .subs(QString::number(station.rxBitrateMbps, 'f', 1))
                               .subs(station.txRetries)
                               .subs(station.txFailed)
                               .subs(station.beaconLoss)
                               .subs(flag(bss.rrm))
                               .subs(flag(bss.btm))
                               .subs(flag(bss.ft()))
                               .subs(bss.bssid.isEmpty() ? i18n("not in last scan") : bss.securityLabel())
                               .toString());
}

void MainWindow::appendRoam(int index)
{
    auto *item = new QTreeWidgetItem;
    m_roamList->addTopLevelItem(item);
    updateRoam(index);
    m_roamList->scrollToItem(item);
    refreshDiagnostics();
}

void MainWindow::updateRoam(int index)
{
    const auto &roams = m_roaming->roams();
    if (index < 0 || index >= roams.size() || index >= m_roamList->topLevelItemCount()) {
        return;
    }
    const RoamRecord &r = roams.at(index);
    auto *item = m_roamList->topLevelItem(index);
    item->setText(0, timeString(r.timestampMs));
    item->setText(1, r.fromBssid.isEmpty() ? u"–"_s : r.fromBssid);
    item->setText(2, r.toBssid.isEmpty() ? u"–"_s : r.toBssid);
    item->setText(3, r.methodLabel() + (r.hardRoam ? i18nc("@item suffix", " (after disconnect)") : QString()));
    item->setText(4, r.durationMs >= 0 ? i18nc("@item milliseconds", "%1 ms", r.durationMs) : u"–"_s);
    item->setText(5, r.authorizedMs >= 0 ? i18nc("@item milliseconds", "%1 ms", r.authorizedMs) : u"–"_s);
    item->setText(6, dbmString(r.fromSignalDbm));
    item->setText(7, dbmString(r.toSignalDbm));
    item->setText(8, r.note);
    Finding::Severity sev = Finding::Ok;
    if (!r.success) {
        sev = Finding::Error;
    } else if (r.hardRoam || r.durationMs > 100) {
        sev = Finding::Warning;
    }
    item->setIcon(0, severityIcon(sev));
}

void MainWindow::appendEvent(const MlmeEvent &e)
{
    QStringList details;
    if (e.authAlgorithm >= 0) {
        details << i18n("algorithm: %1", authAlgorithmName(e.authAlgorithm));
    }
    if (e.statusCode >= 0) {
        details << (e.type == MlmeEvent::ChannelSwitch ? i18n("frequency %1 MHz", e.statusCode) : i18n("status %1", e.statusCode));
    }
    if (e.reasonCode >= 0) {
        details << i18n("reason %1", e.reasonCode);
    }
    if (e.byAp) {
        details << i18n("initiated by AP");
    }
    if (e.timedOut) {
        details << i18n("timed out");
    }
    auto *item = new QTreeWidgetItem({timeString(e.timestampMs), mlmeEventName(e.type), e.bssid, details.join(u", "_s)});
    m_eventList->addTopLevelItem(item);
    while (m_eventList->topLevelItemCount() > RoamingMonitor::MaxEvents) {
        delete m_eventList->takeTopLevelItem(0);
    }
    if (!m_eventScroll.isActive()) {
        m_eventScroll.start(); // once for a burst of events
    }
}

void MainWindow::refreshDiagnostics()
{
    // Merge the survey catalogue with what is visible right now.
    QHash<QString, BssInfo> all = m_survey->catalogue();
    for (const auto &b : std::as_const(m_lastScan)) {
        all.insert(b.bssid, b);
    }

    // Keep the scope selector up to date.
    QSet<QString> names;
    for (const auto &b : std::as_const(all)) {
        if (!b.ssid.isEmpty()) {
            names.insert(b.ssid);
        }
    }
    QStringList ssids(names.cbegin(), names.cend());
    ssids.sort(Qt::CaseInsensitive);
    QString scope = m_diagnosticsScope->currentData().toString();
    if (m_diagnosticsScope->count() == 0 && !m_roaming->currentSsid().isEmpty()) {
        scope = m_roaming->currentSsid();
    }
    {
        const QSignalBlocker blocker(m_diagnosticsScope);
        m_diagnosticsScope->clear();
        m_diagnosticsScope->addItem(QIcon::fromTheme(u"network-wireless"_s), i18nc("@item:inlistbox", "All networks"), QString());
        for (const auto &s : std::as_const(ssids)) {
            m_diagnosticsScope->addItem(s, s);
        }
        const int idx = m_diagnosticsScope->findData(scope);
        m_diagnosticsScope->setCurrentIndex(idx >= 0 ? idx : 0);
        scope = m_diagnosticsScope->currentData().toString();
    }

    if (!scope.isEmpty()) {
        for (auto it = all.begin(); it != all.end();) {
            it = it->ssid == scope ? std::next(it) : all.erase(it);
        }
    }

    const auto findings = Diagnostics::analyse(all, m_survey->points(), m_roaming->roams(), m_roaming->stickyWarnings(), m_heatmapPanel->coverageThreshold());
    m_diagnostics->clear();
    for (const auto &f : findings) {
        if (!scope.isEmpty() && f.scope != scope && f.scope != i18nc("@item scope of a finding", "Roaming") && !all.contains(f.scope)) {
            continue;
        }
        auto *item = new QTreeWidgetItem({f.title, f.scope, f.detail});
        item->setIcon(0, severityIcon(f.severity));
        // Always rich text with the detail escaped: it can hold SSIDs and notes.
        item->setToolTip(2, Qt::convertFromPlainText(f.detail));
        m_diagnostics->addTopLevelItem(item);
    }
    if (findings.isEmpty()) {
        auto *item = new QTreeWidgetItem({i18n("Nothing to report yet"), QString(), i18n("Scan, take measurements or walk around to collect roaming data.")});
        item->setIcon(0, QIcon::fromTheme(u"data-information"_s));
        m_diagnostics->addTopLevelItem(item);
    }
}

// ---------------------------------------------------------------------------
// Export

void MainWindow::exportHeatmap()
{
    if (m_survey->floorPlan().isNull()) {
        showMessage(i18n("Load a floor plan and take measurements before exporting a heatmap."), KMessageWidget::Information);
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Export Heatmap"), QString(), i18n("PNG Image (*.png)"));
    path = withSuffix(this, path, u"png"_s);
    if (path.isEmpty()) {
        return;
    }
    QImage image = m_view->renderComposite();
    {
        QPainter p(&image);
        const auto metric = m_heatmapPanel->settings().metric;
        QFont f = font();
        f.setPointSizeF(std::max(9.0, image.width() / 120.0));
        const QFontMetrics fm(f);
        const QSize legendSize(std::min(420, image.width() / 3), fm.height() + 22);
        const QImage legend = Heatmap::legend(metric, legendSize, f, QColor(0x23, 0x26, 0x29));
        // The caption says what the colours mean (metric, network, band), so the
        // exported image can be read without the application.
        const QString caption = fm.elidedText(m_heatmapPanel->caption(), Qt::ElideRight, legendSize.width());
        const int captionHeight = fm.height() + 4;
        const QRect box(image.width() - legendSize.width() - 28,
                        image.height() - legendSize.height() - captionHeight - 28,
                        legendSize.width() + 16,
                        legendSize.height() + captionHeight + 16);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawRoundedRect(box, 6, 6);
        p.setFont(f);
        p.setPen(QColor(0x23, 0x26, 0x29));
        p.drawText(QRect(box.left() + 8, box.top() + 8, legendSize.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter, caption);
        p.drawImage(QRect(box.topLeft() + QPoint(8, 8 + captionHeight), legendSize), legend);
    }
    // As the other exports: an existing file is replaced only by a complete one.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG") || !file.commit()) {
        showError(this, i18n("Could not write %1.", path));
    }
}

void MainWindow::exportPointsCsv()
{
    QString path = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Export Measurements"), QString(), i18n("CSV File (*.csv)"));
    path = withSuffix(this, path, u"csv"_s);
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        showError(this, file.errorString());
        return;
    }
    QTextStream out(&file);
    out << "point,x,y,time,ssid,bssid,frequency_mhz,channel,signal_dbm,associated\n";
    for (const auto &p : m_survey->points()) {
        for (const auto &s : p.samples) {
            out << p.id << ',' << boundedRound(p.pos.x()) << ',' << boundedRound(p.pos.y()) << ',' << withOffset(p.time).toString(Qt::ISODate) << ','
                << csvField(s.ssid) << ',' << csvField(s.bssid) << ',' << s.freqMhz << ',' << channelFromFrequency(s.freqMhz) << ',' << s.signalDbm << ','
                << (s.bssid == p.linkBssid ? "yes" : "no") << '\n';
        }
    }
    out.flush();
    if (!file.commit()) {
        showError(this, file.errorString());
    }
}

void MainWindow::exportSpeedTestsCsv()
{
    QString path = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Export Speed Test History"), QString(), i18n("CSV File (*.csv)"));
    path = withSuffix(this, path, u"csv"_s);
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(SpeedTestView::historyCsv(m_speedTestView->history())) < 0 || !file.commit()) {
        showError(this, file.errorString());
    }
}

void MainWindow::exportRoamingCsv()
{
    QString path = QFileDialog::getSaveFileName(this, i18nc("@title:window", "Export Roaming Log"), QString(), i18n("CSV File (*.csv)"));
    path = withSuffix(this, path, u"csv"_s);
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        showError(this, file.errorString());
        return;
    }
    QTextStream out(&file);
    out << "time,from_bssid,to_bssid,auth_algorithm,duration_ms,authorized_ms,signal_before_dbm,signal_after_dbm,success,hard_roam,status,reason,note\n";
    for (const auto &r : m_roaming->roams()) {
        out << withOffset(QDateTime::fromMSecsSinceEpoch(r.timestampMs)).toString(Qt::ISODateWithMs) << ',' << csvField(r.fromBssid) << ','
            << csvField(r.toBssid) << ',' << csvField(r.methodLabel()) << ',' << r.durationMs << ',' << r.authorizedMs << ','
            << (std::isnan(r.fromSignalDbm) ? QString() : QString::number(r.fromSignalDbm)) << ','
            << (std::isnan(r.toSignalDbm) ? QString() : QString::number(r.toSignalDbm)) << ',' << (r.success ? "yes" : "no") << ','
            << (r.hardRoam ? "yes" : "no") << ',' << r.statusCode << ',' << r.reasonCode << ',' << csvField(r.note) << '\n';
    }
    out.flush();
    if (!file.commit()) {
        showError(this, file.errorString());
    }
}

void MainWindow::showMessage(const QString &text, int type)
{
    // A button belongs to one message only.
    m_message->clearActions();
    m_message->setText(text);
    m_message->setMessageType(KMessageWidget::MessageType(type));
    m_message->animatedShow();
}
