// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class SweepGraph;

// How much of the time every frequency reaches a threshold, in the period and
// on the axis of the graph above it.
class UtilizationGraph : public QWidget
{
    Q_OBJECT
public:
    explicit UtilizationGraph(SweepGraph *graph, QWidget *parent = nullptr);

    void setThreshold(int dbm);
    int threshold() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QRectF plot() const;

    SweepGraph *m_graph;
    int m_threshold;
};
