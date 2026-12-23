// SPDX-License-Identifier: GPL-3.0-or-later
#include "analyzerreader.h"

#include <KLocalizedString>

#include <QElapsedTimer>
#include <QLoggingCategory>

// Start with QT_LOGGING_RULES="signalsquirrel.analyzer*=true" to see what a
// device that does not work sends.
Q_LOGGING_CATEGORY(lcAnalyzer, "signalsquirrel.analyzer", QtWarningMsg)

namespace
{
constexpr int ReadTimeoutMs = 100;
constexpr int PollIntervalMs = 7;
constexpr int LoggedReports = 20;
constexpr int MaxQueued = 10;
}

AnalyzerReader::AnalyzerReader(const AnalyzerBackend &backend, const WiSpy::Device &device, Band band, QObject *parent)
    : QThread(parent)
    , m_backend(backend)
    , m_device(device)
    , m_band(band)
{
    qRegisterMetaType<Sweep>();
}

AnalyzerReader::~AnalyzerReader()
{
    stop();
}

void AnalyzerReader::stop()
{
    m_stop = true;
    wait();
}

void AnalyzerReader::setSilenceTimeout(int ms)
{
    m_silenceMs = ms;
}

void AnalyzerReader::deliver(const Sweep &sweep)
{
    // A window that cannot keep up skips sweeps instead of falling behind.
    if (*m_queued >= MaxQueued) {
        return;
    }
    ++*m_queued;
    Q_EMIT sweepReady(sweep);
    QMetaObject::invokeMethod(
        this,
        [queued = m_queued] {
            --*queued;
        },
        Qt::QueuedConnection);
}

void AnalyzerReader::run()
{
    const auto protocol = WiSpy::protocolOf(m_device);
    const auto profile = WiSpy::profileFor(m_device, m_band);
    qCDebug(lcAnalyzer) << WiSpy::nameOf(m_device) << m_device.path << "start" << profile.startKhz << "step" << profile.resolutionHz << "samples"
                        << profile.samples;
    if (!profile.isValid()) {
        return;
    }
    QString error;
    const auto port = m_backend.open(m_device);
    if (!port || !port->open(&error)) {
        Q_EMIT failed(error);
        return;
    }
    const auto commands = WiSpy::commands(protocol, profile);
    for (const auto &command : commands) {
        qCDebug(lcAnalyzer) << "send" << command.toHex(' ');
        if (!port->sendFeature(command, &error)) {
            Q_EMIT failed(error);
            return;
        }
    }
    WiSpy::Decoder decoder(protocol, profile);
    QElapsedTimer silence;
    silence.start();
    int logged = 0;
    while (!m_stop) {
        const bool polled = protocol == WiSpy::Protocol::Original;
        const QByteArray report = polled ? port->poll(&error) : port->read(ReadTimeoutMs, &error);
        if (!error.isEmpty()) {
            Q_EMIT failed(error);
            return;
        }
        if (!report.isEmpty()) {
            silence.restart();
            if (logged < LoggedReports) {
                ++logged;
                qCDebug(lcAnalyzer) << "received" << report.toHex(' ');
            }
            if (decoder.add(report)) {
                deliver(decoder.sweep());
            }
        } else if (silence.elapsed() > m_silenceMs) {
            Q_EMIT failed(i18n("The analyser does not send any measurements. Unplug it and plug it in again."));
            return;
        }
        if (polled) {
            msleep(PollIntervalMs);
        }
    }
}
