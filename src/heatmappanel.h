// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "heatmap.h"

#include <QWidget>

class QComboBox;
class QSlider;
class QCheckBox;
class QLabel;
class Survey;

// Dock contents: what the heatmap shows and how.
class HeatmapPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HeatmapPanel(const Survey *survey, QWidget *parent = nullptr);

    Heatmap::Settings settings() const;
    qreal opacity() const;
    bool showValues() const;
    double coverageThreshold() const;
    // One line describing what is shown (metric, network, band), for exports.
    QString caption() const;

    // Refreshes the SSID / BSSID lists from the survey catalogue.
    void refreshNetworks();
    void selectSsid(const QString &ssid);
    void selectBssid(const QString &bssid);

Q_SIGNALS:
    void settingsChanged();
    void opacityChanged(qreal opacity);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    static constexpr int LegendMinWidth = 120;
    void updateVisibility();
    void updateLegend();

    const Survey *m_survey;
    QComboBox *m_metric;
    QComboBox *m_network;
    QComboBox *m_band;
    QSlider *m_opacity;
    QSlider *m_radius;
    QComboBox *m_threshold;
    QCheckBox *m_values;
    QLabel *m_networkLabel;
    QLabel *m_legend;
};
