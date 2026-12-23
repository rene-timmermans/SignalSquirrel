// SPDX-License-Identifier: GPL-3.0-or-later
#include "wispy.h"

#include <QtEndian>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace WiSpy
{
namespace
{
constexpr quint16 MetaGeek = 0x1dd5;

struct Model {
    quint16 vendorId;
    quint16 productId;
    const char *name;
    Protocol protocol;
    bool band5;
};
// The 900x and 950x are left out of the supported ones: no Wi-Fi band in reach.
constexpr Model Models[] = {
    {0x04b4, 0x0bad, "Wi-Spy", Protocol::Original, false},
    {0x1781, 0x083e, "Wi-Spy", Protocol::Original, false},
    {0x1781, 0x083f, "Wi-Spy 24x", Protocol::Classic24x, false},
    {MetaGeek, 0x2400, "Wi-Spy 24i", Protocol::V2, false},
    {MetaGeek, 0x2410, "Wi-Spy 24x2", Protocol::V2, false},
    {MetaGeek, 0x5000, "Wi-Spy DBx", Protocol::V1, true},
    {MetaGeek, 0x5001, "Wi-Spy DBx2", Protocol::V2, true},
    {MetaGeek, 0x5002, "Wi-Spy DBx3", Protocol::V2, true},
    {MetaGeek, 0x0900, "Wi-Spy 900x", Protocol::Unsupported, false},
    {MetaGeek, 0x0950, "Wi-Spy 950x", Protocol::Unsupported, false},
};

const Model *find(quint16 vendorId, quint16 productId)
{
    const auto it = std::find_if(std::begin(Models), std::end(Models), [&](const Model &m) {
        return m.vendorId == vendorId && m.productId == productId;
    });
    return it == std::end(Models) ? nullptr : it;
}

template<typename T>
void append(QByteArray &out, T value, int bytes = sizeof(T))
{
    const T little = qToLittleEndian(value);
    out.append(reinterpret_cast<const char *>(&little), bytes);
}

QByteArray command(quint8 id, int sequence, const QByteArray &payload)
{
    QByteArray out;
    out.append(char(0x53));
    out.append(char(id));
    out.append(char((sequence & 0x3) << 5 | (payload.size() & 0x1f)));
    return out + payload;
}

float toDbm(Protocol protocol, quint8 raw)
{
    return protocol == Protocol::Original ? -97.0f + 1.5f * raw : -134.0f + 0.5f * raw;
}
}

bool isWiSpy(quint16 vendorId, quint16 productId)
{
    return vendorId == MetaGeek || find(vendorId, productId);
}

Protocol protocolOf(const Device &device)
{
    const Model *model = find(device.vendorId, device.productId);
    return model ? model->protocol : Protocol::Unsupported;
}

QString nameOf(const Device &device)
{
    if (const Model *model = find(device.vendorId, device.productId)) {
        return QString::fromLatin1(model->name);
    }
    return u"Wi-Spy (%1:%2)"_s.arg(device.vendorId, 4, 16, QLatin1Char('0')).arg(device.productId, 4, 16, QLatin1Char('0'));
}

QList<Band> bandsOf(const Device &device)
{
    const Model *model = find(device.vendorId, device.productId);
    if (!model || model->protocol == Protocol::Unsupported) {
        return {};
    }
    return model->band5 ? QList<Band>{Band::Band24, Band::Band5} : QList<Band>{Band::Band24};
}

Profile profileFor(const Device &device, Band band)
{
    if (!bandsOf(device).contains(band)) {
        return {};
    }
    const Protocol protocol = protocolOf(device);
    if (protocol == Protocol::Original) {
        return {2400000, 1000000, 0, 83, 0};
    }
    if (protocol == Protocol::Classic24x) {
        return {2399938, 327942, 0, 256, 0};
    }
    // The first version counts samples per point, later ones a dwell time.
    const int dwell = protocol == Protocol::V1 ? 4 : 100;
    if (band == Band::Band5) {
        return {5150000, 1497070, 428000, 458, dwell}; // up to 5836 MHz
    }
    return {2400000, 333300, 200000, 285, dwell}; // up to 2495 MHz
}

QList<QByteArray> commands(Protocol protocol, const Profile &profile)
{
    if (protocol == Protocol::Classic24x) {
        // Carrier, step and bandwidth in the units of the radio chip; these
        // belong to the one profile of this model.
        QByteArray out;
        out.append(char(0x02));
        append(out, quint32(0x58e2f8), 3);
        out.append(char(0x8e)); // step mantissa and exponent
        out.append(char(0x03));
        out.append(char(0x05)); // bandwidth and averaging
        out.append(char(0x01));
        out.append(char(255)); // steps
        out.append(char(6)); // readings per step
        append(out, quint32(profile.startKhz));
        append(out, quint32(profile.resolutionHz), 3);
        return {out};
    }
    if (protocol != Protocol::V1 && protocol != Protocol::V2) {
        return {};
    }
    QByteArray settings;
    append(settings, quint32(profile.startKhz));
    append(settings, quint32(profile.resolutionHz));
    append(settings, quint32(profile.filterHz));
    append(settings, quint16(profile.samples));
    settings.append(char(profile.dwell));
    if (protocol == Protocol::V2) {
        settings.append(char(1)); // dither steps
        settings.append(char(0));
    }
    return {command(0x89, 0, {}), command(0x10, 1, settings)};
}

Decoder::Decoder(Protocol protocol, const Profile &profile)
    : m_protocol(protocol)
    , m_profile(profile)
{
    m_sweep.startKhz = profile.startKhz;
    m_sweep.resolutionHz = profile.resolutionHz;
    m_sweep.dbm.resize(profile.samples);
}

bool Decoder::add(const QByteArray &report)
{
    const auto *raw = reinterpret_cast<const uchar *>(report.constData());
    bool first = false;
    qsizetype offset = 0;
    qsizetype count = 0;
    switch (m_protocol) {
    case Protocol::Original:
        if (report.size() < 8) {
            return false;
        }
        first = raw[0] == 0;
        offset = 1;
        count = 7;
        break;
    case Protocol::Classic24x:
        if (report.size() < 9) {
            return false;
        }
        first = qFromLittleEndian<quint32>(raw + 1) == quint32(m_profile.startKhz);
        offset = 9;
        count = std::min<qsizetype>(raw[8], report.size() - offset);
        break;
    case Protocol::V1:
    case Protocol::V2:
        offset = m_protocol == Protocol::V1 ? 3 : 5;
        if (report.size() < 64) {
            return false;
        }
        first = qFromLittleEndian<quint16>(raw + 1) == 0;
        count = 64 - offset;
        break;
    case Protocol::Unsupported:
        return false;
    }

    if (first) {
        m_position = 0;
    } else if (m_position < 0) {
        return false;
    } else if (m_protocol == Protocol::Original) {
        m_position = raw[0]; // says itself where it belongs
    }
    for (qsizetype i = 0; i < count && m_position < m_sweep.dbm.size(); ++i) {
        m_sweep.dbm[m_position++] = toDbm(m_protocol, raw[offset + i]);
    }
    if (m_position < m_sweep.dbm.size()) {
        return false;
    }
    m_position = -1;
    return !m_sweep.dbm.isEmpty();
}

const Sweep &Decoder::sweep() const
{
    return m_sweep;
}
}
