// Raw PTP over USB with libusb: PTP containers over the camera's bulk
// endpoints, the same framing PentaxProbe for Linux uses. The Linux
// counterpart of the Windows version's WPDBridge.
//
// PentaxUtility for Linux is free software under the GNU GPL version 3.

#include "USBBridge.h"

#include <libusb-1.0/libusb.h>

#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

const uint16_t kRicohVendor = 0x25FB;
const uint16_t kOK = 0x2001;
const uint16_t kSessionAlreadyOpen = 0x201E;
const uint16_t kOpenSession = 0x1002;
const uint16_t kCloseSession = 0x1003;
const uint16_t kCommand = 1, kData = 2, kResponse = 3;

std::mutex gContextMutex;
libusb_context* gContext = nullptr;

libusb_context* Context(std::string& error) {
    std::lock_guard<std::mutex> lock(gContextMutex);
    if (!gContext) {
        int rc = libusb_init(&gContext);
        if (rc != 0) {
            gContext = nullptr;
            error = std::string("libusb didn't start: ") + libusb_error_name(rc);
        }
    }
    return gContext;
}

void Copy(char* out, size_t length, const std::string& text) {
    if (!out || !length) return;
    size_t n = std::min(length - 1, text.size());
    memcpy(out, text.data(), n);
    out[n] = 0;
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

std::string ReadText(const std::string& path) {
    std::ifstream f(path);
    if (!f) return {};
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return Trim(s);
}

std::string PortPath(libusb_device* dev) {
    uint8_t ports[8];
    int n = libusb_get_port_numbers(dev, ports, 8);
    std::string p = std::to_string(libusb_get_bus_number(dev)) + "-";
    for (int i = 0; i < n; ++i) p += (i ? "." : "") + std::to_string(ports[i]);
    return p;
}

std::string DriverOf(const std::string& port, int config, int iface) {
    char rel[160];
    snprintf(rel, sizeof(rel), "/sys/bus/usb/devices/%s:%d.%d/driver", port.c_str(), config, iface);
    char target[512];
    ssize_t n = readlink(rel, target, sizeof(target) - 1);
    if (n <= 0) return "none";
    target[n] = 0;
    const char* slash = strrchr(target, '/');
    return slash ? slash + 1 : target;
}

uint16_t U16(const std::vector<uint8_t>& d, size_t at) { return at + 2 <= d.size() ? (uint16_t)(d[at] | d[at + 1] << 8) : 0; }
uint32_t U32(const std::vector<uint8_t>& d, size_t at) {
    return at + 4 <= d.size() ? (uint32_t)d[at] | (uint32_t)d[at + 1] << 8 | (uint32_t)d[at + 2] << 16 | (uint32_t)d[at + 3] << 24 : 0;
}
void Put16(std::vector<uint8_t>& d, uint16_t v) { d.push_back((uint8_t)v); d.push_back((uint8_t)(v >> 8)); }
void Put32(std::vector<uint8_t>& d, uint32_t v) { for (int i = 0; i < 4; ++i) d.push_back((uint8_t)(v >> (8 * i))); }

struct Interfaces {
    int ptp = -1;
    bool massStorage = false;
    int config = 1;
    uint8_t epIn = 0, epOut = 0, epEvent = 0;
    int maxPacket = 512;
};

Interfaces ReadInterfaces(libusb_device* dev) {
    Interfaces r;
    libusb_config_descriptor* cfg = nullptr;
    if (libusb_get_active_config_descriptor(dev, &cfg) != 0 || !cfg) return r;
    r.config = cfg->bConfigurationValue;
    for (int f = 0; f < cfg->bNumInterfaces; ++f)
        for (int a = 0; a < cfg->interface[f].num_altsetting; ++a) {
            const libusb_interface_descriptor& d = cfg->interface[f].altsetting[a];
            if (d.bInterfaceClass == 8) r.massStorage = true;
            if (d.bInterfaceClass == 6 && d.bInterfaceSubClass == 1 && r.ptp < 0) {
                r.ptp = d.bInterfaceNumber;
                for (int e = 0; e < d.bNumEndpoints; ++e) {
                    const libusb_endpoint_descriptor& ep = d.endpoint[e];
                    int type = ep.bmAttributes & 3;
                    bool in = ep.bEndpointAddress & 0x80;
                    if (type == 2 && in && !r.epIn) { r.epIn = ep.bEndpointAddress; r.maxPacket = ep.wMaxPacketSize; }
                    else if (type == 2 && !in && !r.epOut) r.epOut = ep.bEndpointAddress;
                    else if (type == 3 && in && !r.epEvent) r.epEvent = ep.bEndpointAddress;
                }
            }
        }
    libusb_free_config_descriptor(cfg);
    if (r.maxPacket <= 0) r.maxPacket = 512;
    return r;
}

}  // namespace

struct USBCamera {
    libusb_device_handle* h = nullptr;
    Interfaces ifs;
    uint32_t transactionID = 0;
    std::mutex mutex;
    std::atomic<bool> eventsRunning{false};
    std::atomic<int> events{0};
    std::thread eventThread;

    bool Write(const std::vector<uint8_t>& bytes, unsigned timeoutMs, std::string& err) {
        size_t sent = 0;
        while (sent < bytes.size()) {
            int chunk = (int)std::min<size_t>(bytes.size() - sent, 1 << 20);
            int got = 0;
            int rc = libusb_bulk_transfer(h, ifs.epOut, const_cast<uint8_t*>(bytes.data() + sent), chunk, &got, timeoutMs);
            if (rc == LIBUSB_ERROR_PIPE) libusb_clear_halt(h, ifs.epOut);
            if (rc != 0) {
                err = std::string("sending to the camera failed: ") + libusb_error_name(rc);
                return false;
            }
            sent += (size_t)got;
        }
        if (bytes.size() % (size_t)ifs.maxPacket == 0) {
            uint8_t dummy = 0;
            int got = 0;
            libusb_bulk_transfer(h, ifs.epOut, &dummy, 0, &got, timeoutMs);
        }
        return true;
    }

    // One container. The first read takes one packet, which holds the length;
    // the rest is read as exactly that many bytes rounded up to whole packets,
    // so a read never runs into the next container.
    bool ReadContainer(std::vector<uint8_t>& out, unsigned firstTimeoutMs, std::string& err) {
        out.clear();
        size_t expected = 0;
        int zeroPackets = 0;
        std::vector<uint8_t> buf;
        const size_t packet = (size_t)ifs.maxPacket;
        for (;;) {
            size_t want = packet;
            if (expected) {
                size_t remaining = expected - out.size();
                want = std::min<size_t>(((remaining + packet - 1) / packet) * packet, 4u << 20);
            }
            buf.resize(want);
            int got = 0;
            int rc = libusb_bulk_transfer(h, ifs.epIn, buf.data(), (int)want, &got, out.empty() ? firstTimeoutMs : 15000);
            if (rc == LIBUSB_ERROR_PIPE) {
                libusb_clear_halt(h, ifs.epIn);
                err = "the camera stalled the data pipe";
                return false;
            }
            if (rc == LIBUSB_ERROR_TIMEOUT && got == 0) {
                err = "timeout";
                return false;
            }
            if (rc != 0 && !(rc == LIBUSB_ERROR_OVERFLOW && got > 0)) {
                err = std::string("reading from the camera failed: ") + libusb_error_name(rc);
                return false;
            }
            if (got == 0) {
                if (out.empty() && ++zeroPackets < 4) continue;  // a zero-length packet that closed the last data phase
                err = "the camera ended a container early";
                return false;
            }
            out.insert(out.end(), buf.begin(), buf.begin() + got);
            if (!expected && out.size() >= 4) {
                expected = U32(out, 0);
                if (expected < 12 || expected > 0x7FFFFFFF) {
                    err = "the camera sent a container of impossible length " + std::to_string(expected);
                    return false;
                }
                out.reserve(expected);
            }
            if (expected && out.size() >= expected) {
                out.resize(expected);
                return true;
            }
            if (expected && (size_t)got % packet != 0) {
                err = "the camera sent " + std::to_string(out.size()) + " of " + std::to_string(expected) + " bytes";
                return false;
            }
        }
    }

    void Transact(uint16_t op, const uint32_t* params, int count, bool hasOut, const uint8_t* out, size_t outLength,
                  unsigned timeoutMs, USBResult* r) {
        std::lock_guard<std::mutex> lock(mutex);
        uint32_t tid = op == kOpenSession ? 0 : ++transactionID;
        if (op == kOpenSession) transactionID = 0;
        std::string err;
        std::vector<uint8_t> cmd;
        Put32(cmd, (uint32_t)(12 + 4 * count));
        Put16(cmd, kCommand);
        Put16(cmd, op);
        Put32(cmd, tid);
        for (int i = 0; i < count; ++i) Put32(cmd, params[i]);
        if (!Write(cmd, 5000, err)) { Copy(r->error, sizeof(r->error), err); return; }
        if (hasOut) {
            std::vector<uint8_t> data;
            data.reserve(12 + outLength);
            Put32(data, (uint32_t)(12 + outLength));
            Put16(data, kData);
            Put16(data, op);
            Put32(data, tid);
            if (outLength) data.insert(data.end(), out, out + outLength);
            if (!Write(data, 15000, err)) { Copy(r->error, sizeof(r->error), err); return; }
        }
        std::vector<uint8_t> c;
        for (int containers = 0; containers < 4; ++containers) {
            if (!ReadContainer(c, timeoutMs, err)) { Copy(r->error, sizeof(r->error), err); return; }
            uint16_t type = U16(c, 4);
            if (U32(c, 8) != tid) continue;  // a late answer to an earlier transaction
            if (type == kData) {
                free(r->data);
                r->dataLength = c.size() - 12;
                r->data = (uint8_t*)malloc(r->dataLength ? r->dataLength : 1);
                if (r->dataLength) memcpy(r->data, c.data() + 12, r->dataLength);
                continue;
            }
            if (type == kResponse) {
                r->code = U16(c, 6);
                r->paramCount = 0;
                for (size_t at = 12; at + 4 <= c.size() && r->paramCount < 5; at += 4) r->params[r->paramCount++] = U32(c, at);
                r->transportOK = 1;
                return;
            }
        }
        Copy(r->error, sizeof(r->error), "the camera sent no answer");
    }

    void StartEvents() {
        if (!ifs.epEvent) return;
        eventsRunning = true;
        eventThread = std::thread([this] {
            uint8_t buf[64];
            while (eventsRunning) {
                int got = 0;
                int rc = libusb_interrupt_transfer(h, ifs.epEvent, buf, sizeof(buf), &got, 250);
                if (rc == 0 && got > 0) ++events;
                else if (rc == LIBUSB_ERROR_PIPE) libusb_clear_halt(h, ifs.epEvent);
                else if (rc == LIBUSB_ERROR_NO_DEVICE) break;
                else if (rc != 0 && rc != LIBUSB_ERROR_TIMEOUT) std::this_thread::sleep_for(std::chrono::milliseconds(200));
            }
        });
    }

    void StopEvents() {
        eventsRunning = false;
        if (eventThread.joinable()) eventThread.join();
    }
};

extern "C" int usb_list_devices(USBDeviceInfo* out, int capacity, char* error, size_t errorLength) {
    std::string err;
    libusb_context* ctx = Context(err);
    if (!ctx) { Copy(error, errorLength, err); return -1; }
    libusb_device** list = nullptr;
    ssize_t count = libusb_get_device_list(ctx, &list);
    if (count < 0) {
        Copy(error, errorLength, std::string("listing USB devices failed: ") + libusb_error_name((int)count));
        return -1;
    }
    int n = 0;
    for (ssize_t i = 0; i < count && n < capacity; ++i) {
        libusb_device_descriptor dd;
        if (libusb_get_device_descriptor(list[i], &dd) != 0) continue;
        Interfaces ifs = ReadInterfaces(list[i]);
        if (dd.idVendor != kRicohVendor && ifs.ptp < 0) continue;
        USBDeviceInfo& d = out[n++];
        memset(&d, 0, sizeof(d));
        d.bus = libusb_get_bus_number(list[i]);
        d.address = libusb_get_device_address(list[i]);
        snprintf(d.id, sizeof(d.id), "usb:%03d,%03d", d.bus, d.address);
        d.vendorID = dd.idVendor;
        d.productID = dd.idProduct;
        d.ptpInterface = ifs.ptp;
        d.massStorage = ifs.massStorage ? 1 : 0;
        std::string port = PortPath(list[i]);
        Copy(d.name, sizeof(d.name), ReadText("/sys/bus/usb/devices/" + port + "/product"));
        Copy(d.manufacturer, sizeof(d.manufacturer), ReadText("/sys/bus/usb/devices/" + port + "/manufacturer"));
    }
    libusb_free_device_list(list, 1);
    return n;
}

extern "C" void usb_report(char* out, size_t length) {
    std::string err;
    libusb_context* ctx = Context(err);
    if (!ctx) { Copy(out, length, err); return; }
    const libusb_version* v = libusb_get_version();
    char line[512];
    snprintf(line, sizeof(line), "libusb %u.%u.%u", v->major, v->minor, v->micro);
    std::string report = line;
    libusb_device** list = nullptr;
    ssize_t count = libusb_get_device_list(ctx, &list);
    int found = 0;
    for (ssize_t i = 0; i < count; ++i) {
        libusb_device_descriptor dd;
        if (libusb_get_device_descriptor(list[i], &dd) != 0 || dd.idVendor != kRicohVendor) continue;
        ++found;
        std::string port = PortPath(list[i]);
        int bus = libusb_get_bus_number(list[i]), address = libusb_get_device_address(list[i]);
        snprintf(line, sizeof(line), "\nUSB device from Ricoh Imaging: \"%s\", 25FB:%04X, bus %03d device %03d",
                 ReadText("/sys/bus/usb/devices/" + port + "/product").c_str(), dd.idProduct, bus, address);
        report += line;
        libusb_config_descriptor* cfg = nullptr;
        if (libusb_get_active_config_descriptor(list[i], &cfg) == 0 && cfg) {
            for (int f = 0; f < cfg->bNumInterfaces; ++f) {
                const libusb_interface_descriptor& d = cfg->interface[f].altsetting[0];
                snprintf(line, sizeof(line), "\n  interface %d: class %d subclass %d, kernel driver %s", d.bInterfaceNumber, d.bInterfaceClass,
                         d.bInterfaceSubClass, DriverOf(port, cfg->bConfigurationValue, d.bInterfaceNumber).c_str());
                report += line;
            }
            libusb_free_config_descriptor(cfg);
        }
        char path[64];
        snprintf(path, sizeof(path), "/dev/bus/usb/%03d/%03d", bus, address);
        struct stat st;
        if (stat(path, &st) == 0) {
            struct group* gr = getgrgid(st.st_gid);
            bool acl = getxattr(path, "system.posix_acl_access", nullptr, 0) > 0;
            snprintf(line, sizeof(line), "\n  device file mode %03o, group %s, %s; this user %s open it", st.st_mode & 0777, gr ? gr->gr_name : "?",
                     acl ? "with an access list" : "no access list", access(path, R_OK | W_OK) == 0 ? "can" : "can NOT");
            report += line;
        }
    }
    if (count >= 0) libusb_free_device_list(list, 1);
    if (!found) report += "\nNo USB device from Ricoh Imaging (vendor ID 25FB) is plugged in and switched on.";
    Copy(out, length, report);
}

extern "C" USBCamera* usb_open(int bus, int address, int* status, char* error, size_t errorLength) {
    *status = USB_OPEN_FAILED;
    std::string err;
    libusb_context* ctx = Context(err);
    if (!ctx) { Copy(error, errorLength, err); return nullptr; }
    libusb_device** list = nullptr;
    ssize_t count = libusb_get_device_list(ctx, &list);
    libusb_device* dev = nullptr;
    for (ssize_t i = 0; i < count; ++i)
        if (libusb_get_bus_number(list[i]) == bus && libusb_get_device_address(list[i]) == address) {
            dev = libusb_ref_device(list[i]);
            break;
        }
    if (count >= 0) libusb_free_device_list(list, 1);
    if (!dev) {
        *status = USB_OPEN_GONE;
        Copy(error, errorLength, "the camera is no longer on USB");
        return nullptr;
    }
    USBCamera* cam = new USBCamera();
    cam->ifs = ReadInterfaces(dev);
    int rc = libusb_open(dev, &cam->h);
    libusb_unref_device(dev);
    if (rc != 0) {
        *status = rc == LIBUSB_ERROR_ACCESS ? USB_OPEN_NO_ACCESS : rc == LIBUSB_ERROR_NO_DEVICE ? USB_OPEN_GONE : USB_OPEN_FAILED;
        Copy(error, errorLength, std::string("opening the camera failed: ") + libusb_error_name(rc));
        delete cam;
        return nullptr;
    }
    if (cam->ifs.ptp < 0 || !cam->ifs.epIn || !cam->ifs.epOut) {
        Copy(error, errorLength, "the device has no PTP interface with bulk endpoints");
        libusb_close(cam->h);
        delete cam;
        return nullptr;
    }
    libusb_set_auto_detach_kernel_driver(cam->h, 1);
    rc = libusb_claim_interface(cam->h, cam->ifs.ptp);
    if (rc != 0) {
        *status = rc == LIBUSB_ERROR_BUSY ? USB_OPEN_BUSY : rc == LIBUSB_ERROR_ACCESS ? USB_OPEN_NO_ACCESS : USB_OPEN_FAILED;
        Copy(error, errorLength, std::string("claiming the camera failed: ") + libusb_error_name(rc));
        libusb_close(cam->h);
        delete cam;
        return nullptr;
    }
    cam->StartEvents();
    uint32_t session = 1;
    USBResult r;
    memset(&r, 0, sizeof(r));
    cam->Transact(kOpenSession, &session, 1, false, nullptr, 0, 10000, &r);
    if (r.transportOK && r.code == kSessionAlreadyOpen) {
        usb_free_result(&r);
        memset(&r, 0, sizeof(r));
        cam->Transact(kCloseSession, nullptr, 0, false, nullptr, 0, 5000, &r);
        usb_free_result(&r);
        memset(&r, 0, sizeof(r));
        cam->Transact(kOpenSession, &session, 1, false, nullptr, 0, 10000, &r);
    }
    if (!r.transportOK || r.code != kOK) {
        char text[320];
        snprintf(text, sizeof(text), "the camera didn't open a PTP session: %s", r.transportOK ? "it refused" : r.error);
        Copy(error, errorLength, text);
        usb_free_result(&r);
        cam->StopEvents();
        libusb_release_interface(cam->h, cam->ifs.ptp);
        libusb_close(cam->h);
        delete cam;
        return nullptr;
    }
    usb_free_result(&r);
    *status = USB_OPEN_OK;
    return cam;
}

extern "C" void usb_close(USBCamera* cam) {
    if (!cam) return;
    USBResult r;
    memset(&r, 0, sizeof(r));
    cam->Transact(kCloseSession, nullptr, 0, false, nullptr, 0, 2000, &r);
    usb_free_result(&r);
    cam->StopEvents();
    libusb_release_interface(cam->h, cam->ifs.ptp);
    libusb_close(cam->h);
    delete cam;
}

extern "C" void usb_transact(USBCamera* cam, uint16_t operation, const uint32_t* params, int paramCount, int hasDataOut,
                             const uint8_t* dataOut, size_t dataOutLength, unsigned timeoutMs, USBResult* result) {
    memset(result, 0, sizeof(*result));
    if (!cam) { Copy(result->error, sizeof(result->error), "the camera is closed"); return; }
    cam->Transact(operation, params, std::max(0, std::min(paramCount, 5)), hasDataOut != 0, dataOut, dataOutLength,
                  timeoutMs ? timeoutMs : 15000, result);
}

extern "C" void usb_free_result(USBResult* result) {
    if (!result) return;
    free(result->data);
    result->data = nullptr;
    result->dataLength = 0;
}

extern "C" int usb_event_count(USBCamera* cam) { return cam ? cam->events.load() : 0; }
