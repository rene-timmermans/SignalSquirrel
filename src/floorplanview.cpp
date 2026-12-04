// SPDX-License-Identifier: GPL-3.0-or-later
#include "floorplanview.h"

#include <KLocalizedString>

#include <QContextMenuEvent>
#include <QGraphicsEllipseItem>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QIcon>
#include <QMenu>
#include <QWheelEvent>

using namespace Qt::StringLiterals;

namespace
{
constexpr int MarkerRadius = 7;
constexpr int MarkerIdRole = 0;
}

FloorPlanView::FloorPlanView(QWidget *parent)
    : QGraphicsView(parent)
    , m_scene(new QGraphicsScene(this))
    , m_plan(new QGraphicsPixmapItem)
    , m_heatmap(new QGraphicsPixmapItem)
{
    setScene(m_scene);
    m_scene->addItem(m_plan);
    m_scene->addItem(m_heatmap);
    m_plan->setTransformationMode(Qt::SmoothTransformation);
    m_heatmap->setTransformationMode(Qt::SmoothTransformation);
    m_heatmap->setZValue(1);
    m_heatmap->setOpacity(0.6);

    setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setDragMode(QGraphicsView::ScrollHandDrag);
    setFrameShape(QFrame::NoFrame);
    updateCursor();
}

void FloorPlanView::setFloorPlan(const QImage &image)
{
    m_plan->setPixmap(QPixmap::fromImage(image));
    m_heatmap->setPixmap({});
    m_scene->setSceneRect(QRectF(QPointF(0, 0), image.size()));
    m_fitOnResize = true;
    zoomToFit();
}

void FloorPlanView::setHeatmap(const QImage &image)
{
    m_heatmap->setPixmap(QPixmap::fromImage(image));
}

void FloorPlanView::setHeatmapOpacity(qreal opacity)
{
    m_heatmap->setOpacity(opacity);
}

void FloorPlanView::setMarkers(const QList<PointMarker> &markers)
{
    m_markers = markers;
    qDeleteAll(m_markerItems);
    m_markerItems.clear();

    const QPalette pal = palette();
    for (const auto &m : markers) {
        auto *dot = new QGraphicsEllipseItem(-MarkerRadius, -MarkerRadius, 2 * MarkerRadius, 2 * MarkerRadius);
        dot->setPos(m.pos);
        dot->setFlag(QGraphicsItem::ItemIgnoresTransformations);
        dot->setZValue(2);
        dot->setData(MarkerIdRole, m.id);
        const bool selected = m.id == m_selected;
        QPen pen(selected ? pal.color(QPalette::Highlight) : QColor(0x23, 0x26, 0x29), selected ? 3 : 1.5);
        if (m.pending) {
            pen.setStyle(Qt::DashLine);
            pen.setColor(pal.color(QPalette::Highlight));
        }
        dot->setPen(pen);
        dot->setBrush(m.pending ? QColor(255, 255, 255, 160) : m.color);
        dot->setToolTip(m.label.isEmpty() ? i18n("Measurement point %1", m.id) : i18n("Point %1: %2", m.id, m.label));

        if (!m.label.isEmpty()) {
            auto *text = new QGraphicsSimpleTextItem(m.label, dot);
            QFont f = font();
            f.setPointSizeF(f.pointSizeF() * 0.85);
            f.setBold(true);
            text->setFont(f);
            text->setBrush(QColor(0x23, 0x26, 0x29));
            text->setPen(QPen(QColor(255, 255, 255, 220), 2.5));
            text->setFlag(QGraphicsItem::ItemIgnoresTransformations, false);
            const QRectF br = text->boundingRect();
            text->setPos(-br.width() / 2, MarkerRadius + 1);
            // Draw the halo underneath the glyphs.
            auto *fill = new QGraphicsSimpleTextItem(m.label, dot);
            fill->setFont(f);
            fill->setBrush(QColor(0x23, 0x26, 0x29));
            fill->setPos(text->pos());
        }
        m_scene->addItem(dot);
        m_markerItems << dot;
    }
}

void FloorPlanView::setSelectedPoint(int id)
{
    if (m_selected != id) {
        m_selected = id;
        setMarkers(m_markers);
    }
}

void FloorPlanView::setMeasureMode(bool enabled)
{
    m_measureMode = enabled;
    setDragMode(enabled ? QGraphicsView::NoDrag : QGraphicsView::ScrollHandDrag);
    updateCursor();
}

bool FloorPlanView::measureMode() const
{
    return m_measureMode;
}

void FloorPlanView::updateCursor()
{
    viewport()->setCursor(m_measureMode ? Qt::CrossCursor : Qt::OpenHandCursor);
}

void FloorPlanView::applyZoom(qreal factor)
{
    const qreal current = transform().m11();
    // A very large plan fits below 5 %; zooming in from there must not jump.
    qreal minimum = 0.05;
    const QRectF rect = m_scene->sceneRect();
    if (!rect.isEmpty()) {
        minimum = std::min(minimum, std::min(viewport()->width() / rect.width(), viewport()->height() / rect.height()));
    }
    const qreal target = std::clamp(current * factor, std::min(minimum, current), 16.0);
    scale(target / current, target / current);
    m_fitOnResize = false;
    Q_EMIT zoomChanged(target);
}

void FloorPlanView::zoomIn()
{
    applyZoom(1.25);
}

void FloorPlanView::zoomOut()
{
    applyZoom(0.8);
}

void FloorPlanView::zoomToFit()
{
    if (m_scene->sceneRect().isEmpty()) {
        return;
    }
    fitInView(m_scene->sceneRect(), Qt::KeepAspectRatio);
    m_fitOnResize = true;
    Q_EMIT zoomChanged(transform().m11());
}

void FloorPlanView::zoomActualSize()
{
    resetTransform();
    m_fitOnResize = false;
    Q_EMIT zoomChanged(1.0);
}

QImage FloorPlanView::renderComposite()
{
    const QRectF rect = m_scene->sceneRect();
    QImage image(rect.size().toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.drawPixmap(0, 0, m_plan->pixmap());
    p.setOpacity(m_heatmap->opacity());
    p.drawPixmap(0, 0, m_heatmap->pixmap());
    p.setOpacity(1.0);
    QFont f = font();
    f.setBold(true);
    p.setFont(f);
    for (const auto &m : std::as_const(m_markers)) {
        if (m.pending) {
            // A measurement in progress is not part of the result.
            continue;
        }
        p.setPen(QPen(QColor(0x23, 0x26, 0x29), 1.5));
        p.setBrush(m.color);
        p.drawEllipse(m.pos, MarkerRadius, MarkerRadius);
        if (!m.label.isEmpty()) {
            const QRectF br = p.fontMetrics().boundingRect(m.label);
            const QPointF at(m.pos.x() - br.width() / 2, m.pos.y() + MarkerRadius + br.height());
            QPainterPath path;
            path.addText(at, f, m.label);
            p.strokePath(path, QPen(Qt::white, 3));
            p.fillPath(path, QColor(0x23, 0x26, 0x29));
        }
    }
    return image;
}

int FloorPlanView::markerAt(const QPoint &viewPos) const
{
    const auto list = items(viewPos);
    for (auto *item : list) {
        QGraphicsItem *top = item;
        while (top->parentItem()) {
            top = top->parentItem();
        }
        const QVariant id = top->data(MarkerIdRole);
        if (id.isValid()) {
            return id.toInt();
        }
    }
    return -1;
}

void FloorPlanView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        const int id = markerAt(event->pos());
        if (id >= 0) {
            Q_EMIT pointActivated(id);
            event->accept();
            return;
        }
        if (m_measureMode && !m_plan->pixmap().isNull()) {
            const QPointF pos = mapToScene(event->pos());
            if (m_scene->sceneRect().contains(pos)) {
                Q_EMIT measureRequested(pos);
            }
            event->accept();
            return;
        }
    }
    QGraphicsView::mousePressEvent(event);
}

void FloorPlanView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y();
        if (delta != 0) {
            applyZoom(std::pow(1.0015, delta));
        }
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

void FloorPlanView::contextMenuEvent(QContextMenuEvent *event)
{
    const int id = markerAt(event->pos());
    if (id < 0) {
        QGraphicsView::contextMenuEvent(event);
        return;
    }
    QMenu menu(this);
    menu.addAction(QIcon::fromTheme(u"edit-delete"_s), i18nc("@action:inmenu", "Delete Measurement Point %1", id), this, [this, id] {
        Q_EMIT deletePointRequested(id);
    });
    menu.exec(event->globalPos());
}

void FloorPlanView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    if (m_fitOnResize) {
        zoomToFit();
    }
}

void FloorPlanView::drawBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, palette().color(QPalette::Base));
}
