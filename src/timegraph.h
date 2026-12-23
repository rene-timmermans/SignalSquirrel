// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "signalhistory.h"

#include <QHash>
#include <QTimer>
#include <QWidget>

// Signal of every access point in one band over time, one line per BSS.
// Lines of the same SSID share a colour and differ in dash pattern; the
// current connection is drawn thicker. Click a legend entry to highlight it,
// or step through the lines with the arrow keys (Escape removes the highlight).
class TimeGraph : public QWidget
{
    Q_OBJECT
public:
    explicit TimeGraph(const SignalHistory *history, QWidget *parent = nullptr);

    // Most lines drawn; the strongest are kept, plus the connection and the
    // highlighted line. The rest is counted in the legend as "and N more".
    static constexpr int MaxLines = 48;

    void setBand(Band band);
    void setWindowSeconds(int seconds);
    void setShowHidden(bool show);
    // While paused the time axis stands still; samples keep being recorded.
    void setPaused(bool paused);
    bool isPaused() const;
    // Call after the history changed.
    void refresh();

    QString highlightedBssid() const;
    void setHighlightedBssid(const QString &bssid);
    // BSSIDs drawn in the current view, in legend order. Only kept up to date
    // while the graph is visible.
    QStringList visibleBssids() const;
    // What a screen reader says about the graph: the number of lines, the
    // strongest access point and the highlighted one.
    QString accessibleSummary() const;
    // The time at the right edge: now, or when the graph was paused.
    qint64 now() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct Line {
        SignalHistory::Series series;
        QColor color;
        Qt::PenStyle style = Qt::SolidLine;
        QString label;
    };
    QRectF plotRect() const;
    void rebuild();
    void layoutLegend();
    void updateAccessible();

    const SignalHistory *m_history;
    QList<Line> m_lines;
    int m_notDrawn = 0; // series in the window beyond MaxLines
    QList<QRectF> m_legendRects; // parallel to m_lines, empty rect when not shown
    QRectF m_legendFrame;
    Band m_band = Band::Band24;
    int m_windowSeconds = 300;
    bool m_showHidden = true;
    qint64 m_pausedAt = 0;
    QString m_highlight;
    QTimer m_tick;
};
