// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QGraphicsView>

class QGraphicsPixmapItem;

struct PointMarker {
    int id = 0;
    QPointF pos;
    QString label;
    QColor color;
    bool pending = false;
};

class FloorPlanView : public QGraphicsView
{
    Q_OBJECT
public:
    explicit FloorPlanView(QWidget *parent = nullptr);

    void setFloorPlan(const QImage &image);
    void setHeatmap(const QImage &image);
    void setHeatmapOpacity(qreal opacity);
    void setMarkers(const QList<PointMarker> &markers);
    void setSelectedPoint(int id);

    void setMeasureMode(bool enabled);
    bool measureMode() const;

    void zoomIn();
    void zoomOut();
    void zoomToFit();
    void zoomActualSize();

    // Floor plan with heatmap and markers, at plan resolution.
    QImage renderComposite();

Q_SIGNALS:
    void measureRequested(const QPointF &pos);
    void pointActivated(int id);
    void deletePointRequested(int id);
    void zoomChanged(qreal factor);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;

private:
    int markerAt(const QPoint &viewPos) const;
    void applyZoom(qreal factor);
    void updateCursor();

    QGraphicsScene *m_scene;
    QGraphicsPixmapItem *m_plan;
    QGraphicsPixmapItem *m_heatmap;
    QList<QGraphicsItem *> m_markerItems;
    bool m_measureMode = false;
    bool m_fitOnResize = true;
    int m_selected = -1;
    QList<PointMarker> m_markers;
};
