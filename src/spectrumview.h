// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "analyzerreader.h"
#include "channelload.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QStackedWidget;
class QTimer;
class QToolButton;
class QTreeWidget;
class SweepView;

// The load per channel as bars over the frequencies, and below it the same
// channels over time, the newest scan on top.
class SpectrumGraph : public QWidget
{
    Q_OBJECT
public:
    explicit SpectrumGraph(QWidget *parent = nullptr);

    void setData(const QList<ChannelLoad> &channels, const QList<ChannelLoadHistory::Row> &rows, Band band);

    // What a screen reader says: the busiest channels and those that stand out.
    QString accessibleSummary() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QRectF barPlot() const;
    QRectF timePlot() const;
    // The horizontal range of a channel.
    QRectF column(int freqMhz, const QRectF &plot) const;
    void paintBars(QPainter &p, const QRectF &plot) const;
    void paintHistory(QPainter &p, const QRectF &plot) const;

    QList<ChannelLoad> m_channels;
    QList<ChannelLoadHistory::Row> m_rows;
    Band m_band = Band::Band24;
};

// The Spectrum page: how busy every channel is and which of that Wi-Fi does
// not explain, or the real spectrum when an analyser is plugged in.
class SpectrumView : public QWidget
{
    Q_OBJECT
public:
    enum Column {
        ChannelColumn,
        LoadColumn,
        WifiColumn,
        OtherColumn,
        NoiseColumn,
        NetworksColumn,
        RemarkColumn
    };

    explicit SpectrumView(const AnalyzerBackend &backend, QWidget *parent = nullptr);
    ~SpectrumView() override;

    void clear();
    void addScan(const QList<ChannelSurvey> &surveys, const QList<BssInfo> &networks, qint64 timeMs);
    bool isPaused() const;

    // The hints of a channel in words, one sentence each.
    static QStringList remarks(const ChannelLoad &channel);

Q_SIGNALS:
    void pausedChanged(bool paused);
    void explanationRequested();

protected:
    // The analyser is only in use while the page is shown.
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void refresh();
    void refreshDevices();
    void refreshAnalyzerText(const WiSpy::Device &device, Band band);
    // Without a path: the Wi-Fi adapter.
    WiSpy::Device selectedDevice() const;
    void updateReader(Band band);
    void stopReader();

    AnalyzerBackend m_backend;
    QList<WiSpy::Device> m_devices;
    AnalyzerReader *m_reader = nullptr;
    WiSpy::Device m_readerDevice;
    Band m_readerBand = Band::Unknown;
    QString m_error;
    bool m_sourceChosen = false;

    ChannelLoadHistory m_history;
    bool m_bandChosen = false;
    Band m_connectedBand = Band::Unknown;
    QComboBox *m_band;
    QComboBox *m_sourceBox;
    QCheckBox *m_networksShown;
    QToolButton *m_pause;
    QStackedWidget *m_stack;
    SweepView *m_sweeps;
    QTimer *m_deviceTimer;
    QTimer *m_tableTimer;
    QLabel *m_source;
    SpectrumGraph *m_graph;
    QTreeWidget *m_table;
};
