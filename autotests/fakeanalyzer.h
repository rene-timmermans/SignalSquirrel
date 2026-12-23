// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "analyzerport.h"

#include <QThread>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <cmath>

// A Wi-Spy that only exists in memory: a network on channel 1 and a
// microwave oven around channel 9, over a little noise.
struct FakeAnalyzer {
    struct State {
        QString openError;
        QList<QByteArray> commands;
        std::atomic_bool silent = false;
        std::atomic_bool unplugged = false;
        std::atomic_int open = 0;
    };

    QList<WiSpy::Device> devices;
    std::shared_ptr<State> state = std::make_shared<State>();

    AnalyzerBackend backend()
    {
        return {[this] {
                    return devices;
                },
                [s = state](const WiSpy::Device &device) -> std::unique_ptr<AnalyzerPort> {
                    return std::make_unique<Port>(s, device);
                }};
    }

    // The reports of one sweep, as the device sends them.
    static QList<QByteArray> reports(WiSpy::Protocol protocol, const WiSpy::Profile &profile, const QList<quint8> &raw)
    {
        QList<QByteArray> result;
        const int size = protocol == WiSpy::Protocol::Original ? 8 : 64;
        const int offset = protocol == WiSpy::Protocol::Original ? 1 : protocol == WiSpy::Protocol::Classic24x ? 9 : protocol == WiSpy::Protocol::V1 ? 3 : 5;
        for (qsizetype at = 0; at < raw.size(); at += size - offset) {
            QByteArray report(size, '\0');
            auto *bytes = reinterpret_cast<uchar *>(report.data());
            const auto count = std::min<qsizetype>(size - offset, raw.size() - at);
            if (protocol == WiSpy::Protocol::Original) {
                bytes[0] = uchar(at);
            } else if (protocol == WiSpy::Protocol::Classic24x) {
                qToLittleEndian(quint32(profile.startKhz + at * profile.resolutionHz / 1000), bytes + 1);
                bytes[8] = uchar(count);
            } else {
                qToLittleEndian(quint16(at), bytes + 1);
            }
            std::copy_n(raw.constData() + at, count, bytes + offset);
            result << report;
        }
        return result;
    }

    static QList<quint8> signalsAt(WiSpy::Protocol protocol, const WiSpy::Profile &profile, int number)
    {
        QList<quint8> raw;
        for (int i = 0; i < profile.samples; ++i) {
            const double mhz = (profile.startKhz + double(i) * profile.resolutionHz / 1000) / 1000;
            const int noise = (i * 7 + number * 13) % 11;
            double dbm = -104 + noise * 0.6;
            if (std::abs(mhz - 2412) < 8.5 && number % 3 != 0) {
                dbm = -52 - noise;
            }
            const double oven = 2452 + 8 * std::sin(number / 9.0);
            if (number % 40 < 25 && std::abs(mhz - oven) < 9) {
                dbm = std::max(dbm, -38 - 3.5 * std::abs(mhz - oven) - noise);
            }
            const double value = protocol == WiSpy::Protocol::Original ? (dbm + 97) / 1.5 : (dbm + 134) * 2;
            raw << quint8(std::clamp(value, 0.0, 222.0));
        }
        return raw;
    }

private:
    class Port : public AnalyzerPort
    {
    public:
        Port(const std::shared_ptr<State> &state, const WiSpy::Device &device)
            : m_state(state)
            , m_protocol(WiSpy::protocolOf(device))
            , m_band24(WiSpy::profileFor(device, Band::Band24))
            , m_band5(WiSpy::profileFor(device, Band::Band5))
            , m_profile(m_band24)
        {
            ++m_state->open;
        }
        ~Port() override
        {
            --m_state->open;
        }
        bool open(QString *error) override
        {
            *error = m_state->openError;
            return error->isEmpty();
        }
        bool sendFeature(const QByteArray &report, QString *) override
        {
            m_state->commands << report;
            if (m_band5.isValid() && WiSpy::commands(m_protocol, m_band5).last() == report) {
                m_profile = m_band5;
            }
            return true;
        }
        QByteArray read(int timeoutMs, QString *error) override
        {
            if (m_state->unplugged) {
                *error = QStringLiteral("unplugged");
                return {};
            }
            if (m_state->silent) {
                QThread::msleep(ulong(std::min(timeoutMs, 10)));
                return {};
            }
            if (m_waiting.isEmpty()) {
                QThread::msleep(5);
                m_waiting = reports(m_protocol, m_profile, signalsAt(m_protocol, m_profile, m_number++));
            }
            return m_waiting.takeFirst();
        }
        QByteArray poll(QString *error) override
        {
            return read(10, error);
        }

    private:
        std::shared_ptr<State> m_state;
        WiSpy::Protocol m_protocol;
        WiSpy::Profile m_band24;
        WiSpy::Profile m_band5;
        WiSpy::Profile m_profile;
        QList<QByteArray> m_waiting;
        int m_number = 0;
    };
};
