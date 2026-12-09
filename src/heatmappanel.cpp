// SPDX-License-Identifier: GPL-3.0-or-later
#include "heatmappanel.h"
#include "survey.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QLabel>
#include <QSlider>
#include <QVBoxLayout>

#include <tuple>

using namespace Qt::StringLiterals;

HeatmapPanel::HeatmapPanel(const Survey *survey, QWidget *parent)
    : QWidget(parent)
    , m_survey(survey)
    , m_metric(new QComboBox(this))
    , m_network(new QComboBox(this))
    , m_band(new QComboBox(this))
    , m_opacity(new QSlider(Qt::Horizontal, this))
    , m_radius(new QSlider(Qt::Horizontal, this))
    , m_threshold(new QComboBox(this))
    , m_values(new QCheckBox(i18nc("@option:check", "Show values at points"), this))
    , m_networkLabel(new QLabel(this))
    , m_legend(new QLabel(this))
{
    m_metric->addItem(i18nc("@item:inlistbox heatmap metric", "Signal strength (best AP)"), int(Heatmap::Metric::StrongestSignal));
    m_metric->addItem(i18nc("@item:inlistbox heatmap metric", "Roaming candidate (2nd best AP)"), int(Heatmap::Metric::SecondSignal));
    m_metric->addItem(i18nc("@item:inlistbox heatmap metric", "AP overlap (count above threshold)"), int(Heatmap::Metric::ApOverlap));
    m_metric->addItem(i18nc("@item:inlistbox heatmap metric", "Single access point (BSSID)"), int(Heatmap::Metric::BssidSignal));
    m_metric->addItem(i18nc("@item:inlistbox heatmap metric", "Associated link"), int(Heatmap::Metric::LinkSignal));

    m_band->addItem(i18nc("@item:inlistbox band", "All bands"), int(Heatmap::BandFilter::All));
    m_band->addItem(u"2.4 GHz"_s, int(Heatmap::BandFilter::Band24));
    m_band->addItem(u"5 GHz"_s, int(Heatmap::BandFilter::Band5));
    m_band->addItem(u"6 GHz"_s, int(Heatmap::BandFilter::Band6));

    for (int dbm : {-65, -67, -70, -72, -75}) {
        m_threshold->addItem(i18nc("@item:inlistbox signal", "%1 dBm", dbm), dbm);
    }
    m_threshold->setCurrentIndex(1);
    m_threshold->setToolTip(i18n("Minimum signal for voice-grade coverage and for counting an access point as overlapping"));

    m_opacity->setRange(10, 100);
    m_opacity->setValue(60);
    m_radius->setRange(5, 50);
    m_radius->setValue(18);
    m_radius->setToolTip(i18n("How far each measurement is extrapolated, relative to the floor plan size"));
    m_values->setChecked(true);
    // The lists may get narrower than their longest entry, so the dock can
    // be made narrow; the opened list still shows every entry in full.
    for (QComboBox *box : {m_metric, m_network, m_band, m_threshold}) {
        box->setMinimumContentsLength(8);
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    }
    m_legend->setAlignment(Qt::AlignCenter);
    // The legend is drawn as wide as the panel. Its picture must not set the
    // panel's minimum width, or the panel could grow but never shrink again.
    m_legend->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_legend->setMinimumWidth(LegendMinWidth);

    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->addRow(i18nc("@label:listbox", "Show:"), m_metric);
    form->addRow(m_networkLabel, m_network);
    form->addRow(i18nc("@label:listbox", "Band:"), m_band);
    form->addRow(i18nc("@label:listbox", "Threshold:"), m_threshold);
    form->addRow(i18nc("@label:slider", "Opacity:"), m_opacity);
    form->addRow(i18nc("@label:slider", "Spread:"), m_radius);
    form->addRow(QString(), m_values);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addSpacing(6);
    layout->addWidget(m_legend);
    layout->addStretch();

    auto emitChanged = [this] {
        updateVisibility();
        updateLegend();
        Q_EMIT settingsChanged();
    };
    connect(m_metric, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_network, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_band, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_threshold, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_radius, &QSlider::valueChanged, this, emitChanged);
    connect(m_values, &QCheckBox::toggled, this, emitChanged);
    connect(m_opacity, &QSlider::valueChanged, this, [this](int v) {
        Q_EMIT opacityChanged(v / 100.0);
    });

    updateVisibility();
    updateLegend();
}

Heatmap::Settings HeatmapPanel::settings() const
{
    Heatmap::Settings s;
    s.metric = Heatmap::Metric(m_metric->currentData().toInt());
    if (s.metric == Heatmap::Metric::BssidSignal) {
        s.bssid = m_network->currentData().toString();
    } else {
        s.ssid = m_network->currentData().toString();
    }
    s.band = Heatmap::BandFilter(m_band->currentData().toInt());
    s.overlapThresholdDbm = m_threshold->currentData().toInt();
    s.radiusFraction = m_radius->value() / 100.0;
    return s;
}

qreal HeatmapPanel::opacity() const
{
    return m_opacity->value() / 100.0;
}

bool HeatmapPanel::showValues() const
{
    return m_values->isChecked();
}

double HeatmapPanel::coverageThreshold() const
{
    return m_threshold->currentData().toInt();
}

QString HeatmapPanel::caption() const
{
    QStringList parts{m_metric->currentText()};
    if (m_network->isEnabled() && !m_network->currentText().isEmpty()) {
        parts << m_network->currentText();
    }
    parts << m_band->currentText();
    return parts.join(u" · "_s);
}

void HeatmapPanel::refreshNetworks()
{
    const auto metric = Heatmap::Metric(m_metric->currentData().toInt());
    const QString current = m_network->currentData().toString();
    const QSignalBlocker blocker(m_network);
    m_network->clear();

    if (metric == Heatmap::Metric::BssidSignal) {
        QList<BssInfo> list = m_survey->catalogue().values();
        std::sort(list.begin(), list.end(), [](const BssInfo &a, const BssInfo &b) {
            const int byName = a.ssid.compare(b.ssid, Qt::CaseInsensitive);
            if (byName != 0) {
                return byName < 0;
            }
            return std::tie(a.ssid, a.bssid) < std::tie(b.ssid, b.bssid);
        });
        for (const auto &b : std::as_const(list)) {
            m_network->addItem(u"%1 — %2 (ch %3)"_s.arg(b.ssid.isEmpty() ? i18n("(hidden)") : b.ssid, b.bssid, QString::number(b.channel)), b.bssid);
        }
    } else {
        m_network->addItem(i18nc("@item:inlistbox", "All networks"), QString());
        const auto ssids = m_survey->ssids();
        for (const auto &ssid : ssids) {
            m_network->addItem(ssid, ssid);
        }
    }
    const int idx = m_network->findData(current);
    m_network->setCurrentIndex(idx >= 0 ? idx : 0);
}

void HeatmapPanel::selectSsid(const QString &ssid)
{
    const int idx = m_network->findData(ssid);
    if (idx >= 0) {
        m_network->setCurrentIndex(idx);
    }
}

void HeatmapPanel::selectBssid(const QString &bssid)
{
    m_metric->setCurrentIndex(m_metric->findData(int(Heatmap::Metric::BssidSignal)));
    const int idx = m_network->findData(bssid);
    if (idx >= 0) {
        m_network->setCurrentIndex(idx);
    }
}

void HeatmapPanel::updateVisibility()
{
    const auto metric = Heatmap::Metric(m_metric->currentData().toInt());
    const bool bssidMode = metric == Heatmap::Metric::BssidSignal;
    const bool wasBssid = m_networkLabel->property("bssidMode").toBool();
    m_networkLabel->setText(bssidMode ? i18nc("@label:listbox", "Access point:") : i18nc("@label:listbox", "Network:"));
    m_networkLabel->setProperty("bssidMode", bssidMode);
    m_network->setEnabled(metric != Heatmap::Metric::LinkSignal);
    if (bssidMode != wasBssid || m_network->count() == 0) {
        refreshNetworks();
    }
}

void HeatmapPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateLegend();
}

void HeatmapPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        updateLegend();
    }
}

void HeatmapPanel::updateLegend()
{
    const auto metric = Heatmap::Metric(m_metric->currentData().toInt());
    const QImage img = Heatmap::legend(metric,
                                       QSize(std::max(LegendMinWidth, width() - 24), QFontMetrics(font()).height() + 18),
                                       font(),
                                       palette().color(QPalette::WindowText));
    m_legend->setPixmap(QPixmap::fromImage(img));
}
