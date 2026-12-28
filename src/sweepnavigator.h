// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QWidget>

class SweepGraph;

// Everything measured in the last hour, small, with the period of the graph
// marked in it. Dragging the mark looks back while measuring goes on.
class SweepNavigator : public QWidget
{
    Q_OBJECT
public:
    explicit SweepNavigator(SweepGraph *graph, QWidget *parent = nullptr);

    // How much time the height stands for.
    qint64 range() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QRectF plot() const;
    // Moves the period by a part of its length; positive is back in time.
    void moveBy(double spans);

    SweepGraph *m_graph;
};
