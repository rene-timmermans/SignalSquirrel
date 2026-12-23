// SPDX-License-Identifier: GPL-3.0-or-later
#include "spectrumview.h"
#include "channelaxis.h"
#include "flowlayout.h"
#include "numberitem.h"
#include "sweepview.h"

#include <KLocalizedString>

#include <QCheckBox>
#include <QComboBox>
#include <QHelpEvent>
#include <QLabel>
#include <QPainter>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
const QColor WifiColor(0x3d, 0xae, 0xe9);
const QColor OtherColor(0xf6, 0x74, 0x00);
const QColor BusyColor(0x1a, 0xbc, 0x9c);
constexpr double RowHeight = 5;

QString percentText(double value)
{
    return value < 0 ? u"–"_s : i18nc("@item percentage", "%1%", boundedRound(value));
}

}

// ---------------------------------------------------------------------------

SpectrumGraph::SpectrumGraph(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setAccessibleName(i18nc("@info:accessible", "Load per channel"));
    setAccessibleDescription(accessibleSummary());
}

void SpectrumGraph::setData(const QList<ChannelLoad> &channels, const QList<ChannelLoadHistory::Row> &rows, Band band)
{
    m_channels = channels;
    m_rows = rows;
    m_band = band;
    const QString text = accessibleSummary();
    if (accessibleDescription() != text) {
        setAccessibleDescription(text);
    }
    update();
}

QString SpectrumGraph::accessibleSummary() const
{
    QList<ChannelLoad> list;
    QStringList parts;
    for (const auto &c : m_channels) {
        if (c.load() >= 0) {
            list << c;
        }
    }
    if (list.isEmpty()) {
        parts << i18nc("@info:accessible", "No load known in this band.");
    }
    std::stable_sort(list.begin(), list.end(), [](const ChannelLoad &a, const ChannelLoad &b) {
        return a.load() > b.load();
    });
    for (qsizetype i = 0; i < std::min<qsizetype>(5, list.size()); ++i) {
        parts << i18nc("@info:accessible channel, load in percent", "Channel %1: %2% busy.", list.at(i).channel, boundedRound(list.at(i).load()));
    }
    for (const auto &c : m_channels) {
        if (const QStringList remarks = SpectrumView::remarks(c); !remarks.isEmpty()) {
            parts << i18nc("@info:accessible channel, remarks", "Channel %1: %2", c.channel, remarks.join(u' '));
        }
    }
    return parts.join(u' ');
}

QSize SpectrumGraph::sizeHint() const
{
    return {900, 420};
}

QSize SpectrumGraph::minimumSizeHint() const
{
    return {320, 240};
}

QRectF SpectrumGraph::barPlot() const
{
    const QFontMetrics fm(font());
    const double left = fm.horizontalAdvance(u"100%"_s) + 12;
    const double available = height() - fm.height() * 6.0;
    return QRectF(left, fm.height() * 2.0, width() - left - 12, available * 0.62);
}

QRectF SpectrumGraph::timePlot() const
{
    const QFontMetrics fm(font());
    const QRectF bars = barPlot();
    const double top = bars.bottom() + fm.height() * 2.8;
    return QRectF(bars.left(), top, bars.width(), height() - top - fm.height() * 0.6);
}

QRectF SpectrumGraph::column(int freqMhz, const QRectF &plot) const
{
    // Channels in 2.4 GHz lie 5 MHz apart, although each of them is 20 MHz wide.
    const double half = m_band == Band::Band24 ? 2.1 : 8.5;
    const double x0 = ChannelAxis::xFor(freqMhz - half, m_band, plot);
    return QRectF(x0, plot.top(), ChannelAxis::xFor(freqMhz + half, m_band, plot) - x0, plot.height());
}

void SpectrumGraph::paintBars(QPainter &p, const QRectF &plot) const
{
    const QFontMetrics fm(font());
    const QPalette pal = palette();
    QColor grid = pal.color(QPalette::Text);
    grid.setAlphaF(0.15f);
    QColor text = pal.color(QPalette::Text);
    text.setAlphaF(0.75f);

    // Legend: only what the picture contains.
    const auto any = [this](auto &&test) {
        return std::any_of(m_channels.cbegin(), m_channels.cend(), test);
    };
    double x = plot.left();
    const auto legend = [&](const QColor &color, bool hollow, const QString &label) {
        const QRectF box(x, fm.height() * 0.5, fm.height() * 0.8, fm.height() * 0.8);
        p.setPen(QPen(color, 1.5, hollow ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(hollow ? Qt::NoBrush : QBrush(color));
        p.drawRect(box);
        p.setPen(text);
        const double w = fm.horizontalAdvance(label);
        p.drawText(QRectF(box.right() + 5, fm.height() * 0.4, w + 4, fm.height()), Qt::AlignVCenter | Qt::AlignLeft, label);
        x = box.right() + w + 22;
    };
    if (any([](const ChannelLoad &c) {
            return c.wifi >= 0;
        })) {
        legend(WifiColor, false, i18nc("@label legend", "Wi-Fi"));
        legend(OtherColor, false, i18nc("@label legend", "Not decoded as Wi-Fi"));
    }
    if (any([](const ChannelLoad &c) {
            return c.measured() && c.wifi < 0;
        })) {
        legend(BusyColor, false, i18nc("@label legend", "Busy"));
    }
    if (any([](const ChannelLoad &c) {
            return !c.measured() && c.reported >= 0;
        })) {
        legend(WifiColor, true, i18nc("@label legend", "Reported by an access point"));
    }

    for (int percent = 0; percent <= 100; percent += 25) {
        const double y = plot.bottom() - plot.height() * percent / 100;
        p.setPen(QPen(grid, 1, percent == 0 ? Qt::SolidLine : Qt::DashLine));
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(text);
        p.drawText(QRectF(0, y - fm.height() / 2.0, plot.left() - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, percentText(percent));
    }

    for (const auto &c : m_channels) {
        if (c.load() < 0) {
            continue;
        }
        const QRectF col = column(c.freqMhz, plot);
        const auto part = [&](double from, double to) {
            return QRectF(col.left(), plot.bottom() - plot.height() * to / 100, col.width(), plot.height() * (to - from) / 100);
        };
        if (!c.measured()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(WifiColor, 1.5, Qt::DashLine));
            p.drawRect(part(0, c.reported));
        } else if (c.wifi >= 0) {
            p.fillRect(part(0, c.wifi), WifiColor);
            p.fillRect(part(c.wifi, c.busy), OtherColor);
        } else {
            p.fillRect(part(0, c.busy), BusyColor);
        }
        if (c.hints() != ChannelLoad::NoHint) {
            const double y = plot.bottom() - plot.height() * c.load() / 100;
            QFont bold = font();
            bold.setBold(true);
            p.setFont(bold);
            p.setPen(OtherColor);
            p.drawText(QRectF(col.center().x() - 10, std::max(plot.top(), y - fm.height()), 20, fm.height()), Qt::AlignCenter, u"!"_s);
            p.setFont(font());
        }
    }

    ChannelAxis::paint(p, m_band, plot, text);
}

void SpectrumGraph::paintHistory(QPainter &p, const QRectF &plot) const
{
    const QFontMetrics fm(font());
    QColor text = palette().color(QPalette::Text);
    text.setAlphaF(0.75f);
    p.setPen(text);
    p.drawText(QRectF(plot.left(), plot.top() - fm.height() * 1.15, plot.width(), fm.height()),
               Qt::AlignLeft | Qt::AlignVCenter,
               i18nc("@label above the lower part of the graph", "Over time, newest scan on top"));
    double y = plot.top();
    for (auto row = m_rows.crbegin(); row != m_rows.crend() && y + RowHeight <= plot.bottom() + 0.5; ++row) {
        bool drawn = false;
        for (auto it = row->load.cbegin(); it != row->load.cend(); ++it) {
            if (bandFromFrequency(it.key()) == m_band) {
                const QRectF col = column(it.key(), plot);
                p.fillRect(QRectF(col.left(), y, col.width(), RowHeight - 0.5), ChannelAxis::heat(it.value()));
                drawn = true;
            }
        }
        if (drawn) {
            y += RowHeight;
        }
    }
    QColor frame = palette().color(QPalette::Text);
    frame.setAlphaF(0.15f);
    p.setPen(frame);
    p.setBrush(Qt::NoBrush);
    p.drawRect(plot);
}

void SpectrumGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().color(QPalette::Base));
    const QRectF bars = barPlot();
    if (bars.width() < 50 || bars.height() < 40) {
        return;
    }
    const bool known = std::any_of(m_channels.cbegin(), m_channels.cend(), [](const ChannelLoad &c) {
        return c.load() >= 0;
    });
    paintBars(p, bars);
    if (const QRectF time = timePlot(); time.height() >= RowHeight) {
        paintHistory(p, time);
    }
    if (!known) {
        QColor text = palette().color(QPalette::Text);
        text.setAlphaF(0.75f);
        p.setPen(text);
        p.drawText(bars,
                   Qt::AlignCenter | Qt::TextWordWrap,
                   i18nc("@info:placeholder", "Neither the adapter nor an access point reports the load in this band."));
    }
}

bool SpectrumGraph::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip) {
        return QWidget::event(event);
    }
    const auto *help = static_cast<QHelpEvent *>(event);
    const QRectF bars = barPlot();
    // Bars can be narrow: the nearest channel within its own 20 MHz counts.
    const ChannelLoad *nearest = nullptr;
    double distance = std::max(4.0, ChannelAxis::xFor(m_band == Band::Band24 ? 2.5 : 10, m_band, bars) - ChannelAxis::xFor(0, m_band, bars));
    for (const auto &c : std::as_const(m_channels)) {
        const double d = std::abs(help->pos().x() - ChannelAxis::xFor(c.freqMhz, m_band, bars));
        if (d <= distance) {
            distance = d;
            nearest = &c;
        }
    }
    if (!nearest || help->pos().y() < bars.top() || help->pos().y() > bars.bottom()) {
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    QStringList lines{i18nc("@info:tooltip channel, frequency", "<b>Channel %1</b> (%2 MHz)", nearest->channel, QString::number(nearest->freqMhz))};
    if (nearest->measured()) {
        lines << i18nc("@info:tooltip", "Busy: %1", percentText(nearest->busy));
        if (nearest->wifi >= 0) {
            lines << i18nc("@info:tooltip", "Wi-Fi: %1, not decoded as Wi-Fi: %2", percentText(nearest->wifi), percentText(nearest->other));
        }
    }
    if (nearest->reported >= 0) {
        lines << i18nc("@info:tooltip", "Reported by an access point: %1", percentText(nearest->reported));
    }
    if (!std::isnan(nearest->noiseDbm)) {
        lines << i18nc("@info:tooltip", "Noise floor: %1 dBm", boundedRound(nearest->noiseDbm));
    }
    lines << i18ncp("@info:tooltip", "%1 network", "%1 networks", nearest->networks);
    lines << SpectrumView::remarks(*nearest);
    QToolTip::showText(help->globalPos(), lines.join(u"<br/>"_s), this);
    return true;
}

// ---------------------------------------------------------------------------

SpectrumView::SpectrumView(const AnalyzerBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(6, 6, 6, 6);
    auto *choices = new FlowLayout(nullptr, 12);
    m_sourceBox = new QComboBox(this);
    m_sourceBox->setObjectName(u"spectrumSourceBox"_s);
    m_sourceBox->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_sourceBox->addItem(i18nc("@item:inlistbox source of the measurements", "Wi-Fi adapter"));
    m_sourceBox->setToolTip(i18n("Where the measurements come from. A Wi-Spy spectrum analyser appears here when you plug it in."));
    auto *sourceLabel = new QLabel(i18nc("@label:listbox", "Source:"), this);
    sourceLabel->setBuddy(m_sourceBox);
    choices->addGroup({sourceLabel, m_sourceBox});
    m_band = new QComboBox(this);
    m_band->setObjectName(u"spectrumBand"_s);
    m_band->addItem(u"2.4 GHz"_s, int(Band::Band24));
    m_band->addItem(u"5 GHz"_s, int(Band::Band5));
    m_band->addItem(u"6 GHz"_s, int(Band::Band6));
    auto *label = new QLabel(i18nc("@label:listbox", "Band:"), this);
    label->setBuddy(m_band);
    choices->addGroup({label, m_band});
    m_networksShown = new QCheckBox(i18nc("@option:check", "Show networks"), this);
    m_networksShown->setObjectName(u"spectrumNetworks"_s);
    m_networksShown->setChecked(true);
    choices->addWidget(m_networksShown);
    auto *explain = new QToolButton(this);
    explain->setObjectName(u"spectrumHelp"_s);
    explain->setIcon(QIcon::fromTheme(u"help-contextual"_s));
    explain->setText(i18nc("@action:button", "What does this show?"));
    explain->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    choices->addWidget(explain);
    m_pause = new QToolButton(this);
    m_pause->setObjectName(u"spectrumPause"_s);
    m_pause->setCheckable(true);
    m_pause->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_pause->setIcon(QIcon::fromTheme(u"media-playback-pause"_s));
    m_pause->setText(i18nc("@action:button", "Pause"));
    m_pause->setToolTip(
        i18n("Stop scanning and freeze the page. While it is shown and not paused, SignalSquirrel keeps scanning; each scan briefly takes the "
             "adapter off its channel."));
    auto *clearButton = new QToolButton(this);
    clearButton->setObjectName(u"spectrumClear"_s);
    clearButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    clearButton->setIcon(QIcon::fromTheme(u"edit-clear-history"_s));
    clearButton->setText(i18nc("@action:button", "Clear"));
    row->addLayout(choices, 1);
    row->addWidget(m_pause, 0, Qt::AlignTop);
    row->addWidget(clearButton, 0, Qt::AlignTop);
    layout->addLayout(row);

    m_source = new QLabel(this);
    m_source->setObjectName(u"spectrumSource"_s);
    m_source->setWordWrap(true);
    m_source->setContentsMargins(8, 0, 8, 6);
    layout->addWidget(m_source);

    m_stack = new QStackedWidget(this);
    auto *split = new QSplitter(Qt::Vertical, m_stack);
    m_graph = new SpectrumGraph(split);
    m_table = new QTreeWidget(split);
    m_table->setObjectName(u"spectrumTable"_s);
    m_table->setAccessibleName(i18nc("@info:accessible", "Load per channel, as a table"));
    m_table->setRootIsDecorated(false);
    m_table->setAlternatingRowColors(true);
    m_table->setUniformRowHeights(true);
    m_table->setHeaderLabels({i18nc("@title:column", "Channel"),
                              i18nc("@title:column", "Load"),
                              i18nc("@title:column", "Wi-Fi"),
                              i18nc("@title:column part of the load", "Not Decoded"),
                              i18nc("@title:column", "Noise Floor"),
                              i18nc("@title:column", "Networks"),
                              i18nc("@title:column", "Remarks")});
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ChannelColumn, Qt::AscendingOrder);
    split->addWidget(m_graph);
    split->addWidget(m_table);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    m_stack->addWidget(split);
    m_sweeps = new SweepView(m_stack);
    m_stack->addWidget(m_sweeps);
    layout->addWidget(m_stack, 1);

    m_deviceTimer = new QTimer(this);
    m_deviceTimer->setObjectName(u"spectrumDevices"_s);
    m_deviceTimer->setInterval(2000);
    connect(m_deviceTimer, &QTimer::timeout, this, &SpectrumView::refreshDevices);
    m_tableTimer = new QTimer(this);
    m_tableTimer->setInterval(1000);
    connect(m_tableTimer, &QTimer::timeout, m_sweeps, &SweepView::refreshTable);
    connect(m_sourceBox, &QComboBox::activated, this, [this] {
        m_sourceChosen = true;
        m_error.clear(); // choosing it again tries again
        refresh();
    });
    connect(m_networksShown, &QCheckBox::toggled, m_sweeps->graph(), &SweepGraph::setNetworksShown);
    connect(clearButton, &QToolButton::clicked, this, [this] {
        m_history.clear();
        m_sweeps->clear();
        refresh();
    });

    connect(m_band, &QComboBox::activated, this, [this] {
        m_bandChosen = true;
        m_error.clear();
        refresh();
    });
    connect(m_pause, &QToolButton::toggled, this, [this](bool paused) {
        m_pause->setIcon(QIcon::fromTheme(paused ? u"media-playback-start"_s : u"media-playback-pause"_s));
        m_pause->setText(paused ? i18nc("@action:button", "Resume") : i18nc("@action:button", "Pause"));
        m_error.clear();
        refresh();
        Q_EMIT pausedChanged(paused);
    });
    connect(explain, &QToolButton::clicked, this, &SpectrumView::explanationRequested);
    refresh();
}

SpectrumView::~SpectrumView()
{
    stopReader();
}

void SpectrumView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_deviceTimer->start();
    refreshDevices();
    refresh();
}

void SpectrumView::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_deviceTimer->stop();
    stopReader();
}

void SpectrumView::refreshDevices()
{
    const auto devices = m_backend.devices ? m_backend.devices() : QList<WiSpy::Device>{};
    if (devices == m_devices) {
        return;
    }
    const WiSpy::Device before = selectedDevice();
    m_devices = devices;
    while (m_sourceBox->count() > 1) {
        m_sourceBox->removeItem(1);
    }
    for (const auto &d : devices) {
        m_sourceBox->addItem(WiSpy::nameOf(d));
    }
    qsizetype index = before.path.isEmpty() ? -1 : devices.indexOf(before);
    if (!before.path.isEmpty() && index < 0) {
        m_sourceChosen = false; // unplugged; use it when it comes back
    }
    if (index < 0 && !m_sourceChosen && !devices.isEmpty()) {
        // Whoever plugs in an analyser wants to see it.
        index = 0;
        for (qsizetype i = 0; i < devices.size(); ++i) {
            if (!WiSpy::bandsOf(devices.at(i)).isEmpty()) {
                index = i;
                break;
            }
        }
    }
    m_sourceBox->setCurrentIndex(int(index) + 1);
    m_error.clear();
    refresh();
}

WiSpy::Device SpectrumView::selectedDevice() const
{
    return m_devices.value(m_sourceBox->currentIndex() - 1);
}

void SpectrumView::stopReader()
{
    m_tableTimer->stop();
    if (m_reader) {
        m_reader->disconnect(this);
        m_reader->stop();
        m_reader->deleteLater();
        m_reader = nullptr;
    }
}

void SpectrumView::updateReader(Band band)
{
    const WiSpy::Device device = selectedDevice();
    const bool wanted = !device.path.isEmpty() && WiSpy::bandsOf(device).contains(band) && isVisible() && !isPaused() && m_error.isEmpty();
    if (m_reader && (!wanted || device != m_readerDevice || band != m_readerBand)) {
        stopReader();
    }
    if (!wanted || m_reader) {
        return;
    }
    m_readerDevice = device;
    m_readerBand = band;
    m_reader = new AnalyzerReader(m_backend, device, band, this);
    connect(m_reader, &AnalyzerReader::sweepReady, m_sweeps, &SweepView::add);
    connect(m_reader, &AnalyzerReader::failed, this, [this](const QString &message) {
        m_error = message;
        refresh();
    });
    m_reader->start();
    m_tableTimer->start();
}

bool SpectrumView::isPaused() const
{
    return m_pause->isChecked();
}

void SpectrumView::clear()
{
    m_history.clear();
    m_connectedBand = Band::Unknown;
    refresh();
}

void SpectrumView::addScan(const QList<ChannelSurvey> &surveys, const QList<BssInfo> &networks, qint64 timeMs)
{
    if (isPaused()) {
        return;
    }
    m_history.add(surveys, networks, timeMs);
    m_sweeps->setNetworks(networks);
    for (const auto &b : networks) {
        if (b.associated) {
            m_connectedBand = b.band();
        }
    }
    refresh();
}

QStringList SpectrumView::remarks(const ChannelLoad &channel)
{
    QStringList result;
    const int hints = channel.hints();
    if (hints & ChannelLoad::HighNoise) {
        result << i18nc("@info remark on a channel", "High noise floor.");
    }
    if (hints & ChannelLoad::Unexplained) {
        result << i18nc("@info remark on a channel", "Much of the load is not Wi-Fi the adapter could decode: possible interference.");
    }
    if (hints & ChannelLoad::NoNetworks) {
        result << i18nc("@info remark on a channel", "Busy without a network in sight: possible interference.");
    }
    return result;
}

void SpectrumView::refreshAnalyzerText(const WiSpy::Device &device, Band band)
{
    const auto bands = WiSpy::bandsOf(device);
    const QString name = WiSpy::nameOf(device);
    QString text = i18nc("@info %1 is the name of the analyser", "Measured by the %1: every signal, Wi-Fi or not.", name);
    QString placeholder = isPaused() ? QString() : i18nc("@info:placeholder", "Waiting for the first measurement…");
    if (bands.isEmpty()) {
        text = i18nc("@info %1 is the name of the analyser", "The %1 is not supported.", name);
        placeholder = text;
    } else if (!bands.contains(band)) {
        text = i18nc("@info %1 is the name of the analyser", "The %1 does not measure this band. Choose another band.", name);
        placeholder = text;
    } else if (!m_error.isEmpty()) {
        text = m_error;
        placeholder = m_error;
    }
    m_source->setText(text);
    m_sweeps->graph()->setPlaceholder(placeholder);
}

void SpectrumView::refresh()
{
    // Start on the band of the current connection until the user picks one.
    if (!m_bandChosen && m_connectedBand != Band::Unknown) {
        m_band->setCurrentIndex(std::max(0, m_band->findData(int(m_connectedBand))));
    }
    const auto band = Band(m_band->currentData().toInt());
    const WiSpy::Device device = selectedDevice();
    m_stack->setCurrentIndex(device.path.isEmpty() ? 0 : 1);
    m_networksShown->setVisible(!device.path.isEmpty());
    updateReader(band);
    if (!device.path.isEmpty()) {
        m_sweeps->setBand(band);
        refreshAnalyzerText(device, band);
        return;
    }
    const auto channels = m_history.channels(band);
    m_graph->setData(channels, m_history.rows(), band);

    m_source->setText(m_history.hasMeasurements()
                          ? i18n("Measured by your Wi-Fi adapter. It shows that something uses a channel, not what it is.")
                          : i18n("This adapter does not measure the load of a channel. Shown is what access points report themselves, so interference that is "
                                 "not Wi-Fi stays invisible."));

    const QTreeWidgetItem *current = m_table->currentItem();
    const int selected = current ? current->data(ChannelColumn, Qt::UserRole).toInt() : 0;
    m_table->setSortingEnabled(false);
    m_table->clear();
    QTreeWidgetItem *reselect = nullptr;
    for (const auto &c : channels) {
        auto *item = new NumberItem(m_table);
        item->setNumber(ChannelColumn, c.inUse ? i18nc("@item channel the adapter is on", "%1 (connected)", c.channel) : QString::number(c.channel), c.channel);
        item->setTextAlignment(ChannelColumn, Qt::AlignLeft | Qt::AlignVCenter);
        item->setNumber(LoadColumn,
                        !c.measured() && c.reported >= 0 ? i18nc("@item load according to an access point", "%1% (access point)", c.reported)
                                                         : percentText(c.busy),
                        c.load());
        item->setNumber(WifiColumn, percentText(c.wifi), c.wifi);
        item->setNumber(OtherColumn, percentText(c.other), c.other);
        const bool noise = !std::isnan(c.noiseDbm);
        item->setNumber(NoiseColumn, noise ? i18nc("@item signal", "%1 dBm", boundedRound(c.noiseDbm)) : u"–"_s, noise ? c.noiseDbm : -1000);
        item->setNumber(NetworksColumn, QString::number(c.networks), c.networks);
        const QString remark = remarks(c).join(u' ');
        item->setText(RemarkColumn, remark);
        item->setToolTip(RemarkColumn, remark);
        if (!remark.isEmpty()) {
            item->setIcon(RemarkColumn, QIcon::fromTheme(u"data-warning"_s));
        }
        if (c.channel == selected) {
            reselect = item;
        }
    }
    m_table->setSortingEnabled(true);
    if (reselect) {
        m_table->setCurrentItem(reselect);
    }
    for (int i = 0; i < RemarkColumn; ++i) {
        m_table->resizeColumnToContents(i);
    }
}
