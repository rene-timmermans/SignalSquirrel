// SPDX-License-Identifier: GPL-3.0-or-later
// A Wi-Spy on a made-up USB bus (dummy_hcd with raw_gadget), so that the real
// USB code of SignalSquirrel is tested without the hardware.
//   fake-wispy <product id, hexadecimal> [seconds until it is unplugged]
// Only sends measurements after the right commands. Prints what it receives.
#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/types.h>
#include <linux/usb/ch9.h>
#include <linux/usb/raw_gadget.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace
{
// usb_raw_event and usb_raw_ep_io, with room for the data behind them.
struct ControlEvent {
    uint32_t type = 0;
    uint32_t length = 0;
    usb_ctrlrequest request{};
};
struct Transfer {
    uint16_t ep = 0;
    uint16_t flags = 0;
    uint32_t length = 0;
    std::array<uint8_t, 256> data{};
};
static_assert(offsetof(ControlEvent, request) == sizeof(usb_raw_event) && offsetof(Transfer, data) == sizeof(usb_raw_ep_io));

// Vendor defined: 64 bytes in, 20 bytes feature.
const std::vector<uint8_t> HidReport{0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08,
                                     0x95, 0x40, 0x09, 0x01, 0x81, 0x02, 0x95, 0x14, 0x09, 0x02, 0xb1, 0x02, 0xc0};

std::atomic_int samples = 0;

void check(int result, const char *what)
{
    if (result < 0) {
        std::perror(what);
        std::exit(1);
    }
}

void stream(int fd, int endpoint, bool second)
{
    const int offset = second ? 5 : 3;
    while (true) {
        const int count = samples;
        for (int at = 0; at < count; at += 64 - offset) {
            Transfer t{};
            t.ep = uint16_t(endpoint);
            t.length = 64;
            t.data[0] = 0x01;
            t.data[1] = uint8_t(at & 0xff);
            t.data[2] = uint8_t(at >> 8);
            for (int i = offset; i < 64; ++i) {
                t.data[size_t(i)] = uint8_t((at + i - offset) % 200);
            }
            if (::ioctl(fd, USB_RAW_IOCTL_EP_WRITE, &t) < 0) {
                return;
            }
        }
        if (count == 0) {
            ::usleep(1000);
        }
    }
}
}

int main(int argc, char **argv)
{
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const auto product = uint16_t(argc > 1 ? std::strtoul(argv[1], nullptr, 16) : 0x5001);
    const int seconds = argc > 2 ? std::atoi(argv[2]) : 0;
    const bool second = product != 0x5000;

    usb_device_descriptor device{};
    device.bLength = USB_DT_DEVICE_SIZE;
    device.bDescriptorType = USB_DT_DEVICE;
    device.bcdUSB = 0x0200;
    device.bMaxPacketSize0 = 64;
    device.idVendor = 0x1dd5;
    device.idProduct = product;
    device.bcdDevice = 0x0100;
    device.bNumConfigurations = 1;

    std::vector<uint8_t> config{9,
                                USB_DT_CONFIG,
                                34,
                                0,
                                1,
                                1,
                                0,
                                0x80,
                                50,
                                9,
                                USB_DT_INTERFACE,
                                0,
                                0,
                                1,
                                USB_CLASS_HID,
                                0,
                                0,
                                0,
                                9,
                                0x21,
                                0x11,
                                0x01,
                                0,
                                1,
                                0x22,
                                uint8_t(HidReport.size()),
                                0,
                                7,
                                USB_DT_ENDPOINT,
                                0x82,
                                USB_ENDPOINT_XFER_INT,
                                64,
                                0,
                                1};
    const std::vector<uint8_t> hid(config.begin() + 18, config.begin() + 27);
    usb_endpoint_descriptor endpoint{};
    std::memcpy(&endpoint, config.data() + 27, USB_DT_ENDPOINT_SIZE);

    const int fd = ::open("/dev/raw-gadget", O_RDWR);
    check(fd, "/dev/raw-gadget");
    usb_raw_init init{};
    std::strcpy(reinterpret_cast<char *>(init.driver_name), "dummy_udc");
    std::strcpy(reinterpret_cast<char *>(init.device_name), "dummy_udc.0");
    init.speed = USB_SPEED_HIGH;
    check(::ioctl(fd, USB_RAW_IOCTL_INIT, &init), "init");
    check(::ioctl(fd, USB_RAW_IOCTL_RUN, 0), "run");
    if (seconds > 0) {
        std::thread([seconds] {
            ::sleep(unsigned(seconds));
            std::puts("unplugged");
            ::_exit(0);
        }).detach();
    }

    bool streaming = false;
    while (true) {
        ControlEvent event{};
        event.length = sizeof(event.request);
        if (::ioctl(fd, USB_RAW_IOCTL_EVENT_FETCH, &event) < 0) {
            if (errno == EINTR) {
                continue;
            }
            check(-1, "event");
        }
        if (event.type != USB_RAW_EVENT_CONTROL) {
            continue;
        }
        const usb_ctrlrequest &r = event.request;
        Transfer t{};
        std::vector<uint8_t> answer;
        bool known = true;
        const int type = r.bRequestType & USB_TYPE_MASK;
        if (type == USB_TYPE_STANDARD && r.bRequest == USB_REQ_GET_DESCRIPTOR) {
            switch (r.wValue >> 8) {
            case USB_DT_DEVICE:
                answer.assign(reinterpret_cast<uint8_t *>(&device), reinterpret_cast<uint8_t *>(&device) + USB_DT_DEVICE_SIZE);
                break;
            case USB_DT_CONFIG:
                answer = config;
                break;
            case 0x21:
                answer = hid;
                break;
            case 0x22:
                answer = HidReport;
                break;
            default:
                known = false;
            }
        } else if (type == USB_TYPE_STANDARD && r.bRequest == USB_REQ_SET_CONFIGURATION) {
            if (!streaming) {
                const int number = ::ioctl(fd, USB_RAW_IOCTL_EP_ENABLE, &endpoint);
                check(number, "endpoint");
                check(::ioctl(fd, USB_RAW_IOCTL_VBUS_DRAW, 50), "power");
                check(::ioctl(fd, USB_RAW_IOCTL_CONFIGURE, 0), "configure");
                std::thread(stream, fd, number, second).detach();
                streaming = true;
            }
        } else if (type == USB_TYPE_CLASS && r.bRequest == 0x09 && r.wValue == 0x0302 && r.wIndex == 0) {
            t.length = r.wLength;
            const int size = ::ioctl(fd, USB_RAW_IOCTL_EP0_READ, &t);
            check(size, "command");
            std::printf("command");
            for (int i = 0; i < size; ++i) {
                std::printf(" %02x", t.data[size_t(i)]);
            }
            std::printf("\n");
            const int expected = second ? 20 : 18;
            if (size == expected && t.data[0] == 0x53 && t.data[1] == 0x10) {
                samples = t.data[15] | t.data[16] << 8;
            }
            continue;
        } else if (type != USB_TYPE_CLASS) {
            known = false;
        }
        if (!known) {
            ::ioctl(fd, USB_RAW_IOCTL_EP0_STALL, 0);
            continue;
        }
        t.length = uint32_t(std::min<size_t>(answer.size(), r.wLength));
        std::memcpy(t.data.data(), answer.data(), t.length);
        ::ioctl(fd, (r.bRequestType & USB_DIR_IN) ? USB_RAW_IOCTL_EP0_WRITE : USB_RAW_IOCTL_EP0_READ, &t);
    }
}
