// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "devicediscovery.h"

#include <QAbstractTableModel>
#include <QWidget>

class DeviceScanner;
class KBusyIndicatorWidget;
class QCheckBox;
class QLabel;
class QPushButton;
class QSortFilterProxyModel;
class QTimer;
class QTreeView;

class DeviceModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column {
        Name,
        Address,
        Type,
        Vendor,
        Mac,
        Details,
        ColumnCount
    };
    static constexpr int SortRole = Qt::UserRole + 1;

    using QAbstractTableModel::QAbstractTableModel;
    void setDevices(const QList<NetworkDevice> &devices);
    const QList<NetworkDevice> &devices() const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    QList<NetworkDevice> m_devices;
};

// The Devices page: who else is on the network.
class DevicesView : public QWidget
{
    Q_OBJECT
public:
    explicit DevicesView(QWidget *parent = nullptr);

    // Interface whose subnet is scanned (the one chosen in the toolbar).
    void setInterface(const QString &name);
    // Scans when the page is shown for the first time on this interface.
    void scanIfNeverScanned();
    void scan();

    DeviceScanner *scanner() const;
    DeviceModel *model() const;

private:
    void updateHeader();

    QString m_interface;
    DeviceScanner *m_scanner;
    DeviceModel *m_model;
    QSortFilterProxyModel *m_proxy;
    QTreeView *m_view;
    QLabel *m_count;
    QLabel *m_status;
    QPushButton *m_refresh;
    KBusyIndicatorWidget *m_busy;
    QCheckBox *m_automatic;
    QTimer *m_ageTimer;
    QString m_error;
};
