// SPDX-License-Identifier: GPL-3.0-or-later
#include "devicesview.h"

#include "configsync.h"
#include "devicescanner.h"
#include "wifitypes.h"

#include <KBusyIndicatorWidget>
#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QCheckBox>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QTextDocument>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>

#include <utility>

using namespace Qt::StringLiterals;

// ---------------------------------------------------------------------------
// Model

void DeviceModel::setDevices(const QList<NetworkDevice> &devices)
{
    beginResetModel();
    m_devices = devices;
    endResetModel();
}

const QList<NetworkDevice> &DeviceModel::devices() const
{
    return m_devices;
}

int DeviceModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_devices.size());
}

int DeviceModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant DeviceModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }
    switch (section) {
    case Name:
        return i18nc("@title:column", "Name");
    case Address:
        return i18nc("@title:column", "IP Address");
    case Type:
        return i18nc("@title:column", "Type");
    case Vendor:
        return i18nc("@title:column", "Manufacturer");
    case Mac:
        return i18nc("@title:column", "MAC Address");
    case Details:
        return i18nc("@title:column", "Details");
    default:
        return {};
    }
}

QVariant DeviceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_devices.size()) {
        return {};
    }
    const NetworkDevice &d = m_devices.at(index.row());
    const int col = index.column();

    if (role == Qt::DisplayRole || role == SortRole) {
        switch (col) {
        case Name: {
            QString name = d.displayName();
            if (d.self) {
                name = name.isEmpty() ? i18nc("@item device", "This computer") : i18nc("@item device", "%1 (this computer)", name);
            } else if (name.isEmpty()) {
                name = d.gateway ? i18nc("@item device", "Router") : i18nc("@item device without a name", "Unknown device");
            }
            return role == SortRole ? name.toLower() : name;
        }
        case Address:
            return role == SortRole ? QVariant(d.address.toIPv4Address()) : QVariant(d.address.toString());
        case Type:
            return deviceKindName(d.kind);
        case Vendor:
            if (!d.vendor.isEmpty()) {
                return d.vendor;
            }
            return d.randomMac ? i18nc("@item vendor", "Private address") : QString();
        case Mac:
            return d.mac;
        case Details: {
            QStringList parts;
            if (!d.model.isEmpty()) {
                parts << d.model;
            }
            if (!d.dnsName.isEmpty() && d.dnsName != d.displayName()) {
                parts << d.dnsName;
            }
            QStringList services;
            for (const auto &s : d.services) {
                if (s != u"_device-info._tcp"_s) {
                    services << s.section(u'.', 0, 0).mid(1);
                }
            }
            if (!services.isEmpty()) {
                parts << services.join(u", "_s);
            }
            return parts.join(u" · "_s);
        }
        default:
            return {};
        }
    }
    if (role == Qt::DecorationRole && col == Name) {
        return QIcon::fromTheme(deviceKindIcon(d.kind), QIcon::fromTheme(u"network-wired"_s));
    }
    if (role == Qt::FontRole && (d.self || d.gateway) && col == Name) {
        QFont bold;
        bold.setBold(true);
        return bold;
    }
    if (role == Qt::ToolTipRole) {
        QStringList lines;
        if (!d.netbiosName.isEmpty()) {
            lines << i18n("NetBIOS name: %1", d.netbiosName);
        }
        if (!d.mdnsHost.isEmpty()) {
            lines << i18n("mDNS name: %1.local", d.mdnsHost);
        }
        if (!d.dnsName.isEmpty()) {
            lines << i18n("DNS name: %1", d.dnsName);
        }
        if (d.randomMac) {
            lines << i18n(
                "The MAC address is a private (random) address, as phones and laptops use for privacy; the manufacturer cannot be "
                "determined from it.");
        }
        if (!d.services.isEmpty()) {
            lines << i18n("Services: %1", d.services.join(u", "_s));
        }
        // Names come from the network: escape them and make the tooltip rich
        // text explicitly, so tags in a name are shown, not rendered.
        return lines.isEmpty() ? QString() : Qt::convertFromPlainText(lines.join(u'\n'), Qt::WhiteSpaceNormal);
    }
    return {};
}

// ---------------------------------------------------------------------------
// View

DevicesView::DevicesView(QWidget *parent)
    : QWidget(parent)
    , m_scanner(new DeviceScanner(this))
    , m_model(new DeviceModel(this))
    , m_proxy(new QSortFilterProxyModel(this))
    , m_ageTimer(new QTimer(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *header = new QWidget(this);
    auto *row = new QHBoxLayout(header);
    row->setContentsMargins(12, 10, 12, 10);
    auto *icon = new QLabel(header);
    icon->setPixmap(QIcon::fromTheme(u"network-workgroup"_s).pixmap(32));
    row->addWidget(icon);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(0);
    m_count = new QLabel(header);
    QFont countFont = m_count->font();
    countFont.setPointSizeF(countFont.pointSizeF() * 1.25);
    countFont.setWeight(QFont::DemiBold);
    m_count->setFont(countFont);
    // Both may get long (an error, a long interface name): they wrap instead
    // of holding the window wide.
    m_count->setWordWrap(true);
    texts->addWidget(m_count);
    m_status = new QLabel(header);
    m_status->setWordWrap(true);
    m_status->setForegroundRole(QPalette::PlaceholderText);
    texts->addWidget(m_status);
    row->addLayout(texts, 1);
    m_busy = new KBusyIndicatorWidget(header);
    m_busy->hide();
    row->addWidget(m_busy);
    m_automatic = new QCheckBox(i18nc("@option:check", "Scan when opened"), header);
    m_automatic->setObjectName(u"scanDevicesWhenOpened"_s);
    m_automatic->setToolTip(
        i18n("Look for devices the first time this page is opened. The scan sends a packet to every address in the network; switch this off for networks where "
             "that is not wanted."));
    m_automatic->setChecked(KSharedConfig::openConfig()->group(u"Devices"_s).readEntry("ScanWhenOpened", true));
    connect(m_automatic, &QCheckBox::toggled, this, [this](bool on) {
        KConfigGroup group = KSharedConfig::openConfig()->group(u"Devices"_s);
        group.writeEntry("ScanWhenOpened", on);
        writeConfigNow(group);
        if (on && isVisible()) {
            scanIfNeverScanned();
        }
    });
    row->addWidget(m_automatic);
    m_refresh = new QPushButton(QIcon::fromTheme(u"view-refresh"_s), i18nc("@action:button", "Scan Again"), header);
    m_refresh->setToolTip(i18n("Look for the devices in the network of the chosen interface"));
    row->addWidget(m_refresh);
    layout->addWidget(header);

    m_proxy->setSourceModel(m_model);
    m_proxy->setSortRole(DeviceModel::SortRole);
    m_view = new QTreeView(this);
    m_view->setModel(m_proxy);
    m_view->setRootIsDecorated(false);
    m_view->setAlternatingRowColors(true);
    m_view->setSortingEnabled(true);
    m_view->sortByColumn(DeviceModel::Address, Qt::AscendingOrder);
    m_view->setUniformRowHeights(true);
    m_view->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_view->header()->setStretchLastSection(true);
    layout->addWidget(m_view, 1);

    connect(m_refresh, &QPushButton::clicked, this, &DevicesView::scan);
    connect(m_scanner, &DeviceScanner::devicesChanged, this, [this] {
        m_model->setDevices(m_scanner->devices());
        updateHeader();
    });
    connect(m_scanner, &DeviceScanner::started, this, &DevicesView::updateHeader);
    connect(m_scanner, &DeviceScanner::finished, this, &DevicesView::updateHeader);
    m_ageTimer->setInterval(30 * 1000);
    connect(m_ageTimer, &QTimer::timeout, this, &DevicesView::updateHeader);
    m_ageTimer->start();
    updateHeader();
}

void DevicesView::setInterface(const QString &name)
{
    if (name == m_interface) {
        return;
    }
    m_interface = name;
    m_error.clear();
    // Devices of another network would be misleading, also while they are
    // still being collected.
    if (m_scanner->interfaceName() != name) {
        m_scanner->stop();
        m_model->setDevices({});
    }
    updateHeader();
}

void DevicesView::scanIfNeverScanned()
{
    if (!m_automatic->isChecked()) {
        return;
    }
    // Tests open every page; they must not scan the network they run on.
    if (qEnvironmentVariable("SSQ_DEVICE_SCAN") == u"manual"_s) {
        return;
    }
    if (!m_scanner->isRunning() && (m_scanner->lastScan().isNull() || m_scanner->interfaceName() != m_interface)) {
        scan();
    }
}

void DevicesView::scan()
{
    if (m_interface.isEmpty()) {
        m_error = i18n("Choose a Wi-Fi interface in the toolbar.");
        updateHeader();
        return;
    }
    QString error;
    m_error.clear();
    if (!m_scanner->start(m_interface, &error)) {
        m_error = std::move(error);
    }
    updateHeader();
}

DeviceScanner *DevicesView::scanner() const
{
    return m_scanner;
}

DeviceModel *DevicesView::model() const
{
    return m_model;
}

void DevicesView::updateHeader()
{
    const bool running = m_scanner->isRunning();
    m_busy->setVisible(running);
    m_refresh->setEnabled(!running);
    const int count = int(m_model->devices().size());
    m_count->setText(count > 0 || running ? i18ncp("@info", "%1 device on your network", "%1 devices on your network", count)
                                          : i18nc("@info", "Devices on your network"));
    if (!m_error.isEmpty()) {
        m_status->setText(m_error);
    } else if (running) {
        m_status->setText(i18nc("@info:status", "Looking for devices on %1…", interfaceLabel(m_interface)));
    } else if (m_scanner->lastScan().isValid()) {
        const qint64 minutes = m_scanner->lastScan().secsTo(QDateTime::currentDateTime()) / 60;
        m_status->setText(minutes < 1 ? i18nc("@info:status", "Scanned just now on %1", interfaceLabel(m_scanner->interfaceName()))
                                      : i18ncp("@info:status",
                                               "Scanned %1 minute ago on %2",
                                               "Scanned %1 minutes ago on %2",
                                               int(minutes),
                                               interfaceLabel(m_scanner->interfaceName())));
    } else {
        m_status->setText(i18nc("@info:status", "Not scanned yet."));
    }
}
