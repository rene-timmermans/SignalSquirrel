// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "sweepgraph.h"

#include <QSet>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class SweepNavigator;
class UtilizationGraph;

// The graph with its choices above it, everything measured beside it, and below
// it a table per channel and the examples of signals.
class SweepView : public QWidget
{
    Q_OBJECT
public:
    enum Column {
        ChannelColumn,
        AverageColumn,
        MaximumColumn,
        ActiveColumn,
        NetworksColumn,
        RemarkColumn
    };

    explicit SweepView(QWidget *parent = nullptr);

    SweepGraph *graph() const;
    void setBand(Band band);
    void clear();
    void add(const Sweep &sweep);
    void setNetworks(const QList<BssInfo> &networks);
    // Brings the table and the description up to date. Not done for every
    // sweep: nobody can read that fast.
    void refreshTable();

private:
    QWidget *createChoices();
    QWidget *createShapes();
    QWidget *createShapeForm();
    QWidget *createUtilization();
    QWidget *createNetworks();
    void refreshNetworks();
    // Only the chosen networks are drawn.
    void applyNetworks();
    bool isNetworkChosen(const QString &bssid) const;
    void chooseNetworks(bool chosen);
    QList<SignalShape> shapes() const;
    void loadShapes();
    bool saveShapes();
    void startShape();
    void finishShape();
    void refreshForm();
    void deleteShape();
    void refreshAxisChoices();
    void refreshShapes();
    void showShape();

    SweepGraph *m_graph;
    SweepNavigator *m_navigator;
    UtilizationGraph *m_utilization = nullptr;
    QComboBox *m_axis = nullptr;
    QToolButton *m_live = nullptr;
    QListWidget *m_shapes = nullptr;
    QLabel *m_shapeText = nullptr;
    QStackedWidget *m_shapeStack = nullptr;
    QPushButton *m_newShape = nullptr;
    QPushButton *m_deleteShape = nullptr;
    QPushButton *m_saveShape = nullptr;
    QComboBox *m_shapeSource = nullptr;
    QDoubleSpinBox *m_from = nullptr;
    QDoubleSpinBox *m_to = nullptr;
    QLineEdit *m_shapeName = nullptr;
    QLineEdit *m_shapeNote = nullptr;
    QLabel *m_shapeProblem = nullptr;
    QList<SignalShape> m_ownShapes;
    QTreeWidget *m_networkTable = nullptr;
    QLineEdit *m_networkFilter = nullptr;
    // What holds for a network without a choice of its own, also a new one.
    bool m_networksChosen = true;
    QSet<QString> m_networkExceptions;
    QTreeWidget *m_table;
    QList<BssInfo> m_networks;
    Band m_band = Band::Band24;
};
