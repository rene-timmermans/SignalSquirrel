// SPDX-License-Identifier: GPL-3.0-or-later
// nl80211 replies and notifications. Only the kernel (or root) can send these,
// so findings here are robustness issues against driver bugs.
#include "channelload.h"
#include "connectionanalysis.h"
#include "nl80211.h"

#include <linux/nl80211.h>
#include <netlink/genl/genl.h>

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1) {
        return 0;
    }
    const int cmd = data[0];
    const size_t payload = size - 1;

    nl_msg *msg = nlmsg_alloc_size(NLMSG_HDRLEN + GENL_HDRLEN + NLMSG_ALIGN(payload) + NLMSG_ALIGNTO);
    if (!msg) {
        return 0;
    }
    genlmsg_put(msg, 0, 0, 0x1c, 0, 0, uint8_t(cmd), 0);
    if (payload > 0 && nlmsg_append(msg, const_cast<uint8_t *>(data + 1), payload, NLMSG_ALIGNTO) < 0) {
        nlmsg_free(msg);
        return 0;
    }

    nlattr *tb[NL80211_ATTR_MAX + 1];
    const int parsedCmd = Nl80211::Parse::genlAttributes(msg, tb);
    (void)Nl80211::Parse::interfaceAttrs(tb);
    QList<BssInfo> scan;
    if (auto bss = Nl80211::Parse::scanAttrs(tb)) {
        (void)bss->securityLabel();
        scan << *bss;
    }
    StationInfo station;
    Nl80211::Parse::stationAttrs(tb, station);
    // The analysis turns the link rates into percentages and scores; it must
    // cope with whatever a driver reports, also against a parsed scan entry.
    (void)ConnectionAnalysis::analyse(station, QStringLiteral("fuzz"), scan);
    if (!scan.isEmpty()) {
        station.valid = true;
        station.bssid = scan.first().bssid;
        (void)ConnectionAnalysis::analyse(station, scan.first().ssid, scan, true);
    }
    if (const auto survey = Nl80211::Parse::surveyAttrs(tb)) {
        ChannelLoadHistory history;
        history.add({*survey}, scan, 1);
        history.add({*survey, ChannelSurvey{}}, {}, 2);
        for (const Band band : {Band::Band24, Band::Band5, Band::Band6}) {
            for (const auto &c : history.channels(band)) {
                (void)c.hints();
            }
        }
    }
    MlmeEvent event;
    (void)Nl80211::Parse::eventAttrs(parsedCmd, tb, event);

    nlmsg_free(msg);
    return 0;
}
