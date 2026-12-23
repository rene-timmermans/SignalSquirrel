// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "analyzerport.h"

#include <QThread>

#include <atomic>

// Reads a spectrum analyser in a thread of its own, from construction plus
// start() until stop() or an error.
class AnalyzerReader : public QThread
{
    Q_OBJECT
public:
    AnalyzerReader(const AnalyzerBackend &backend, const WiSpy::Device &device, Band band, QObject *parent = nullptr);
    ~AnalyzerReader() override;

    void stop();
    // No report for this long means that something is wrong.
    void setSilenceTimeout(int ms);

Q_SIGNALS:
    void sweepReady(const Sweep &sweep);
    // A sentence for the user; the reader has stopped.
    void failed(const QString &message);

protected:
    void run() override;

private:
    void deliver(const Sweep &sweep);

    AnalyzerBackend m_backend;
    WiSpy::Device m_device;
    Band m_band;
    int m_silenceMs = 5000;
    std::atomic_bool m_stop = false;
    // Sweeps on their way to the receiver.
    std::shared_ptr<std::atomic_int> m_queued = std::make_shared<std::atomic_int>(0);
};
