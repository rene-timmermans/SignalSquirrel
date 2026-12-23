// SPDX-License-Identifier: GPL-3.0-or-later
#include "diagnostics.h"
#include "heatmap.h"

#include <KLocalizedString>

#include <QHash>
#include <QSet>

using namespace Qt::StringLiterals;

namespace
{
// Several access points means several radios in one band: a single dual band
// access point has a BSSID per band but nothing to roam to.
bool severalAccessPoints(const QList<BssInfo> &bsses)
{
    QHash<Band, QSet<QString>> radios;
    for (const auto &b : bsses) {
        auto &set = radios[bandFromFrequency(b.freqMhz)];
        set.insert(b.bssid.size() == 17 ? QString::number(b.freqMhz) + b.bssid.mid(3).toLower() : b.bssid);
        if (set.size() > 1) {
            return true;
        }
    }
    return false;
}

void checkSsid(const QString &ssid, const QList<BssInfo> &bsses, QList<Finding> &out)
{
    const int total = int(bsses.size());
    int rrm = 0;
    int neighbor = 0;
    int btm = 0;
    int ft = 0;
    int mdieWithoutFt = 0;
    int ftAkmWithoutMdie = 0;
    QSet<int> domains;
    QSet<QString> securities;
    bool enterprise = false;
    bool secured = false;

    for (const auto &b : bsses) {
        rrm += b.rrm;
        neighbor += b.rrmNeighborReport;
        btm += b.btm;
        ft += b.ft();
        if (b.mdiePresent && !b.ftAkm) {
            ++mdieWithoutFt;
        }
        if (b.ftAkm && !b.mdiePresent) {
            ++ftAkmWithoutMdie;
        }
        if (b.mdiePresent) {
            domains.insert(b.mobilityDomain);
        }
        securities.insert(b.securityLabel());
        secured |= b.rsn || b.wpa1;
        if (b.securityLabel().contains(u"Enterprise"_s)) {
            enterprise = true;
        }
        if (b.channelUtilization >= 70) {
            out << Finding{Finding::Warning,
                           b.bssid,
                           i18n("High channel utilisation (%1%)", b.channelUtilization),
                           i18n("The access point reports %1% airtime in use on channel %2. Roaming decisions and throughput suffer on "
                                "congested channels.",
                                b.channelUtilization,
                                b.channel)};
        }
    }

    const bool multi = severalAccessPoints(bsses);
    auto featureCheck = [&](int count, const QString &name, const QString &missingMeaning) {
        if (count == total) {
            out << Finding{Finding::Ok, ssid, i18n("%1 advertised by all %2 access points", name, total), {}};
        } else if (count == 0) {
            if (multi) {
                out << Finding{Finding::Info, ssid, i18n("%1 not advertised", name), missingMeaning};
            }
        } else {
            out << Finding{Finding::Warning,
                           ssid,
                           i18n("%1 inconsistent: %2 of %3 access points", name, count, total),
                           i18n("Access points broadcasting the same SSID should share one roaming configuration. Clients that "
                                "pick a BSS without it behave differently after a roam.")};
        }
    };

    featureCheck(rrm,
                 i18n("802.11k (Radio Resource Measurement)"),
                 i18n("Clients cannot request a neighbour report and must scan every channel before roaming, which makes roams slower."));
    if (rrm > 0 && neighbor < rrm) {
        out << Finding{Finding::Warning,
                       ssid,
                       i18n("802.11k without neighbour reports on %1 access points", rrm - neighbor),
                       i18n("RM capabilities are advertised, but the Neighbor Report bit is off. Most clients only benefit from 11k "
                            "through neighbour reports.")};
    }
    featureCheck(btm,
                 i18n("802.11v (BSS Transition Management)"),
                 i18n("The network cannot steer clients to a better access point; clients decide entirely on their own."));

    if (mdieWithoutFt > 0) {
        out << Finding{Finding::Error,
                       ssid,
                       i18n("Mobility Domain present without an FT key management suite"),
                       i18n("%1 access points send a Mobility Domain element but offer no FT-PSK/FT-SAE/FT-802.1X AKM. Clients "
                            "cannot use Fast Transition.",
                            mdieWithoutFt)};
    }
    if (ftAkmWithoutMdie > 0) {
        out << Finding{Finding::Error,
                       ssid,
                       i18n("FT key management without Mobility Domain element"),
                       i18n("%1 access points offer an FT AKM but no Mobility Domain element. This is invalid and can break "
                            "association for some clients.",
                            ftAkmWithoutMdie)};
    }
    if (domains.size() > 1) {
        QStringList ids;
        for (int d : std::as_const(domains)) {
            ids << mobilityDomainText(d);
        }
        ids.sort();
        out << Finding{Finding::Warning,
                       ssid,
                       i18n("Multiple mobility domains (%1)", ids.join(u", "_s)),
                       i18n("Fast Transition only works between access points in the same mobility domain. Roams across domains "
                            "fall back to a full authentication.")};
    }
    if (ft == 0 && multi && secured) {
        out << Finding{enterprise ? Finding::Warning : Finding::Info,
                       ssid,
                       i18n("802.11r (Fast Transition) not enabled"),
                       enterprise ? i18n("Every roam requires a full 802.1X/EAP exchange with the RADIUS server, typically "
                                         "taking hundreds of milliseconds. Voice and video calls will notice this.")
                                  : i18n("Each roam needs a full 4-way handshake. Usually acceptable for PSK, noticeable for "
                                         "real-time traffic.")};
    } else if (ft > 0 && ft == total) {
        out << Finding{Finding::Ok, ssid, i18n("802.11r advertised by all %1 access points", total), {}};
    } else if (ft > 0) {
        out << Finding{Finding::Warning,
                       ssid,
                       i18n("802.11r inconsistent: %1 of %2 access points", ft, total),
                       i18n("Clients roaming to an access point without FT need a full authentication.")};
    }

    if (securities.size() > 1) {
        QStringList labels(securities.cbegin(), securities.cend());
        labels.sort();
        out << Finding{Finding::Warning,
                       ssid,
                       i18n("Mixed security settings"),
                       i18n("Access points advertise different security: %1. Clients may refuse to roam between them.", labels.join(u"; "_s))};
    }
}
} // namespace

QList<Finding> Diagnostics::analyse(const QHash<QString, BssInfo> &catalogue,
                                    const QList<MeasurementPoint> &points,
                                    const QList<RoamRecord> &roams,
                                    const QList<StickyWarning> &sticky,
                                    double coverageThresholdDbm)
{
    QList<Finding> out;

    QHash<QString, QList<BssInfo>> bySsid;
    for (const auto &b : catalogue) {
        if (!b.ssid.isEmpty()) {
            bySsid[b.ssid] << b;
        }
    }
    QStringList ssids = bySsid.keys();
    ssids.sort(Qt::CaseInsensitive);
    for (const auto &ssid : std::as_const(ssids)) {
        checkSsid(ssid, bySsid.value(ssid), out);
    }

    // Coverage and roaming overlap from survey points
    if (!points.isEmpty()) {
        // Per point only the networks heard there, so the work grows with the
        // number of samples and not with networks times points.
        struct Coverage {
            int heard = 0;
            int weak = 0;
            int noCandidate = 0;
        };
        QHash<QString, Coverage> coverage;
        int seen = 0;
        for (const auto &p : points) {
            if (p.samples.isEmpty()) {
                continue; // the scan found nothing at all: no information about this spot
            }
            ++seen;
            QHash<QString, MeasurementPoint> heardHere;
            for (const auto &sample : p.samples) {
                if (!sample.ssid.isEmpty()) {
                    heardHere[sample.ssid].samples << sample;
                }
            }
            for (auto it = heardHere.cbegin(); it != heardHere.cend(); ++it) {
                Heatmap::Settings s;
                s.ssid = it.key();
                s.metric = Heatmap::Metric::StrongestSignal;
                const double best = Heatmap::valueAt(*it, s);
                if (std::isnan(best)) {
                    continue;
                }
                Coverage &c = coverage[it.key()];
                ++c.heard;
                if (best < coverageThresholdDbm) {
                    ++c.weak;
                }
                s.metric = Heatmap::Metric::SecondSignal;
                if (Heatmap::valueAt(*it, s) < -75) {
                    ++c.noCandidate;
                }
            }
        }
        for (const auto &ssid : std::as_const(ssids)) {
            if (seen < 3) {
                break;
            }
            const Coverage c = coverage.value(ssid);
            // Where the network was not received: the weakest coverage there is.
            const int notHeard = seen - c.heard;
            const int weak = c.weak + notHeard;
            const int noCandidate = c.noCandidate;
            if (weak > 0) {
                out << Finding{weak * 5 > seen ? Finding::Error : Finding::Warning,
                               ssid,
                               i18np("Weak coverage at %2 of %1 measurement point", "Weak coverage at %2 of %1 measurement points", seen, weak),
                               notHeard > 0 ? i18np("The strongest access point is below %2 dBm there. At %1 point the network was not received at all.",
                                                    "The strongest access point is below %2 dBm there. At %1 points the network was not received at all.",
                                                    notHeard,
                                                    boundedRound(coverageThresholdDbm))
                                            : i18n("The strongest access point is below %1 dBm there.", boundedRound(coverageThresholdDbm))};
            } else {
                out << Finding{Finding::Ok, ssid, i18n("Coverage above %1 dBm at all %2 measurement points", boundedRound(coverageThresholdDbm), seen), {}};
            }
            if (severalAccessPoints(bySsid.value(ssid)) && noCandidate * 2 > seen) {
                out << Finding{Finding::Info,
                               ssid,
                               i18n("Little roaming overlap (%1 of %2 points)", noCandidate, seen),
                               i18n("At these points no second access point is stronger than -75 dBm. Clients have no roaming "
                                    "candidate until the current link is already poor.")};
            }
        }
    }

    // Roaming behaviour
    const QString roaming = i18nc("@item scope of a finding", "Roaming");
    int ok = 0;
    qint64 sum = 0;
    int timed = 0;
    const RoamRecord *previous = nullptr;
    QSet<QString> pingPongPairs;
    for (int i = 0; i < roams.size(); ++i) {
        const auto &r = roams[i];
        if (!r.success) {
            out << Finding{Finding::Error, roaming, i18n("Roam to %1 failed", r.toBssid.isEmpty() ? i18n("unknown access point") : r.toBssid), r.note};
            continue;
        }
        ++ok;
        if (r.durationMs >= 0) {
            sum += r.durationMs;
            ++timed;
        }
        if (r.hardRoam) {
            out << Finding{Finding::Warning,
                           roaming,
                           i18n("Hard roam %1 → %2", r.fromBssid, r.toBssid),
                           i18n("The connection was lost (reason %1) before the client associated again.", r.reasonCode)};
        } else if (r.durationMs > 100 && r.authAlgorithm != 2) {
            out << Finding{Finding::Warning,
                           roaming,
                           i18n("Slow roam (%1 ms) %2 → %3", r.durationMs, r.fromBssid, r.toBssid),
                           i18n("Method: %1. Roams above 100 ms are audible in voice calls; 802.11r would remove the full "
                                "authentication.",
                                r.methodLabel())};
        }
        // Ping-pong (SSQ-001): this roam reverses the previous successful one within 30 s.
        if (previous && !r.fromBssid.isEmpty() && !r.toBssid.isEmpty() && previous->fromBssid == r.toBssid && previous->toBssid == r.fromBssid) {
            const qint64 gap =
                (r.monotonicMs != 0 && previous->monotonicMs != 0) ? r.monotonicMs - previous->monotonicMs : r.timestampMs - previous->timestampMs;
            const QString pair = std::min(r.fromBssid, r.toBssid) + QLatin1Char('|') + std::max(r.fromBssid, r.toBssid);
            if (gap >= 0 && gap < 30000 && !pingPongPairs.contains(pair)) {
                pingPongPairs.insert(pair);
                out << Finding{Finding::Warning,
                               roaming,
                               i18n("Ping-pong roaming between %1 and %2", r.fromBssid, r.toBssid),
                               i18n("The client roamed back and forth within 30 seconds. Check for equal signal levels and overly "
                                    "aggressive roaming thresholds.")};
            }
        }
        previous = &r;
    }
    if (ok > 0) {
        out << Finding{Finding::Info,
                       roaming,
                       timed > 0 ? i18np("%1 roam, average %2 ms", "%1 roams, average %2 ms", ok, sum / timed) : i18np("%1 roam", "%1 roams", ok),
                       {}};
    }
    for (const auto &w : sticky) {
        out << Finding{Finding::Warning,
                       roaming,
                       i18n("Sticky client on %1 (%2 dBm)", w.currentBssid, boundedRound(w.currentSignalDbm)),
                       i18n("%1 was %2 dB stronger (%3 dBm) but the client did not roam. Consider 802.11v steering or minimum "
                            "RSSI on the access points.",
                            w.betterBssid,
                            boundedRound(w.betterSignalDbm - w.currentSignalDbm),
                            boundedRound(w.betterSignalDbm))};
    }

    std::stable_sort(out.begin(), out.end(), [](const Finding &a, const Finding &b) {
        return a.severity > b.severity;
    });
    return out;
}
