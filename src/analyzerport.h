// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wispy.h"

#include <functional>
#include <memory>

// Raw access to a USB spectrum analyser. Used from one thread, and blocking.
class AnalyzerPort
{
public:
    virtual ~AnalyzerPort() = default;

    // On failure the error is a sentence for the user.
    virtual bool open(QString *error) = 0;
    virtual bool sendFeature(const QByteArray &report, QString *error) = 0;
    // Empty with an empty error: nothing arrived in time.
    virtual QByteArray read(int timeoutMs, QString *error) = 0;
    // For the first generation, which only answers when asked.
    virtual QByteArray poll(QString *error) = 0;
};

// Where the devices come from; tests put in their own.
struct AnalyzerBackend {
    std::function<QList<WiSpy::Device>()> devices;
    std::function<std::unique_ptr<AnalyzerPort>(const WiSpy::Device &)> open;

    // The devices of this computer.
    static AnalyzerBackend system();
};
