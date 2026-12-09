// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "channelplan.h"

#include <QHash>
#include <QPainterPath>
#include <QWidget>

// Spectrum style view: every BSS is a shape over the frequencies it occupies,
// as high as its signal. Recommended free channels are marked on the axis.
class QPainter;

class ChannelGraph : public QWidget
{
    Q_OBJECT
public:
    explicit ChannelGraph(QWidget *parent = nullptr);

    void setNetworks(const QList<BssInfo> &networks);
    void setBand(Band band);
    Band band() const;
    void setShowHidden(bool show);
    void setRecommendations(const QList<ChannelPlan::Candidate> &best);
    void setHighlightedSsid(const QString &ssid);

    // Colour used for an SSID in the current view; shared with the highlight legend.
    QColor colorForSsid(const QString &ssid) const;
    // The qualitative palette behind it, also used by the time graph.
    static QColor seriesColor(int index);
    // Between channels 64 and 100 there is no Wi-Fi in 5 GHz.
    static constexpr int GapLowMhz = 5350;
    static constexpr int GapHighMhz = 5470;
    static QString gapExplanation();

    // What a screen reader says: networks per channel, strongest first, and
    // the recommended channels.
    QString accessibleSummary() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    struct Shape {
        BssInfo bss;
        QPainterPath path;
        QRectF labelRect;
        bool showLabel = true;
    };
    QRectF plotRect() const;
    double xFor(double mhz, const QRectF &plot) const;
    QRectF gapRect(const QRectF &plot) const;
    void paintGap(QPainter &p, const QRectF &plot) const;
    double yFor(double dbm, const QRectF &plot) const;
    void rebuild();
    void updateAccessible();

    QList<BssInfo> m_networks;
    QList<Shape> m_shapes;
    QList<ChannelPlan::Candidate> m_best;
    Band m_band = Band::Band24;
    bool m_showHidden = true;
    QString m_highlight;
    QHash<QString, int> m_colorIndex;
};
