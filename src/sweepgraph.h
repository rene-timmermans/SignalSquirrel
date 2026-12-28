// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "signalshapes.h"
#include "sweephistory.h"

#include <QColor>
#include <QPainterPath>
#include <QWidget>

// The live spectrum of an analyser. Above: how much of the time every strength is
// reached per frequency (the density), with the current, average and maximum strength as
// lines. Below: the same frequencies over time, the newest on top. Both show the
// same period: the last minutes, or an earlier one to look back at.
class SweepGraph : public QWidget
{
    Q_OBJECT
public:
    enum Layer {
        Current = 1,
        Average = 2,
        Maximum = 4,
        Density = 8
    };
    Q_DECLARE_FLAGS(Layers, Layer)
    enum class Axis {
        Frequency,
        WifiChannels,
        ZigbeeChannels // 2.4 GHz only; elsewhere the frequency
    };

    explicit SweepGraph(QWidget *parent = nullptr);

    void setBand(Band band);
    void clear();
    void add(const Sweep &sweep, qint64 timeMs);
    void setNetworks(const QList<BssInfo> &networks);
    const QList<BssInfo> &networks() const;
    void setNetworksShown(bool shown);
    // Stands out among the others; empty for none.
    void setHighlightedNetwork(const QString &bssid);
    void setLayers(Layers layers);
    Layers layers() const;
    void setAxis(Axis axis);
    Axis axis() const;
    // Shown while there is nothing measured.
    void setPlaceholder(const QString &text);

    // How long a period is shown.
    void setSpan(qint64 ms);
    qint64 span() const;
    // The end of the period; at or after the newest measurement the graph
    // keeps up with the measurements again.
    void setEnd(qint64 timeMs);
    qint64 end() const;
    bool isLive() const;

    // The frequencies from the left to the right edge.
    double lowMhz() const;
    double highMhz() const;

    // An example to compare with the measurements; one without an outline
    // takes it away.
    void setShape(const SignalShape &shape);
    const SignalShape &shape() const;
    // Where the middle and the top of the example are, in MHz and dBm.
    QPointF shapePosition() const;

    // While choosing, dragging marks a range of frequencies.
    void setRangeChoosing(bool choosing);
    void setRange(double fromMhz, double toMhz);
    double rangeFrom() const;
    double rangeTo() const;

    // The period shown, and everything there is.
    const SweepHistory &history() const;
    const SweepRecording &recording() const;

    struct Tick {
        double position = 0; // MHz, or milliseconds since 1970
        QString label;
    };
    // The frequency axis when there is room for so many labels.
    QList<Tick> frequencyTicks(int room) const;
    // Whole moments in the period, the newest first, when there is room for so
    // many labels.
    QList<Tick> timeTicks(int room) const;

    static QColor layerColor(Layer layer);
    // From dark blue (rare) by way of green and yellow to red (half of the time
    // or more).
    static QColor densityColor(double percent);
    // An example as it is drawn in a graph of this size.
    static QPainterPath shapePath(const SignalShape &shape, Band band, const QRectF &plot);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    // Another period: moved, not grown by a measurement.
    void periodChanged();
    void rangeChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    QRectF levelPlot() const;
    QRectF timePlot() const;
    double xFor(double mhz, const QRectF &plot) const;
    double yForTime(qint64 timeMs, const QRectF &plot) const;
    void rebuild();
    void dropOld();
    void moveShape(const QPointF &position);
    void paintDensity(QPainter &p, const QRectF &plot) const;
    void paintNetworks(QPainter &p, const QRectF &plot) const;
    void paintLevels(QPainter &p, const QRectF &plot) const;
    void paintWaterfall(QPainter &p, const QRectF &plot) const;
    void paintShape(QPainter &p, const QRectF &plot) const;
    void paintRange(QPainter &p, const QRectF &plot) const;
    double mhzAt(double x, const QRectF &plot) const;
    void paintPeriod(QPainter &p, const QRectF &plot) const;
    void paintFrequencies(QPainter &p, const QRectF &plot) const;
    QStringList explanationAt(const QPointF &position) const;

    SweepHistory m_history;
    SweepRecording m_recording;
    qint64 m_span = 120000; // two minutes
    qint64 m_end = 0;
    bool m_live = true;
    SignalShape m_shape;
    QPointF m_shapePosition;
    QList<BssInfo> m_networks;
    bool m_networksShown = true;
    QString m_highlighted;
    bool m_choosing = false;
    double m_rangeStart = 0;
    double m_rangeFrom = 0;
    double m_rangeTo = 0;
    Layers m_layers = Layers(Current | Density);
    Axis m_axis = Axis::Frequency;
    QString m_placeholder;
    Band m_band = Band::Band24;
};
Q_DECLARE_OPERATORS_FOR_FLAGS(SweepGraph::Layers)
