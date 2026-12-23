// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sweephistory.h"

#include <QImage>
#include <QWidget>

class QTreeWidget;

// The live spectrum of an analyser: current, average and maximum strength over
// the frequencies, and below it the same over time, the newest on top.
class SweepGraph : public QWidget
{
    Q_OBJECT
public:
    explicit SweepGraph(QWidget *parent = nullptr);

    void setBand(Band band);
    void clear();
    void add(const Sweep &sweep);
    void setNetworks(const QList<BssInfo> &networks);
    void setNetworksShown(bool shown);
    // Shown while there is nothing measured.
    void setPlaceholder(const QString &text);

    const SweepHistory &history() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QRectF levelPlot() const;
    QRectF timePlot() const;
    double yFor(double dbm, const QRectF &plot) const;
    void paintNetworks(QPainter &p, const QRectF &plot) const;
    void paintLevels(QPainter &p, const QRectF &plot) const;
    void paintWaterfall(QPainter &p, const QRectF &plot) const;

    SweepHistory m_history;
    QImage m_waterfall; // ring of lines
    int m_line = 0; // the next one to write
    int m_lines = 0;
    QList<BssInfo> m_networks;
    bool m_networksShown = true;
    QString m_placeholder;
    Band m_band = Band::Band24;
};

// The graph with a table per channel.
class SweepView : public QWidget
{
    Q_OBJECT
public:
    enum Column {
        ChannelColumn,
        AverageColumn,
        MaximumColumn,
        ActiveColumn,
        NetworksColumn,
        RemarkColumn
    };

    explicit SweepView(QWidget *parent = nullptr);

    SweepGraph *graph() const;
    void setBand(Band band);
    void clear();
    void add(const Sweep &sweep);
    void setNetworks(const QList<BssInfo> &networks);
    // Brings the table and the description up to date. Not done for every
    // sweep: nobody can read that fast.
    void refreshTable();

private:
    SweepGraph *m_graph;
    QTreeWidget *m_table;
    QList<BssInfo> m_networks;
    Band m_band = Band::Band24;
};
