// SPDX-License-Identifier: GPL-3.0-or-later
// Through the HID driver of Windows, which needs no installation.
#include "analyzerport.h"

#include <KLocalizedString>

#include <QLoggingCategory>
#include <QRegularExpression>

#include <algorithm>

#include <windows.h>

#include <hidsdi.h>
#include <setupapi.h>

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(lcAnalyzerPort, "signalsquirrel.analyzer.port", QtWarningMsg)

namespace
{
class HidPort : public AnalyzerPort
{
public:
    explicit HidPort(const WiSpy::Device &device)
        : m_device(device)
    {
    }
    HidPort(const HidPort &) = delete;
    HidPort &operator=(const HidPort &) = delete;

    ~HidPort() override
    {
        if (m_pending) {
            CancelIoEx(m_handle, &m_overlapped);
            DWORD size = 0;
            GetOverlappedResult(m_handle, &m_overlapped, &size, TRUE);
        }
        if (m_overlapped.hEvent) {
            CloseHandle(m_overlapped.hEvent);
        }
        if (m_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(m_handle);
        }
    }

    bool open(QString *error) override
    {
        m_handle = CreateFileW(reinterpret_cast<LPCWSTR>(m_device.path.utf16()),
                               GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr,
                               OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED,
                               nullptr);
        if (m_handle == INVALID_HANDLE_VALUE) {
            const DWORD code = GetLastError();
            *error = code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED ? i18n("Another program is using the analyser.")
                                                                                    : i18n("The analyser cannot be opened: %1", qt_error_string(int(code)));
            return false;
        }
        m_overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        PHIDP_PREPARSED_DATA parsed = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetPreparsedData(m_handle, &parsed)) {
            HidP_GetCaps(parsed, &caps);
            HidD_FreePreparsedData(parsed);
        }
        qCDebug(lcAnalyzerPort) << "report sizes: input" << caps.InputReportByteLength << "feature" << caps.FeatureReportByteLength;
        m_inputSize = std::max<int>(caps.InputReportByteLength, 65);
        m_featureSize = caps.FeatureReportByteLength;
        HidD_SetNumInputBuffers(m_handle, 128);
        return true;
    }

    bool sendFeature(const QByteArray &report, QString *error) override
    {
        QByteArray data = report;
        if (data.size() < m_featureSize) {
            data.append(m_featureSize - data.size(), '\0');
        }
        if (!HidD_SetFeature(m_handle, data.data(), ULONG(data.size()))) {
            setError(GetLastError(), error);
            return false;
        }
        return true;
    }

    QByteArray poll(QString *error) override
    {
        QByteArray data(std::max(m_featureSize, 9), '\0');
        if (!HidD_GetFeature(m_handle, data.data(), ULONG(data.size()))) {
            setError(GetLastError(), error);
            return {};
        }
        return data.mid(1, 8); // Windows puts a report number in front
    }

    QByteArray read(int timeoutMs, QString *error) override
    {
        DWORD size = 0;
        if (!m_pending) {
            m_buffer.fill('\0', m_inputSize);
            ResetEvent(m_overlapped.hEvent);
            if (!ReadFile(m_handle, m_buffer.data(), DWORD(m_buffer.size()), nullptr, &m_overlapped) && GetLastError() != ERROR_IO_PENDING) {
                setError(GetLastError(), error);
                return {};
            }
            m_pending = true;
        }
        if (WaitForSingleObject(m_overlapped.hEvent, DWORD(timeoutMs)) == WAIT_TIMEOUT) {
            return {};
        }
        m_pending = false;
        if (!GetOverlappedResult(m_handle, &m_overlapped, &size, FALSE)) {
            setError(GetLastError(), error);
            return {};
        }
        // Without report numbers Windows puts a zero in front.
        return size == 65 && m_buffer.at(0) == 0 ? m_buffer.mid(1, 64) : m_buffer.left(size);
    }

private:
    static void setError(DWORD code, QString *error)
    {
        *error = code == ERROR_DEVICE_NOT_CONNECTED || code == ERROR_GEN_FAILURE ? i18n("The analyser was unplugged.")
                                                                                 : i18n("The analyser stopped: %1", qt_error_string(int(code)));
    }

    WiSpy::Device m_device;
    HANDLE m_handle = INVALID_HANDLE_VALUE;
    OVERLAPPED m_overlapped{};
    QByteArray m_buffer;
    int m_inputSize = 65;
    int m_featureSize = 0;
    bool m_pending = false;
};

QList<WiSpy::Device> hidDevices()
{
    QList<WiSpy::Device> result;
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO list = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (list == INVALID_HANDLE_VALUE) {
        return result;
    }
    static const QRegularExpression ids(u"vid_([0-9a-f]{4})&pid_([0-9a-f]{4})"_s, QRegularExpression::CaseInsensitiveOption);
    SP_DEVICE_INTERFACE_DATA item{};
    item.cbSize = sizeof(item);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(list, nullptr, &guid, i, &item); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(list, &item, nullptr, 0, &size, nullptr);
        if (size < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }
        QByteArray buffer(qsizetype(size), '\0');
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(list, &item, detail, size, nullptr, nullptr)) {
            continue;
        }
        WiSpy::Device d;
        d.path = QString::fromWCharArray(detail->DevicePath);
        const auto match = ids.match(d.path);
        d.vendorId = match.captured(1).toUShort(nullptr, 16);
        d.productId = match.captured(2).toUShort(nullptr, 16);
        if (match.hasMatch() && WiSpy::isWiSpy(d.vendorId, d.productId)) {
            result << d;
        }
    }
    SetupDiDestroyDeviceInfoList(list);
    return result;
}
}

AnalyzerBackend AnalyzerBackend::system()
{
    return {hidDevices, [](const WiSpy::Device &device) -> std::unique_ptr<AnalyzerPort> {
                return std::make_unique<HidPort>(device);
            }};
}
