// SPDX-License-Identifier: GPL-3.0-or-later
// Through the USB file system of the kernel. Not through hidraw: the device
// expects a report number in the request that differs from the one in the data,
// and hidraw always sends the same one twice.
#include "analyzerport.h"

#include <KLocalizedString>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/usb/ch9.h>
#include <linux/usbdevice_fs.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr int ReportSize = 64;
constexpr int CommandTimeoutMs = 1000;
constexpr int Interface = 0;

QByteArray sysAttribute(const QString &dir, const char *name)
{
    QFile file(dir + u'/' + QLatin1StringView(name));
    return file.open(QIODevice::ReadOnly) ? file.read(64).trimmed() : QByteArray();
}

QString systemError(int code)
{
    return QString::fromLocal8Bit(std::strerror(code));
}

class UsbPort : public AnalyzerPort
{
public:
    explicit UsbPort(const WiSpy::Device &device)
        : m_device(device)
    {
    }
    UsbPort(const UsbPort &) = delete;
    UsbPort &operator=(const UsbPort &) = delete;

    ~UsbPort() override
    {
        if (m_fd < 0) {
            return;
        }
        if (m_claimed) {
            for (auto &r : m_requests) {
                if (r.pending) {
                    ::ioctl(m_fd, USBDEVFS_DISCARDURB, r.urb.get());
                }
            }
            void *done = nullptr;
            while (std::any_of(m_requests.cbegin(), m_requests.cend(), [](const Request &r) {
                return r.pending;
            })) {
                // A discarded request always comes back; only then its memory is free.
                if (::ioctl(m_fd, USBDEVFS_REAPURB, &done) < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }
                requestOf(done)->pending = false;
            }
            int number = Interface;
            ::ioctl(m_fd, USBDEVFS_RELEASEINTERFACE, &number);
            // Give the interface back to the driver that had it.
            usbdevfs_ioctl connect{Interface, USBDEVFS_CONNECT, nullptr};
            ::ioctl(m_fd, USBDEVFS_IOCTL, &connect);
        }
        ::close(m_fd);
    }

    bool open(QString *error) override
    {
        m_fd = ::open(QFile::encodeName(m_device.path).constData(), O_RDWR | O_CLOEXEC);
        if (m_fd < 0) {
            const int code = errno;
            *error = code == EACCES || code == EPERM
                ? i18n("No permission to use the analyser. Unplug it and plug it in again; if that does not help, see the handbook.")
                : i18n("The analyser cannot be opened: %1", systemError(code));
            return false;
        }
        usbdevfs_disconnect_claim claim{};
        claim.interface = Interface;
        // Take it from the HID driver, but never from another program.
        claim.flags = USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER;
        std::strcpy(claim.driver, "usbfs");
        if (::ioctl(m_fd, USBDEVFS_DISCONNECT_CLAIM, &claim) < 0) {
            const int code = errno;
            *error = code == EBUSY ? i18n("Another program is using the analyser.") : i18n("The analyser cannot be opened: %1", systemError(code));
            return false;
        }
        m_claimed = true;
        m_endpoint = findEndpoint();
        return true;
    }

    bool sendFeature(const QByteArray &report, QString *error) override
    {
        QByteArray data = report;
        return control(USB_DIR_OUT, 0x09, 0x0302, data, error);
    }

    QByteArray poll(QString *error) override
    {
        QByteArray data(8, '\0');
        return control(USB_DIR_IN, 0x01, 0x0300, data, error) ? data : QByteArray();
    }

    QByteArray read(int timeoutMs, QString *error) override
    {
        for (auto &r : m_requests) {
            if (!r.pending && !submit(r, error)) {
                return {};
            }
        }
        QElapsedTimer timer;
        timer.start();
        while (true) {
            void *done = nullptr;
            if (::ioctl(m_fd, USBDEVFS_REAPURBNDELAY, &done) == 0) {
                Request *r = requestOf(done);
                r->pending = false;
                const int status = r->urb->status;
                if (status == 0) {
                    return QByteArray(r->data.data(), std::clamp(r->urb->actual_length, 0, ReportSize));
                }
                if (status == -EPIPE) {
                    unsigned int endpoint = m_endpoint;
                    ::ioctl(m_fd, USBDEVFS_CLEAR_HALT, &endpoint);
                    return {};
                }
                setError(-status, error);
                return {};
            }
            if (errno == EINTR) {
                continue;
            }
            if (errno != EAGAIN) {
                setError(errno, error);
                return {};
            }
            const auto left = timeoutMs - timer.elapsed();
            if (left <= 0) {
                return {};
            }
            pollfd waiting{m_fd, POLLOUT, 0};
            if (::poll(&waiting, 1, int(left)) > 0 && (waiting.revents & (POLLHUP | POLLERR | POLLNVAL)) && !(waiting.revents & POLLOUT)) {
                setError(ENODEV, error);
                return {};
            }
        }
    }

private:
    struct Request {
        std::array<char, ReportSize> data{};
        bool pending = false;
        // Ends in an array without a size, so it cannot be a member itself.
        std::unique_ptr<usbdevfs_urb> urb = std::make_unique<usbdevfs_urb>();
    };

    Request *requestOf(void *urb)
    {
        return static_cast<Request *>(static_cast<usbdevfs_urb *>(urb)->usercontext);
    }

    static void setError(int code, QString *error)
    {
        *error = code == ENODEV || code == ESHUTDOWN || code == ENOENT || code == EPROTO ? i18n("The analyser was unplugged.")
                                                                                         : i18n("The analyser stopped: %1", systemError(code));
    }

    bool submit(Request &r, QString *error)
    {
        std::memset(r.urb.get(), 0, sizeof(usbdevfs_urb));
        r.urb->type = USBDEVFS_URB_TYPE_INTERRUPT;
        r.urb->endpoint = m_endpoint;
        r.urb->buffer = r.data.data();
        r.urb->buffer_length = ReportSize;
        r.urb->usercontext = &r;
        if (::ioctl(m_fd, USBDEVFS_SUBMITURB, r.urb.get()) < 0) {
            setError(errno, error);
            return false;
        }
        r.pending = true;
        return true;
    }

    bool control(int direction, quint8 request, quint16 value, QByteArray &data, QString *error)
    {
        usbdevfs_ctrltransfer transfer{};
        transfer.bRequestType = quint8(direction | USB_TYPE_CLASS | USB_RECIP_INTERFACE);
        transfer.bRequest = request;
        transfer.wValue = value;
        transfer.wIndex = Interface;
        transfer.wLength = quint16(data.size());
        transfer.timeout = CommandTimeoutMs;
        transfer.data = data.data();
        const int length = ::ioctl(m_fd, USBDEVFS_CONTROL, &transfer);
        if (length < 0) {
            setError(errno, error);
            return false;
        }
        data.truncate(length);
        return true;
    }

    // The interrupt endpoint of the interface; reading the device file gives
    // its descriptors.
    quint8 findEndpoint() const
    {
        const quint8 usual = WiSpy::protocolOf(m_device) == WiSpy::Protocol::Classic24x ? 0x81 : 0x82;
        std::array<uchar, 1024> raw{};
        const auto size = ::pread(m_fd, raw.data(), raw.size(), 0);
        quint8 found = 0;
        bool ours = false;
        for (ssize_t at = 0; at + 2 <= size && raw[size_t(at)] >= 2 && at + raw[size_t(at)] <= size; at += raw[size_t(at)]) {
            const uchar *d = raw.data() + at;
            if (d[1] == USB_DT_INTERFACE && d[0] >= 4) {
                ours = d[2] == Interface && d[3] == 0;
            } else if (ours && d[1] == USB_DT_ENDPOINT && d[0] >= 4 && (d[2] & USB_DIR_IN) && (d[3] & USB_ENDPOINT_XFERTYPE_MASK) == USB_ENDPOINT_XFER_INT) {
                if (d[2] == usual) {
                    return usual;
                }
                found = found ? found : d[2];
            }
        }
        return found ? found : usual;
    }

    WiSpy::Device m_device;
    int m_fd = -1;
    bool m_claimed = false;
    quint8 m_endpoint = 0x82;
    // Several at once, so that nothing is missed between two reads.
    std::array<Request, 8> m_requests;
};

QList<WiSpy::Device> usbDevices()
{
    QList<WiSpy::Device> result;
    const QDir root(u"/sys/bus/usb/devices"_s);
    const auto names = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : names) {
        if (name.contains(u':')) {
            continue; // an interface
        }
        const QString dir = root.filePath(name);
        WiSpy::Device d;
        d.vendorId = sysAttribute(dir, "idVendor").toUShort(nullptr, 16);
        d.productId = sysAttribute(dir, "idProduct").toUShort(nullptr, 16);
        const int bus = sysAttribute(dir, "busnum").toInt();
        const int number = sysAttribute(dir, "devnum").toInt();
        if (bus > 0 && number > 0 && WiSpy::isWiSpy(d.vendorId, d.productId)) {
            d.path = u"/dev/bus/usb/%1/%2"_s.arg(bus, 3, 10, QLatin1Char('0')).arg(number, 3, 10, QLatin1Char('0'));
            result << d;
        }
    }
    return result;
}
}

AnalyzerBackend AnalyzerBackend::system()
{
    return {usbDevices, [](const WiSpy::Device &device) -> std::unique_ptr<AnalyzerPort> {
                return std::make_unique<UsbPort>(device);
            }};
}
