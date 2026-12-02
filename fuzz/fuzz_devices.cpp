// SPDX-License-Identifier: GPL-3.0-or-later
// mDNS and NetBIOS replies come from any device on the network the laptop is
// connected to, including guest and public networks: untrusted input. The
// /proc parsers are included for completeness.
#include "devicediscovery.h"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1) {
        return 0;
    }
    // Deep copy into an exactly sized heap buffer so ASan sees overreads.
    const QByteArray input(reinterpret_cast<const char *>(data + 1), qsizetype(size - 1));
    NetworkDevice device;
    switch (data[0] % 4) {
    case 0: {
        DeviceDiscovery::MdnsInfo info;
        if (DeviceDiscovery::parseMdnsReply(input, info)) {
            device.mdnsHost = info.host;
            device.friendlyName = info.friendlyName;
            device.model = info.model;
            device.services = info.services;
        }
        break;
    }
    case 1:
        device.netbiosName = DeviceDiscovery::parseNetbiosStatus(input);
        break;
    case 2:
        for (const auto &entry : DeviceDiscovery::parseArpTable(input, QStringLiteral("wlan0"))) {
            device.mac = entry.mac;
            device.randomMac = DeviceDiscovery::isRandomMac(entry.mac);
        }
        break;
    case 3:
        (void)DeviceDiscovery::parseDefaultGateway(input, QStringLiteral("wlan0"));
        break;
    }
    // The vendor database reads the same IEEE text format from disk.
    DeviceDiscovery::OuiDatabase oui;
    oui.parse(input);
    device.vendor = oui.vendor(device.mac);
    (void)DeviceDiscovery::classify(device);
    (void)device.displayName();
    return 0;
}
