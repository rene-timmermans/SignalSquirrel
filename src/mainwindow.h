// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "analyzerport.h"
#include "connectionanalysis.h"
#include "signalhistory.h"
#include "wifitypes.h"

#include <KXmlGuiWindow>

#include <QPointF>
#include <QPointer>
#include <QTimer>

#include <functional>

class KSqueezedTextLabel;
class QComboBox;
class QDockWidget;
class QLabel;
class QLineEdit;
class QSortFilterProxyModel;
class QStackedWidget;
class QTabWidget;
class QTreeView;
class QTreeWidget;
class QAction;
class KBusyIndicatorWidget;
class KMessageWidget;
class KSelectAction;
class KToggleAction;

class AnalysisView;
class DevicesView;
class ChannelGraph;
class ChannelRatingView;
class FloorPlanView;
class HeatmapPanel;
class NetworkModel;
class Nl80211Monitor;
class RoamingMonitor;
class Scanner;
class HandbookWindow;
class SignalChart;
class TimeGraph;
class SpeedTestView;
class SpectrumView;
class QToolButton;
class Survey;

class MainWindow : public KXmlGuiWindow
{
    Q_OBJECT
public:
    // What the window uses of the Wi-Fi hardware; empty members mean the real
    // thing. Tests stand in for it.
    struct Backend {
        std::function<Scanner *(Nl80211Monitor *monitor, QObject *parent)> createScanner;
        std::function<QList<WifiInterface>(QString *error)> interfaces;
        // Load and noise per channel of an interface.
        std::function<QList<ChannelSurvey>(int ifindex)> channelSurveys;
        // USB spectrum analysers.
        AnalyzerBackend analyzers = AnalyzerBackend::system();
        // Starts the new instance after a language change, with these arguments.
        std::function<bool(const QStringList &arguments)> restart;
        // Opens the example survey on the first start of a new installation.
        bool exampleOnFirstStart = true;
    };

    explicit MainWindow(QWidget *parent = nullptr);
    explicit MainWindow(const Backend &backend, QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openFile(const QString &path);
    void openFloorPlan(const QString &path);
    // The made-up office of the screenshots, so a new user sees how it works.
    void openExample();
    bool isExample() const;

    // The user manual window, created on first use.
    HandbookWindow *showHandbook();

protected:
    bool queryClose() override;
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void setupActions();
    QWidget *createSurveyPage();
    QWidget *createNetworksPage();
    QWidget *createRoamingPage();
    QWidget *createDiagnosticsPage();
    QWidget *createChannelsPage();
    QWidget *createTimeGraphPage();
    void createDocks();
    void updateSurveyDocks();
    void showSurveyPage();

    void populateInterfaces();
    void selectInterface(const WifiInterface &iface);
    void dropMeasurement();

    // File handling
    void newSurvey();
    void openSurvey();
    bool saveSurvey();
    bool saveSurveyAs();
    bool saveTo(const QString &path);
    void loadFloorPlan();
    void updateCaption();
    // The survey is no longer the example: its message goes away.
    void leaveExample();
    // Loads the example without asking about unsaved changes.
    void loadExample();

    // Survey
    void startMeasurement(const QPointF &pos);
    void deletePoint(int id);
    void selectPoint(int id);
    // After New, Open or a new floor plan: no pending measurement, no selection.
    void resetSurveyState();
    void updateDeleteAction();
    void updatePointDetails();
    void refreshHeatmap();
    void refreshPointList();

    // Scanning
    void onScanFinished(const QList<BssInfo> &results, bool fresh);
    void onScanFailed(const QString &message);

    // Roaming
    void appendRoam(int index);
    void updateRoam(int index);
    void appendEvent(const MlmeEvent &event);
    void updateLinkStatus(const StationInfo &station);
    void updateAnalysis();
    void refreshDiagnostics();
    void refreshChannels();
    void refreshTimeGraph();
    // For another survey: an empty graph that measures live.
    void restartTimeGraph();
    void updateLiveScan();
    bool speedTestRunning() const;

    // Export
    void exportHeatmap();
    void exportPointsCsv();
    void exportSpeedTestsCsv();
    void exportRoamingCsv();

    void showMessage(const QString &text, int type);
    void setupHelpMenu();
    void changeLanguage(const QString &code);

    Survey *m_survey;
    Nl80211Monitor *m_monitor;
    Scanner *m_scanner;
    RoamingMonitor *m_roaming;
    NetworkModel *m_networkModel;
    QSortFilterProxyModel *m_networkProxy;

    std::function<QList<WifiInterface>(QString *error)> m_listInterfaces;
    std::function<QList<ChannelSurvey>(int ifindex)> m_channelSurveys;
    std::function<bool(const QStringList &arguments)> m_restart;
    QList<WifiInterface> m_interfaces;
    QList<BssInfo> m_lastScan;
    QString m_currentPath;
    bool m_example = false;
    QString m_exampleMessage;

    bool m_measurementPending = false;
    // The click came while a scan was already running: that scan started before
    // the user stood at the spot, so measure with the next one.
    bool m_measurementNeedsNewScan = false;
    QPointF m_pendingPos;
    int m_selectedPoint = -1;
    QTimer *m_autoScanTimer = nullptr;
    // Signal over time
    SignalHistory m_history;
    // The Time Graph shows the hour that was saved with the survey, until
    // Resume. Nothing that is measured now goes into it.
    bool m_savedGraphShown = false;
    QWidget *m_timePage = nullptr;
    TimeGraph *m_timeGraph = nullptr;
    SpeedTestView *m_speedTestView = nullptr;
    QComboBox *m_timeBand = nullptr;
    QToolButton *m_timePause = nullptr;
    // Resume in the message after opening a survey with a Time Graph, so it
    // works from every page.
    QAction *m_resumeAction = nullptr;
    bool m_timeBandChosen = false;
    QTimer *m_liveScanTimer = nullptr; // scans while the time graph or the spectrum is shown
    QTimer m_interfaceRefresh;
    QTimer m_eventScroll;
    QList<QDockWidget *> m_hiddenDocks;
    bool m_surveyDocksRestored = false;
    QDockWidget *m_heatmapDock = nullptr;
    QDockWidget *m_pointsDock = nullptr;
    QPointer<HandbookWindow> m_handbook;

    // Widgets
    KMessageWidget *m_message;
    QTabWidget *m_tabs;
    QWidget *m_surveyPage = nullptr;
    AnalysisView *m_analysisView = nullptr;
    DevicesView *m_devicesView = nullptr;
    SpectrumView *m_spectrumView = nullptr;
    ConnectionAnalysis::RateHistory m_rateHistory;
    QStackedWidget *m_surveyStack;
    FloorPlanView *m_view;
    QTreeView *m_networkView;
    QLineEdit *m_networkFilter;
    SignalChart *m_chart;
    QTreeWidget *m_roamList;
    QTreeWidget *m_eventList;
    QLabel *m_linkSummary;
    QTreeWidget *m_diagnostics;
    ChannelGraph *m_channelGraph;
    ChannelRatingView *m_channelRating = nullptr;
    QComboBox *m_channelBand;
    QComboBox *m_channelWidth;
    QComboBox *m_channelHighlight;
    QLabel *m_channelAdvice;
    bool m_channelBandChosen = false;
    QComboBox *m_diagnosticsScope;
    HeatmapPanel *m_heatmapPanel;
    QTreeWidget *m_pointList;
    QTreeWidget *m_pointDetails;
    KSqueezedTextLabel *m_statusLink;
    QLabel *m_statusScan;
    KBusyIndicatorWidget *m_busy;

    // Actions
    KSelectAction *m_interfaceAction;
    KToggleAction *m_measureAction;
    KToggleAction *m_autoScanAction;
    QAction *m_scanAction;
    QAction *m_deletePointAction;
};
