// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "devicediscovery.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QUdpSocket;

// Finds the devices in the subnet of a network interface, without root:
//
//  1. a NetBIOS name query to every address makes the kernel resolve it with
//     ARP, which a device answers even behind a firewall; Windows devices
//     also return their name;
//  2. the ARP table then lists every device that answered;
//  3. an mDNS query for common services and for the reverse names of those
//     addresses brings in names, models and what the devices offer;
//  4. reverse DNS adds the names the router knows.
class DeviceScanner : public QObject
{
    Q_OBJECT
public:
    explicit DeviceScanner(QObject *parent = nullptr);
    ~DeviceScanner() override;

    // false with *error when the interface has no IPv4 address.
    bool start(const QString &interfaceName, QString *error = nullptr);
    bool isRunning() const;
    // Abandons a running scan; the devices found so far are dropped.
    void stop();

    QList<NetworkDevice> devices() const;
    QDateTime lastScan() const;
    QString interfaceName() const;

    // Timings, shortened by tests.
    void setTimings(int batchIntervalMs, int arpWaitMs, int mdnsWaitMs);

Q_SIGNALS:
    void started();
    void devicesChanged();
    void finished();

private:
    void sendBatch();
    void readArp();
    void sendMdns();
    void finish();
    void readNetbios();
    void readMdns();
    NetworkDevice &deviceFor(const QHostAddress &address);
    void update(NetworkDevice &device);
    // Tells the view about answers, at most a few times per second.
    void changedSoon();

    QString m_interface;
    QHostAddress m_ownAddress;
    QString m_ownMac;
    QHostAddress m_gateway;
    QList<QHostAddress> m_targets;
    DeviceDiscovery::ReplyFilter m_filter;
    qsizetype m_next = 0;
    bool m_running = false;
    QDateTime m_lastScan;

    QHash<quint32, NetworkDevice> m_devices;
    QHash<quint32, QString> m_netbiosNames; // replies before the ARP table was read
    QHash<quint32, DeviceDiscovery::MdnsInfo> m_mdns;

    QPointer<QUdpSocket> m_netbios;
    QPointer<QUdpSocket> m_multicast;
    QTimer m_batchTimer;
    QTimer m_stepTimer;
    QTimer m_changedTimer;
    int m_batchIntervalMs = 30;
    int m_arpWaitMs = 2500;
    int m_mdnsWaitMs = 3000;
    int m_generation = 0; // ignores DNS answers of an older scan

    DeviceDiscovery::OuiDatabase m_oui;
    bool m_ouiLoaded = false;
};
