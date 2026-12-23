// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QString>

// One pass over a band: signal strength per frequency step.
struct Sweep {
    int startKhz = 0;
    int resolutionHz = 0;
    QList<float> dbm;

    double mhzAt(qsizetype i) const
    {
        return (startKhz + double(i) * resolutionHz / 1000) / 1000;
    }
};
Q_DECLARE_METATYPE(Sweep)

// The Wi-Spy USB spectrum analysers of MetaGeek: which models there are, how
// to configure them and how to read their reports. No I/O here, see
// analyzerport.h. The protocol is known from the open source Spectrum-Tools
// (spectools) by Mike Kershaw, written with documentation from MetaGeek.
namespace WiSpy
{
enum class Protocol {
    Unsupported,
    Original, // first generation: polled, 1 MHz steps
    Classic24x, // first 24x
    V1, // DBx
    V2, // 24i, 24x second version, DBx second and third version
};

struct Device {
    QString path; // identifies the device to the operating system
    quint16 vendorId = 0;
    quint16 productId = 0;

    bool operator==(const Device &) const = default;
};

// Any device of the maker counts, also a model this program does not know.
bool isWiSpy(quint16 vendorId, quint16 productId);
Protocol protocolOf(const Device &device);
QString nameOf(const Device &device);
QList<Band> bandsOf(const Device &device);

struct Profile {
    int startKhz = 0;
    int resolutionHz = 0;
    int filterHz = 0;
    int samples = 0;
    int dwell = 0;

    bool isValid() const
    {
        return samples > 0;
    }
};
Profile profileFor(const Device &device, Band band);

// The feature reports that make the device sweep this profile, in order.
QList<QByteArray> commands(Protocol protocol, const Profile &profile);

// Collects reports until a sweep is complete.
class Decoder
{
public:
    Decoder() = default;
    Decoder(Protocol protocol, const Profile &profile);

    // True when this report completed a sweep.
    bool add(const QByteArray &report);
    const Sweep &sweep() const;

private:
    Protocol m_protocol = Protocol::Unsupported;
    Profile m_profile;
    Sweep m_sweep;
    qsizetype m_position = -1; // -1: waiting for the start of a sweep
};
}
