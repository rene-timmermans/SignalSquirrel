// SPDX-License-Identifier: GPL-3.0-or-later
#include "sweepview.h"
#include "flowlayout.h"
#include "numberitem.h"
#include "sweepnavigator.h"
#include "utilizationgraph.h"
#include "waterfall.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KMessageBox>
#include <KSharedConfig>

#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
QString shapesFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + u"/signal-shapes.json"_s;
}

enum NetworkColumn {
    NameColumn,
    NetworkChannelColumn,
    SignalColumn,
    BssidColumn
};

QString dbmText(double dbm)
{
    return i18nc("@item signal", "%1 dBm", boundedRound(dbm));
}
}

SweepView::SweepView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *split = new QSplitter(Qt::Vertical, this);
    auto *upper = new QSplitter(Qt::Horizontal, split);
    m_graph = new SweepGraph(upper);
    m_navigator = new SweepNavigator(m_graph, upper);
    upper->insertWidget(0, m_navigator);
    upper->setStretchFactor(0, 0);
    upper->setStretchFactor(1, 1);
    upper->setChildrenCollapsible(false);
    layout->addWidget(createChoices());
    auto *pages = new QTabWidget(split);
    pages->setObjectName(u"sweepPages"_s);
    pages->setDocumentMode(true);
    m_table = new QTreeWidget(pages);
    m_table->setObjectName(u"sweepTable"_s);
    m_table->setAccessibleName(i18nc("@info:accessible", "Spectrum per channel, as a table"));
    m_table->setRootIsDecorated(false);
    m_table->setAlternatingRowColors(true);
    m_table->setUniformRowHeights(true);
    m_table->setHeaderLabels({i18nc("@title:column", "Channel"),
                              i18nc("@title:column signal", "Average"),
                              i18nc("@title:column signal", "Maximum"),
                              i18nc("@title:column part of the time", "In Use"),
                              i18nc("@title:column", "Networks"),
                              i18nc("@title:column", "Remarks")});
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(ChannelColumn, Qt::AscendingOrder);
    pages->addTab(m_table, i18nc("@title:tab", "Channels"));
    pages->addTab(createUtilization(), i18nc("@title:tab part of the time that a frequency is in use", "Utilization"));
    pages->addTab(createNetworks(), i18nc("@title:tab", "Networks"));
    pages->addTab(createShapes(), i18nc("@title:tab examples of what signals look like", "Signal Shapes"));
    connect(m_graph, &SweepGraph::periodChanged, this, [this] {
        m_live->setEnabled(!m_graph->isLive());
        refreshTable();
    });
    split->setSizes({560, 190}); // a row of examples fits below the graph
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    layout->addWidget(split, 1);
    refreshTable();
}

QWidget *SweepView::createChoices()
{
    auto *bar = new QWidget(this);
    auto *row = new FlowLayout(bar, 6);
    row->setContentsMargins(6, 0, 6, 6);
    struct Choice {
        SweepGraph::Layer layer = SweepGraph::Current;
        const char *name = nullptr;
        QString text;
        QString toolTip;
    };
    const QList<Choice> choices{
        {SweepGraph::Current,
         "sweepCurrent",
         i18nc("@option:check line in the graph", "Current"),
         i18n("The strength in the last measurement of the period shown.")},
        {SweepGraph::Average, "sweepAverage", i18nc("@option:check line in the graph", "Average"), i18n("The average strength in the period shown.")},
        {SweepGraph::Maximum, "sweepMaximum", i18nc("@option:check line in the graph", "Maximum"), i18n("The highest strength in the period shown.")},
        {SweepGraph::Density,
         "sweepDensity",
         i18nc("@option:check colours in the graph", "Density"),
         i18n("How much of the time a signal was at least this strong, in the period shown: from dark blue (rarely) by way of green and yellow to red (half of "
              "the time or more).")},
    };
    KConfigGroup group = KSharedConfig::openConfig()->group(u"Spectrum"_s);
    SweepGraph::Layers layers;
    for (const auto &choice : choices) {
        auto *button = new QToolButton(bar);
        button->setObjectName(QLatin1StringView(choice.name));
        button->setCheckable(true);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setText(choice.text);
        button->setToolTip(choice.toolTip);
        // The icon is the legend.
        const int size = button->iconSize().height();
        QPixmap icon(size, size);
        icon.fill(Qt::transparent);
        QPainter p(&icon);
        if (choice.layer == SweepGraph::Density) {
            for (int x = 1; x < size - 1; ++x) {
                p.fillRect(x, size / 4, 1, size / 2, SweepGraph::densityColor(50.0 * x / size));
            }
        } else {
            // Dark behind it, as in the graph: the average is white.
            p.fillRect(1, size / 4, size - 2, size / 2, Waterfall::Background);
            p.fillRect(1, size / 2 - 1, size - 2, 3, SweepGraph::layerColor(choice.layer));
        }
        p.end();
        button->setIcon(icon);
        const QString key = QLatin1StringView(choice.name);
        button->setChecked(group.readEntry(key, m_graph->layers().testFlag(choice.layer)));
        layers.setFlag(choice.layer, button->isChecked());
        connect(button, &QToolButton::toggled, this, [this, key, layer = choice.layer](bool shown) {
            auto now = m_graph->layers();
            m_graph->setLayers(now.setFlag(layer, shown));
            KSharedConfig::openConfig()->group(u"Spectrum"_s).writeEntry(key, shown);
        });
        row->addWidget(button);
    }
    m_graph->setLayers(layers);

    m_axis = new QComboBox(bar);
    m_axis->setObjectName(u"sweepAxis"_s);
    m_axis->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    auto *label = new QLabel(i18nc("@label:listbox what the horizontal axis shows", "Axis:"), bar);
    label->setBuddy(m_axis);
    row->addGroup({label, m_axis});
    const int axis =
        std::clamp(group.readEntry("Axis", int(SweepGraph::Axis::Frequency)), int(SweepGraph::Axis::Frequency), int(SweepGraph::Axis::ZigbeeChannels));
    m_graph->setAxis(SweepGraph::Axis(axis));
    refreshAxisChoices();
    connect(m_axis, &QComboBox::activated, this, [this] {
        m_graph->setAxis(SweepGraph::Axis(m_axis->currentData().toInt()));
        KSharedConfig::openConfig()->group(u"Spectrum"_s).writeEntry("Axis", m_axis->currentData().toInt());
    });

    auto *span = new QComboBox(bar);
    span->setObjectName(u"sweepSpan"_s);
    span->setToolTip(i18n("How long a period the graphs and the table show."));
    span->addItem(i18nc("@item:inlistbox period", "30 seconds"), 30);
    for (int minutes : {1, 2, 5, 10, 30, 60}) {
        span->addItem(i18ncp("@item:inlistbox period", "%1 minute", "%1 minutes", minutes), minutes * 60);
    }
    span->setCurrentIndex(std::max(0, span->findData(group.readEntry("Span", 120))));
    m_graph->setSpan(span->currentData().toInt() * 1000LL);
    connect(span, &QComboBox::activated, this, [this, span] {
        m_graph->setSpan(span->currentData().toInt() * 1000LL);
        KSharedConfig::openConfig()->group(u"Spectrum"_s).writeEntry("Span", span->currentData().toInt());
    });
    auto *spanLabel = new QLabel(i18nc("@label:listbox", "Period:"), bar);
    spanLabel->setBuddy(span);
    row->addGroup({spanLabel, span});
    m_live = new QToolButton(bar);
    m_live->setObjectName(u"sweepLive"_s);
    m_live->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_live->setIcon(QIcon::fromTheme(u"media-skip-forward"_s));
    m_live->setText(i18nc("@action:button back to the present", "Live"));
    m_live->setToolTip(i18n("Back to the newest measurements."));
    m_live->setEnabled(false);
    connect(m_live, &QToolButton::clicked, this, [this] {
        m_graph->setEnd(m_graph->recording().newestMs());
    });
    row->addWidget(m_live);
    return bar;
}

QWidget *SweepView::createShapes()
{
    auto *page = new QWidget(this);
    auto *row = new QHBoxLayout(page);
    row->setContentsMargins(0, 0, 0, 0);
    m_shapes = new QListWidget(page);
    m_shapes->setObjectName(u"sweepShapes"_s);
    m_shapes->setAccessibleName(i18nc("@info:accessible", "Examples of signals"));
    m_shapes->setViewMode(QListView::IconMode);
    m_shapes->setMovement(QListView::Static);
    m_shapes->setResizeMode(QListView::Adjust);
    m_shapes->setWordWrap(true);
    m_shapes->setSpacing(4);
    m_shapes->setIconSize({130, 60});
    m_shapes->setUniformItemSizes(true);
    m_shapeText = new QLabel(page);
    m_shapeText->setObjectName(u"sweepShapeText"_s);
    m_shapeText->setWordWrap(true);
    m_shapeText->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_shapeText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_shapeText->setMargin(8);
    auto *text = new QScrollArea(page);
    text->setWidgetResizable(true);
    text->setFrameShape(QFrame::NoFrame);
    text->setWidget(m_shapeText);
    m_newShape = new QPushButton(QIcon::fromTheme(u"list-add"_s), i18nc("@action:button", "New Shape…"), page);
    m_newShape->setObjectName(u"sweepNewShape"_s);
    m_newShape->setToolTip(i18n("Make an example of your own from a part of the graph, for instance of a device you want to recognise elsewhere."));
    m_deleteShape = new QPushButton(QIcon::fromTheme(u"edit-delete"_s), i18nc("@action:button", "Delete"), page);
    m_deleteShape->setObjectName(u"sweepDeleteShape"_s);
    connect(m_newShape, &QPushButton::clicked, this, &SweepView::startShape);
    connect(m_deleteShape, &QPushButton::clicked, this, &SweepView::deleteShape);
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(8, 0, 8, 4);
    buttons->addWidget(m_newShape);
    buttons->addWidget(m_deleteShape);
    buttons->addStretch();
    auto *explanation = new QWidget(page);
    auto *column = new QVBoxLayout(explanation);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(text, 1);
    column->addLayout(buttons);
    m_shapeStack = new QStackedWidget(page);
    m_shapeStack->addWidget(explanation);
    m_shapeStack->addWidget(createShapeForm());
    row->addWidget(m_shapes, 3);
    row->addWidget(m_shapeStack, 2);
    loadShapes();
    connect(m_shapes, &QListWidget::itemSelectionChanged, this, &SweepView::showShape);
    refreshShapes();
    return page;
}

QWidget *SweepView::createUtilization()
{
    auto *page = new QWidget(this);
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *bar = new QWidget(page);
    auto *row = new FlowLayout(bar, 6);
    row->setContentsMargins(6, 4, 6, 4);
    auto *threshold = new QSpinBox(bar);
    threshold->setObjectName(u"sweepThreshold"_s);
    threshold->setRange(-105, -30);
    threshold->setSingleStep(5);
    threshold->setSuffix(i18nc("@item:valuesuffix signal", " dBm"));
    threshold->setToolTip(i18n("A frequency counts as in use while its signal is at least this strong. Also for the column In Use in the table."));
    auto *label = new QLabel(i18nc("@label:spinbox", "In use from:"), bar);
    label->setBuddy(threshold);
    row->addGroup({label, threshold});
    m_utilization = new UtilizationGraph(m_graph, page);
    column->addWidget(bar);
    column->addWidget(m_utilization, 1);
    threshold->setValue(KSharedConfig::openConfig()->group(u"Spectrum"_s).readEntry("Threshold", SweepHistory::ActiveDbm));
    m_utilization->setThreshold(threshold->value());
    connect(threshold, &QSpinBox::valueChanged, this, [this](int dbm) {
        m_utilization->setThreshold(dbm);
        KSharedConfig::openConfig()->group(u"Spectrum"_s).writeEntry("Threshold", dbm);
        refreshTable();
    });
    return page;
}

void SweepView::refreshShapes()
{
    finishShape();
    m_shapes->clear();
    const auto addItem = [this](const QString &name, const QString &id, const QPixmap &picture) {
        auto *item = new QListWidgetItem(QIcon(picture), name, m_shapes);
        item->setData(Qt::UserRole, id);
        item->setSizeHint({146, 66 + 2 * fontMetrics().height() + 6});
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
    };
    const QSize size = m_shapes->iconSize();
    const qreal ratio = devicePixelRatioF();
    const auto blank = [&] {
        QPixmap picture(size * ratio);
        picture.setDevicePixelRatio(ratio);
        picture.fill(Waterfall::Background);
        return picture;
    };
    addItem(i18nc("@item no example in the graph", "None"), {}, blank());
    const auto all = shapes();
    for (const auto &shape : all) {
        QPixmap picture = blank();
        QPainter p(&picture);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(SweepGraph::layerColor(SweepGraph::Current), 1.5));
        p.drawPath(SweepGraph::shapePath(shape, m_band, QRectF(QPointF(0, 0), size)));
        p.end();
        addItem(shape.name, shape.id, picture);
    }
    m_shapes->setCurrentRow(0);
    showShape();
}

void SweepView::showShape()
{
    const auto selected = m_shapes->selectedItems();
    const QString id = selected.isEmpty() ? QString() : selected.first()->data(Qt::UserRole).toString();
    SignalShape shown;
    const auto all = shapes();
    for (const auto &shape : all) {
        if (shape.id == id) {
            shown = shape;
        }
    }
    m_graph->setShape(shown);
    m_deleteShape->setVisible(shown.own);
    if (shown.outline.isEmpty()) {
        m_shapeText->setText(
            i18n("What is sending here? Choose an example and compare it with the graph. These are examples: SignalSquirrel does not decide for "
                 "you what a signal is."));
        return;
    }
    const QString how = shown.fixed ? i18n("Drag it up or down in the graph, or use the arrow keys there.")
                                    : i18n("Drag it over a signal in the graph, or use the arrow keys there.");
    m_shapeText->setText(u"<p><b>%1</b></p><p>%2</p><p>%3</p>"_s.arg(shown.name.toHtmlEscaped(), shown.description.toHtmlEscaped(), how.toHtmlEscaped()));
}

void SweepView::refreshAxisChoices()
{
    // Zigbee only exists in 2.4 GHz; the choice comes back with the band.
    m_axis->clear();
    m_axis->addItem(i18nc("@item:inlistbox horizontal axis", "Frequency (MHz)"), int(SweepGraph::Axis::Frequency));
    m_axis->addItem(i18nc("@item:inlistbox horizontal axis", "Wi-Fi channels"), int(SweepGraph::Axis::WifiChannels));
    if (m_band == Band::Band24) {
        m_axis->addItem(i18nc("@item:inlistbox horizontal axis", "Zigbee channels"), int(SweepGraph::Axis::ZigbeeChannels));
    }
    m_axis->setCurrentIndex(std::max(0, m_axis->findData(int(m_graph->axis()))));
}

QList<SignalShape> SweepView::shapes() const
{
    // The own ones first: whoever makes one, wants to use it.
    QList<SignalShape> result;
    for (const auto &shape : m_ownShapes) {
        if (shape.bands.contains(m_band)) {
            result << shape;
        }
    }
    return result + SignalShapes::in(m_band);
}

void SweepView::loadShapes()
{
    constexpr qint64 MaxBytes = 32LL * 1024 * 1024;
    QFile file(shapesFile());
    if (!file.exists()) {
        return;
    }
    if (file.size() > MaxBytes || !file.open(QIODevice::ReadOnly) || !SignalShapes::fromJson(file.readAll(), &m_ownShapes)) {
        // Keep it: saving a new shape must not throw away what is in there.
        file.close();
        const QString aside = shapesFile() + u".damaged"_s;
        QFile::remove(aside);
        QFile::rename(shapesFile(), aside);
    }
}

bool SweepView::saveShapes()
{
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    QSaveFile file(shapesFile());
    if (file.open(QIODevice::WriteOnly)) {
        file.write(SignalShapes::toJson(m_ownShapes));
        if (file.commit()) {
            return true;
        }
    }
    KMessageBox::error(this, i18n("The signal shapes cannot be saved: %1", file.errorString()));
    return false;
}

QWidget *SweepView::createShapeForm()
{
    auto *content = new QWidget(this);
    auto *form = new QFormLayout(content);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto *how = new QLabel(i18n("Drag over the signal in the graph, or fill in the frequencies. Choose the period in which it shows best."), content);
    how->setWordWrap(true);
    form->addRow(how);
    m_shapeName = new QLineEdit(content);
    m_shapeName->setObjectName(u"sweepShapeName"_s);
    m_shapeName->setMaxLength(SignalShapes::MaxNameLength);
    connect(m_shapeName, &QLineEdit::textChanged, this, &SweepView::refreshForm);
    form->addRow(i18nc("@label:textbox", "Name:"), m_shapeName);
    const auto frequency = [&](const QString &name) {
        auto *box = new QDoubleSpinBox(content);
        box->setObjectName(name);
        box->setDecimals(1);
        box->setSuffix(i18nc("@item:valuesuffix frequency", " MHz"));
        box->setKeyboardTracking(false);
        return box;
    };
    m_from = frequency(u"sweepShapeFrom"_s);
    m_to = frequency(u"sweepShapeTo"_s);
    // Beyond the other one: that one moves along.
    connect(m_from, &QDoubleSpinBox::valueChanged, this, [this](double mhz) {
        m_graph->setRange(mhz, std::max(mhz, m_to->value()));
        refreshForm();
    });
    connect(m_to, &QDoubleSpinBox::valueChanged, this, [this](double mhz) {
        m_graph->setRange(std::min(mhz, m_from->value()), mhz);
        refreshForm();
    });
    auto *toLabel = new QLabel(i18nc("@label:spinbox highest frequency", "to"), content);
    toLabel->setBuddy(m_to);
    auto *range = new QHBoxLayout;
    range->addWidget(m_from, 1);
    range->addWidget(toLabel);
    range->addWidget(m_to, 1);
    auto *fromLabel = new QLabel(i18nc("@label:spinbox lowest frequency", "From:"), content);
    fromLabel->setBuddy(m_from);
    form->addRow(fromLabel, range);
    m_shapeSource = new QComboBox(content);
    m_shapeSource->setObjectName(u"sweepShapeSource"_s);
    m_shapeSource->addItem(i18nc("@item:inlistbox line in the graph", "Maximum"), int(SweepGraph::Maximum));
    m_shapeSource->addItem(i18nc("@item:inlistbox line in the graph", "Average"), int(SweepGraph::Average));
    m_shapeSource->addItem(i18nc("@item:inlistbox line in the graph", "Current"), int(SweepGraph::Current));
    form->addRow(i18nc("@label:listbox which line becomes the shape", "Line:"), m_shapeSource);
    m_shapeNote = new QLineEdit(content);
    m_shapeNote->setObjectName(u"sweepShapeNote"_s);
    m_shapeNote->setMaxLength(SignalShapes::MaxTextLength);
    form->addRow(i18nc("@label:textbox", "Note:"), m_shapeNote);
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(content);

    auto *page = new QWidget(this);
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->addWidget(scroll, 1);
    m_shapeProblem = new QLabel(page);
    m_shapeProblem->setWordWrap(true);
    m_shapeProblem->setContentsMargins(8, 0, 8, 0);
    m_shapeProblem->hide();
    column->addWidget(m_shapeProblem);
    auto *buttons = new QHBoxLayout;
    buttons->setContentsMargins(8, 0, 8, 4);
    m_saveShape = new QPushButton(QIcon::fromTheme(u"document-save"_s), i18nc("@action:button", "Save"), page);
    m_saveShape->setObjectName(u"sweepSaveShape"_s);
    auto *cancel = new QPushButton(QIcon::fromTheme(u"dialog-cancel"_s), i18nc("@action:button", "Cancel"), page);
    cancel->setObjectName(u"sweepCancelShape"_s);
    buttons->addWidget(m_saveShape);
    buttons->addWidget(cancel);
    buttons->addStretch();
    column->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, this, &SweepView::finishShape);
    connect(m_graph, &SweepGraph::rangeChanged, this, [this] {
        const QSignalBlocker from(m_from);
        const QSignalBlocker to(m_to);
        m_from->setValue(m_graph->rangeFrom());
        m_to->setValue(m_graph->rangeTo());
        refreshForm();
    });
    connect(m_saveShape, &QPushButton::clicked, this, [this] {
        const auto &history = m_graph->history();
        Sweep line = history.latest();
        const int source = m_shapeSource->currentData().toInt();
        if (source == SweepGraph::Maximum) {
            line.dbm = history.maximum();
        } else if (source == SweepGraph::Average) {
            line.dbm = history.average();
        }
        SignalShape shape = SignalShapes::fromMeasurement(line, m_band, m_graph->rangeFrom(), m_graph->rangeTo());
        if (shape.outline.isEmpty()) {
            m_shapeProblem->setText(i18n("No signal stands out there. Choose a wider range or another period."));
            m_shapeProblem->show();
            return;
        }
        if (m_ownShapes.size() >= SignalShapes::MaxOwn) {
            m_shapeProblem->setText(i18n("There are %1 shapes of your own. Delete one first.", m_ownShapes.size()));
            m_shapeProblem->show();
            return;
        }
        shape.name = m_shapeName->text().simplified();
        shape.description = m_shapeNote->text().trimmed();
        m_ownShapes.prepend(shape);
        if (!saveShapes()) {
            m_ownShapes.removeFirst();
            return;
        }
        refreshShapes();
        m_shapes->setCurrentRow(1);
    });
    return page;
}

void SweepView::startShape()
{
    m_shapes->setCurrentRow(0);
    m_shapes->setEnabled(false);
    m_shapeName->clear();
    m_shapeNote->clear();
    m_shapeProblem->hide();
    for (auto *box : {m_from, m_to}) {
        const QSignalBlocker blocker(box);
        box->setRange(m_graph->lowMhz(), m_graph->highMhz());
    }
    m_graph->setRangeChoosing(true);
    const double middle = (m_graph->lowMhz() + m_graph->highMhz()) / 2;
    m_graph->setRange(middle - 10, middle + 10);
    m_shapeStack->setCurrentIndex(1);
    refreshForm();
    m_shapeName->setFocus();
}

void SweepView::finishShape()
{
    m_graph->setRangeChoosing(false);
    m_shapes->setEnabled(true);
    m_shapeStack->setCurrentIndex(0);
}

void SweepView::refreshForm()
{
    m_shapeProblem->hide();
    m_saveShape->setEnabled(!m_shapeName->text().simplified().isEmpty() && m_graph->rangeTo() > m_graph->rangeFrom());
}

void SweepView::deleteShape()
{
    const SignalShape shape = m_graph->shape();
    if (!shape.own
        || KMessageBox::warningContinueCancel(this,
                                              i18n("Delete the signal shape \"%1\"?", shape.name),
                                              i18nc("@title:window", "Delete Signal Shape"),
                                              KStandardGuiItem::del())
            != KMessageBox::Continue) {
        return;
    }
    const auto before = m_ownShapes;
    m_ownShapes.removeIf([&shape](const SignalShape &other) {
        return other.id == shape.id;
    });
    if (!saveShapes()) {
        m_ownShapes = before;
    }
    refreshShapes();
}

QWidget *SweepView::createNetworks()
{
    auto *page = new QWidget(this);
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto *bar = new QWidget(page);
    auto *row = new FlowLayout(bar, 6);
    row->setContentsMargins(6, 4, 6, 4);
    m_networkFilter = new QLineEdit(bar);
    m_networkFilter->setObjectName(u"sweepNetworkFilter"_s);
    m_networkFilter->setClearButtonEnabled(true);
    m_networkFilter->setPlaceholderText(i18nc("@info:placeholder", "Name, BSSID or channel"));
    m_networkFilter->setMinimumWidth(220);
    auto *label = new QLabel(i18nc("@label:textbox", "Search:"), bar);
    label->setBuddy(m_networkFilter);
    row->addGroup({label, m_networkFilter});
    for (const bool all : {true, false}) {
        auto *button = new QToolButton(bar);
        button->setObjectName(all ? u"sweepNetworksAll"_s : u"sweepNetworksNone"_s);
        button->setText(all ? i18nc("@action:button choose networks", "All") : i18nc("@action:button choose networks", "None"));
        button->setToolTip(all ? i18n("Draw every network in the list, and new ones too.") : i18n("Draw none of the networks in the list."));
        connect(button, &QToolButton::clicked, this, [this, all] {
            chooseNetworks(all);
        });
        row->addWidget(button);
    }
    m_networkTable = new QTreeWidget(page);
    m_networkTable->setObjectName(u"sweepNetworks"_s);
    m_networkTable->setAccessibleName(i18nc("@info:accessible", "Networks to draw in the graph"));
    m_networkTable->setRootIsDecorated(false);
    m_networkTable->setAlternatingRowColors(true);
    m_networkTable->setUniformRowHeights(true);
    m_networkTable->setHeaderLabels(
        {i18nc("@title:column", "Network"), i18nc("@title:column", "Channel"), i18nc("@title:column", "Signal"), i18nc("@title:column", "BSSID")});
    m_networkTable->setSortingEnabled(true);
    m_networkTable->sortByColumn(SignalColumn, Qt::DescendingOrder);
    column->addWidget(bar);
    column->addWidget(m_networkTable, 1);
    connect(m_networkFilter, &QLineEdit::textChanged, this, &SweepView::refreshNetworks);
    connect(m_networkTable, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int changed) {
        const QString bssid = item->text(BssidColumn);
        if (changed == NameColumn && (item->checkState(NameColumn) == Qt::Checked) != isNetworkChosen(bssid)) {
            if (!m_networkExceptions.remove(bssid)) {
                m_networkExceptions.insert(bssid);
            }
            applyNetworks();
        }
    });
    connect(m_networkTable, &QTreeWidget::itemSelectionChanged, this, [this] {
        const auto selected = m_networkTable->selectedItems();
        m_graph->setHighlightedNetwork(selected.isEmpty() ? QString() : selected.first()->text(BssidColumn));
    });
    return page;
}

bool SweepView::isNetworkChosen(const QString &bssid) const
{
    return m_networksChosen != m_networkExceptions.contains(bssid);
}

void SweepView::chooseNetworks(bool chosen)
{
    if (m_networkFilter->text().trimmed().isEmpty()) {
        m_networksChosen = chosen;
        m_networkExceptions.clear();
    } else {
        // Only what the search found.
        for (int i = 0; i < m_networkTable->topLevelItemCount(); ++i) {
            const QString bssid = m_networkTable->topLevelItem(i)->text(BssidColumn);
            if (isNetworkChosen(bssid) != chosen && !m_networkExceptions.remove(bssid)) {
                m_networkExceptions.insert(bssid);
            }
        }
    }
    refreshNetworks();
    applyNetworks();
}

void SweepView::applyNetworks()
{
    QList<BssInfo> chosen;
    for (const auto &b : std::as_const(m_networks)) {
        if (isNetworkChosen(b.bssid)) {
            chosen << b;
        }
    }
    m_graph->setNetworks(chosen);
}

void SweepView::refreshNetworks()
{
    const QString wanted = m_networkFilter->text().trimmed();
    const auto selected = m_networkTable->selectedItems();
    const QString before = selected.isEmpty() ? QString() : selected.first()->text(BssidColumn);
    const QSignalBlocker blocker(m_networkTable);
    m_networkTable->setSortingEnabled(false);
    // Rows stay, so that the list does not jump with every scan.
    QHash<QString, NumberItem *> rows;
    for (int i = 0; i < m_networkTable->topLevelItemCount(); ++i) {
        auto *item = static_cast<NumberItem *>(m_networkTable->topLevelItem(i));
        rows.insert(item->text(BssidColumn), item);
    }
    for (const auto &b : std::as_const(m_networks)) {
        const QString name = cleanSsid(b.ssid);
        const QString channel = QString::number(b.channel);
        if (b.band() != m_band || std::isnan(b.signalDbm)
            || !(wanted.isEmpty() || name.contains(wanted, Qt::CaseInsensitive) || b.bssid.contains(wanted, Qt::CaseInsensitive) || channel == wanted)) {
            continue;
        }
        NumberItem *item = rows.take(b.bssid);
        if (!item) {
            item = new NumberItem(m_networkTable);
            item->setText(BssidColumn, b.bssid);
        }
        item->setText(NameColumn, name.isEmpty() ? i18nc("@item network without a name", "(hidden)") : name);
        item->setCheckState(NameColumn, isNetworkChosen(b.bssid) ? Qt::Checked : Qt::Unchecked);
        item->setNumber(NetworkChannelColumn, channel, b.channel);
        item->setNumber(SignalColumn, dbmText(b.signalDbm), b.signalDbm);
    }
    qDeleteAll(rows);
    m_networkTable->setSortingEnabled(true);
    for (int i = 0; i <= BssidColumn; ++i) {
        m_networkTable->resizeColumnToContents(i);
    }
    const auto now = m_networkTable->selectedItems();
    if (now.isEmpty() && !before.isEmpty()) {
        m_graph->setHighlightedNetwork({});
    }
}

SweepGraph *SweepView::graph() const
{
    return m_graph;
}

void SweepView::setBand(Band band)
{
    if (band != m_band) {
        m_band = band;
        m_graph->setBand(band);
        refreshAxisChoices();
        refreshShapes();
        refreshNetworks();
    }
    refreshTable();
}

void SweepView::clear()
{
    m_graph->clear();
    refreshTable();
}

void SweepView::add(const Sweep &sweep)
{
    const bool first = m_graph->history().isEmpty();
    m_graph->add(sweep, QDateTime::currentMSecsSinceEpoch());
    m_navigator->update();
    m_utilization->update();
    if (first) {
        refreshTable();
    }
}

void SweepView::setNetworks(const QList<BssInfo> &networks)
{
    m_networks = networks;
    refreshNetworks();
    applyNetworks();
    refreshTable();
}

void SweepView::refreshTable()
{
    const auto channels = m_graph->history().channels(m_band, m_networks, m_utilization->threshold());
    const QTreeWidgetItem *current = m_table->currentItem();
    const int selected = current ? current->data(ChannelColumn, Qt::UserRole).toInt() : 0;
    QTreeWidgetItem *reselect = nullptr;
    QStringList description;
    m_table->setSortingEnabled(false);
    // The rows stay when the channels do, so that scrolling and reading are
    // not interrupted.
    QHash<int, NumberItem *> rows;
    for (int i = 0; i < m_table->topLevelItemCount(); ++i) {
        auto *item = static_cast<NumberItem *>(m_table->topLevelItem(i));
        rows.insert(item->data(ChannelColumn, Qt::UserRole).toInt(), item);
    }
    for (const auto &c : channels) {
        NumberItem *item = rows.take(c.channel);
        if (!item) {
            item = new NumberItem(m_table);
        }
        item->setNumber(ChannelColumn, QString::number(c.channel), c.channel);
        item->setTextAlignment(ChannelColumn, Qt::AlignLeft | Qt::AlignVCenter);
        item->setNumber(AverageColumn, dbmText(c.averageDbm), c.averageDbm);
        item->setNumber(MaximumColumn, dbmText(c.maximumDbm), c.maximumDbm);
        item->setNumber(ActiveColumn, i18nc("@item percentage", "%1%", boundedRound(c.utilizationPercent)), c.utilizationPercent);
        item->setNumber(NetworksColumn, QString::number(c.networks), c.networks);
        const QString remark = c.isUnexplained() ? i18nc("@info remark on a channel", "Signals without a network in sight: possible interference.") : QString();
        item->setText(RemarkColumn, remark);
        item->setToolTip(RemarkColumn, remark);
        item->setIcon(RemarkColumn, remark.isEmpty() ? QIcon() : QIcon::fromTheme(u"data-warning"_s));
        if (c.channel == selected) {
            reselect = item;
        }
        if (c.activePercent >= 10) {
            description << i18nc("@info:accessible channel, percentage of the time, signal",
                                 "Channel %1: in use %2% of the time, at most %3 dBm.",
                                 c.channel,
                                 boundedRound(c.activePercent),
                                 boundedRound(c.maximumDbm));
        }
        if (!remark.isEmpty()) {
            description << remark;
        }
    }
    qDeleteAll(rows);
    m_table->setSortingEnabled(true);
    if (reselect && m_table->currentItem() != reselect) {
        m_table->setCurrentItem(reselect);
    }
    for (int i = 0; i < RemarkColumn; ++i) {
        m_table->resizeColumnToContents(i);
    }
    if (description.isEmpty()) {
        description << (channels.isEmpty() ? i18nc("@info:accessible", "Nothing measured yet.") : i18nc("@info:accessible", "No signals in this band."));
    }
    const QString text = description.join(u' ');
    if (m_graph->accessibleDescription() != text) {
        m_graph->setAccessibleDescription(text);
    }
}
