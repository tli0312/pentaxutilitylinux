// PentaxProbe: milestone 1 test for PentaxUtility for Linux.
//
// Checks whether a Pentax body answers Pentax's own USB commands on Linux
// through libusb, with no driver and no root, and whether GNOME Files (gvfs)
// is holding the camera. It sends raw PTP operations over the camera's bulk
// endpoints, the Linux counterpart of the Windows probe's WPD pass-through
// and the Mac app's ImageCaptureCore pass-through, and writes everything it
// sees to a log file.
//
// The commands and their order follow the Mac app's camera engine (PTPKit and
// docs/PROTOCOL.md in tli0312/PentaxUtility) and the Windows PentaxProbe:
// GetDeviceInfo, the battery level, SetVendorMode, GetAllConditions, live view
// on, live view frames, a focus move each way, live view off, one shot without
// autofocus, the Pentax download sequence, and leaving control mode. The
// serial number is never logged.
//
// Usage: PentaxProbe [--no-shot] [--no-liveview] [--no-focus] [--no-release]
//                    [--udev-rule]
//
// PentaxUtility for Linux is free software under the GNU GPL version 3.

#include <libusb.h>

#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

static const char* kVersion = "0.1.0";

static const char* kUdevRule =
    "# PentaxUtility: give the person at the desktop access to Pentax and Ricoh cameras.\n"
    "SUBSYSTEM==\"usb\", ATTR{idVendor}==\"25fb\", TAG+=\"uaccess\"\n";

// ---------------------------------------------------------------------------
// Logging

static FILE* gLog = nullptr;
static std::chrono::steady_clock::time_point gStart;
static std::mutex gLogMutex;

static void Log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static void Log(const char* fmt, ...) {
    double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - gStart).count();
    char body[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof(body), fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lock(gLogMutex);
    printf("[%7.2f] %s\n", t, body);
    fflush(stdout);
    if (gLog) {
        fprintf(gLog, "[%7.2f] %s\n", t, body);
        fflush(gLog);
    }
}

static std::string Hex(const std::vector<uint8_t>& d, size_t limit = 64) {
    std::string s;
    char b[4];
    for (size_t i = 0; i < d.size() && i < limit; ++i) {
        snprintf(b, sizeof(b), "%02X", d[i]);
        if (i) s += ' ';
        s += b;
    }
    if (d.size() > limit) s += " ...";
    return s;
}

static void Sleep_(double seconds) {
    std::this_thread::sleep_for(std::chrono::milliseconds((int)(seconds * 1000)));
}

static volatile sig_atomic_t gStopRequested = 0;

static void OnSignal(int) { gStopRequested = 1; }  // let the program leave live view and control mode itself

static bool Stopping() { return gStopRequested != 0; }

static double Since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

// ---------------------------------------------------------------------------
// Small helpers for the system around the camera

static std::string Trim(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    return s.substr(i);
}

static std::string ReadFileText(const std::string& path) {
    std::ifstream f(path);
    if (!f) return {};
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s;
}

// Runs a program (no shell) and returns its standard output, or sets ok to false.
static std::string RunCapture(const std::vector<std::string>& argv, bool& ok) {
    ok = false;
    int fds[2];
    if (pipe(fds) != 0) return {};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = 0;
    int rc = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    std::string out;
    if (rc == 0) {
        char buf[4096];
        ssize_t n;
        while ((n = read(fds[0], buf, sizeof(buf))) > 0) out.append(buf, (size_t)n);
        int status = 0;
        waitpid(pid, &status, 0);
        ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
    close(fds[0]);
    return out;
}

static std::vector<std::string> Lines(const std::string& s) {
    std::vector<std::string> v;
    size_t start = 0;
    while (start < s.size()) {
        size_t end = s.find('\n', start);
        if (end == std::string::npos) end = s.size();
        v.push_back(s.substr(start, end - start));
        start = end + 1;
    }
    return v;
}

static std::string OsName() {
    for (const auto& line : Lines(ReadFileText("/etc/os-release")))
        if (line.rfind("PRETTY_NAME=", 0) == 0) {
            std::string v = line.substr(12);
            if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
            return v;
        }
    return "unknown Linux";
}

static std::string Env(const char* name) {
    const char* v = getenv(name);
    return v ? v : "";
}

// Programs that are known to open cameras, found by process name.
static std::vector<std::string> CameraPrograms() {
    static const char* names[] = {"gvfsd-gphoto2", "gvfs-gphoto2-volume-monitor", "gphoto2", "shotwell", "rapid-photo-dow",
                                  "darktable", "digikam", "entangle", "kamerad", "gvfsd-mtp", "PentaxUtility"};
    std::vector<std::string> found;
    DIR* d = opendir("/proc");
    if (!d) return found;
    while (dirent* e = readdir(d)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        std::string comm = Trim(ReadFileText(std::string("/proc/") + e->d_name + "/comm"));
        for (const char* n : names)
            if (comm == n && std::find(found.begin(), found.end(), comm) == found.end()) found.push_back(comm);
    }
    closedir(d);
    return found;
}

// gphoto2:// mounts that GNOME Files (gvfs) lists, from `gio mount -l`.
static std::vector<std::string> GphotoMounts(bool& gioRan) {
    std::vector<std::string> uris;
    std::string out = RunCapture({"gio", "mount", "-l"}, gioRan);
    for (const auto& line : Lines(out)) {
        size_t at = line.find("gphoto2://");
        if (at == std::string::npos) continue;
        size_t end = line.find_first_of(" \t", at);
        std::string uri = line.substr(at, end == std::string::npos ? std::string::npos : end - at);
        if (std::find(uris.begin(), uris.end(), uri) == uris.end()) uris.push_back(uri);
    }
    return uris;
}

// A mount for the log: newer gvfs names it after the camera with its serial
// number at the end (gphoto2://RICOH_..._PENTAX_K-1_1234567/), which is left out.
static std::string ForLog(const std::string& uri) {
    size_t start = uri.find("://");
    if (start == std::string::npos) return uri;
    start += 3;
    size_t end = uri.find('/', start);
    if (end == std::string::npos) end = uri.size();
    size_t cut = uri.rfind('_', end);
    if (cut == std::string::npos || cut < start) return uri;
    bool digit = false;
    for (size_t i = cut + 1; i < end; i++) if (isdigit((unsigned char)uri[i])) digit = true;
    if (!digit) return uri;
    return uri.substr(0, cut + 1) + "..." + uri.substr(end);
}

// The gphoto2 mount for one USB device, named by gvfs as gphoto2://usb:BBB,DDD/.
static std::string MountFor(const std::vector<std::string>& uris, int bus, int address) {
    char key[32];
    snprintf(key, sizeof(key), "usb:%03d,%03d", bus, address);
    for (const auto& u : uris)
        if (u.find(key) != std::string::npos) return u;
    return {};
}

// ---------------------------------------------------------------------------
// PTP codes

namespace ptp {
const uint16_t OK = 0x2001;
const uint16_t DeviceBusy = 0x2019;
const uint16_t SessionAlreadyOpen = 0x201E;
const uint16_t GetDeviceInfo = 0x1001;
const uint16_t OpenSession = 0x1002;
const uint16_t CloseSession = 0x1003;
const uint16_t GetDevicePropValue = 0x1015;
const uint16_t SetDevicePropValue = 0x1016;
const uint16_t PropBatteryLevel = 0x5001;
const uint16_t ContainerCommand = 1, ContainerData = 2, ContainerResponse = 3, ContainerEvent = 4;
}  // namespace ptp

namespace pentax {
const uint16_t VendorUSB = 0x25FB;
const uint16_t SetVendorMode = 0x9001;
const uint16_t GetLiveViewFrame = 0x9006;
const uint16_t GetTransferCandidateFileInfo = 0x900B;
const uint16_t GetCamFileOperationCommand = 0x900C;
const uint16_t GetTransferFileDataBlock = 0x900D;
const uint16_t DeleteTransferCandidate = 0x900E;
const uint16_t GetAllConditions = 0x900F;
const uint16_t InitiateCapture = 0x9011;
const uint16_t FocusControl = 0x9016;     // amount, direction (0 near, 1 far)
const uint16_t FocusControlNew = 0x9017;  // one signed displacement, positive = far
const uint16_t PropUsbLiveView = 0xD035;
const uint32_t VendorID = 13;
}  // namespace pentax

struct Model {
    const char* name;
    const char* prefix;
    int productID;
    uint32_t modelNumber;
    bool newFocus;  // 0x9017 rather than 0x9016
};

// From PTPKit's PentaxModel.all in the Mac app (longest names first).
static const Model kModels[] = {
    {"K-1 Mark II", "PENTAX K-1 Mark II", 0x0183, 78400, false},
    {"K-3 Mark III Monochrome", "PENTAX K-3 Mark III Monochrome", 0x018F, 78550, true},
    {"K-3 Mark III", "PENTAX K-3 Mark III", 0x0189, 78420, true},
    {"K-1", "PENTAX K-1", 0x0179, 77970, false},
    {"KP", "PENTAX KP", 0x017F, 78380, true},
    {"K-70", "PENTAX K-70", 0x017D, 78370, false},
    {"KF", "PENTAX KF", 0x018E, 78520, false},
    {"645Z", "PENTAX 645Z", 0x0167, 77840, false},
    {"K-3", "PENTAX K-3", 0x0165, 77760, false},
};

static bool StartsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

static const Model* Identify(const std::string& deviceModel, int productID) {
    std::string m = deviceModel;
    while (!m.empty() && (m.back() == ' ' || m.back() == '\0')) m.pop_back();
    if (!m.empty()) {
        for (const Model& c : kModels) {
            if (!StartsWith(m, c.prefix)) continue;
            std::string rest = m.substr(strlen(c.prefix));
            if (rest.empty()) return &c;
            if (rest[0] == ' ' && !StartsWith(rest.substr(1), "II") && !StartsWith(rest.substr(1), "Mark")) return &c;
        }
        for (const Model& c : kModels)
            if (c.productID == productID) {
                for (const Model& o : kModels)
                    if (o.productID != productID && StartsWith(m, o.prefix)) return nullptr;
                return &c;
            }
        return nullptr;
    }
    for (const Model& c : kModels)
        if (c.productID == productID) return &c;
    return nullptr;
}

// ---------------------------------------------------------------------------
// Byte reading

static uint16_t U16(const std::vector<uint8_t>& d, size_t at) {
    return at + 2 <= d.size() ? (uint16_t)(d[at] | d[at + 1] << 8) : 0;
}
static uint32_t U32(const std::vector<uint8_t>& d, size_t at) {
    return at + 4 <= d.size() ? (uint32_t)d[at] | (uint32_t)d[at + 1] << 8 | (uint32_t)d[at + 2] << 16 | (uint32_t)d[at + 3] << 24 : 0;
}
static void Put16(std::vector<uint8_t>& d, uint16_t v) {
    d.push_back((uint8_t)v);
    d.push_back((uint8_t)(v >> 8));
}
static void Put32(std::vector<uint8_t>& d, uint32_t v) {
    for (int i = 0; i < 4; ++i) d.push_back((uint8_t)(v >> (8 * i)));
}

static void AppendUtf8(std::string& s, uint32_t c) {
    if (c < 0x80) {
        s += (char)c;
    } else if (c < 0x800) {
        s += (char)(0xC0 | (c >> 6));
        s += (char)(0x80 | (c & 0x3F));
    } else {
        s += (char)(0xE0 | (c >> 12));
        s += (char)(0x80 | ((c >> 6) & 0x3F));
        s += (char)(0x80 | (c & 0x3F));
    }
}

struct Reader {
    const std::vector<uint8_t>& d;
    size_t pos = 0;
    bool ok = true;
    explicit Reader(const std::vector<uint8_t>& data) : d(data) {}
    uint8_t u8() {
        if (pos + 1 > d.size()) { ok = false; return 0; }
        return d[pos++];
    }
    uint16_t u16() {
        if (pos + 2 > d.size()) { ok = false; return 0; }
        uint16_t v = U16(d, pos); pos += 2; return v;
    }
    uint32_t u32() {
        if (pos + 4 > d.size()) { ok = false; return 0; }
        uint32_t v = U32(d, pos); pos += 4; return v;
    }
    std::string str() {
        uint8_t n = u8();
        std::string s;
        for (int i = 0; i < n && ok; ++i) {
            uint16_t c = u16();
            if (c) AppendUtf8(s, c);
        }
        return s;
    }
    std::vector<uint16_t> arr16() {
        uint32_t n = u32();
        std::vector<uint16_t> v;
        if (n > 4096) { ok = false; return v; }
        for (uint32_t i = 0; i < n && ok; ++i) v.push_back(u16());
        return v;
    }
};

// ---------------------------------------------------------------------------
// The libusb transport: PTP containers over the camera's bulk endpoints

struct PtpResult {
    bool transportOK = false;
    std::string error;
    uint16_t code = 0;
    std::vector<uint32_t> params;
    std::vector<uint8_t> data;
    double seconds = 0;
    bool isOK() const { return transportOK && code == ptp::OK; }
};

static std::string ResponseName(uint16_t c) {
    switch (c) {
        case 0x2001: return "OK";
        case 0x2002: return "GeneralError";
        case 0x2003: return "SessionNotOpen";
        case 0x2005: return "OperationNotSupported";
        case 0x2019: return "DeviceBusy";
        case 0x201D: return "InvalidParameter";
        case 0x201E: return "SessionAlreadyOpen";
        case 0xA008: return "Pentax 0xA008 (no live view frame yet)";
        case 0xA00C: return "Pentax 0xA00C";
        default: {
            char b[16];
            snprintf(b, sizeof(b), "0x%04X", c);
            return b;
        }
    }
}

class UsbCamera {
public:
    libusb_device_handle* h = nullptr;
    int interfaceNumber = -1;
    uint8_t epIn = 0, epOut = 0, epEvent = 0;
    int maxPacket = 512;
    uint32_t transactionID = 0;
    uint64_t bytesIn = 0, bytesOut = 0;

    std::atomic<bool> eventsRunning{false};
    std::thread eventThread;
    std::atomic<int> eventCount{0};

    // Reads interrupt-endpoint events in the background, so the camera's
    // event queue never fills, and logs them. The app's engine polls the
    // status block instead of using events, as on the Mac.
    void StartEvents() {
        if (!epEvent || eventsRunning) return;
        eventsRunning = true;
        eventThread = std::thread([this] {
            uint8_t buf[64];
            while (eventsRunning) {
                int got = 0;
                int rc = libusb_interrupt_transfer(h, epEvent, buf, sizeof(buf), &got, 250);
                if (rc == 0 && got >= 8) {
                    std::vector<uint8_t> e(buf, buf + got);
                    int n = ++eventCount;
                    if (n <= 40) Log("  (event from the camera: code 0x%04X, %d bytes: %s)", U16(e, 6), got, Hex(e, 24).c_str());
                    else if (n == 41) Log("  (more events from the camera; only the count is kept from now on)");
                } else if (rc != 0 && rc != LIBUSB_ERROR_TIMEOUT) {
                    if (rc == LIBUSB_ERROR_PIPE) libusb_clear_halt(h, epEvent);
                    else Sleep_(0.2);
                }
            }
        });
    }

    void StopEvents() {
        if (!eventsRunning) return;
        eventsRunning = false;
        if (eventThread.joinable()) eventThread.join();
    }

    bool Write(const std::vector<uint8_t>& bytes, unsigned timeoutMs, std::string& err) {
        size_t sent = 0;
        while (sent < bytes.size()) {
            int chunk = (int)std::min<size_t>(bytes.size() - sent, 1 << 20);
            int got = 0;
            int rc = libusb_bulk_transfer(h, epOut, const_cast<uint8_t*>(bytes.data() + sent), chunk, &got, timeoutMs);
            if (rc == LIBUSB_ERROR_PIPE) libusb_clear_halt(h, epOut);
            if (rc != 0) {
                err = std::string("sending failed: ") + libusb_error_name(rc);
                return false;
            }
            sent += (size_t)got;
            bytesOut += (uint64_t)got;
        }
        // A transfer that ends exactly on a packet boundary needs a zero-length packet.
        if (bytes.size() % (size_t)maxPacket == 0) {
            uint8_t dummy = 0;
            int got = 0;
            libusb_bulk_transfer(h, epOut, &dummy, 0, &got, timeoutMs);
        }
        return true;
    }

    // Reads one container (data or response). The first read takes one packet,
    // which holds the length; the rest is read as exactly that many bytes,
    // rounded up to whole packets, so one read never runs into the next container.
    bool ReadContainer(std::vector<uint8_t>& out, unsigned firstTimeoutMs, std::string& err) {
        out.clear();
        size_t expected = 0;
        int zeroPackets = 0;
        std::vector<uint8_t> buf;
        for (;;) {
            size_t want = (size_t)maxPacket;
            if (expected) {
                size_t remaining = expected - out.size();
                want = std::min<size_t>(((remaining + maxPacket - 1) / maxPacket) * maxPacket, 4u << 20);
            }
            buf.resize(want);
            int got = 0;
            unsigned timeout = out.empty() ? firstTimeoutMs : 15000;
            int rc = libusb_bulk_transfer(h, epIn, buf.data(), (int)want, &got, timeout);
            if (rc == LIBUSB_ERROR_PIPE) {
                libusb_clear_halt(h, epIn);
                err = "the camera stalled the data pipe (cleared)";
                return false;
            }
            if (rc != 0 && !(rc == LIBUSB_ERROR_OVERFLOW && got > 0)) {
                err = std::string("reading failed: ") + libusb_error_name(rc);
                return false;
            }
            bytesIn += (uint64_t)got;
            if (got == 0) {
                // A zero-length packet that closed the previous data phase.
                if (out.empty() && ++zeroPackets < 4) continue;
                err = "the camera ended a container early";
                return false;
            }
            out.insert(out.end(), buf.begin(), buf.begin() + got);
            if (!expected && out.size() >= 4) {
                expected = U32(out, 0);
                if (expected < 12 || expected > 0x7FFFFFFF) {
                    err = "the camera sent a container with an impossible length " + std::to_string(expected);
                    return false;
                }
                out.reserve(expected);
            }
            if (expected && out.size() >= expected) {
                if (out.size() > expected) {
                    Log("  (container longer than its length field: %zu bytes, expected %zu; extra bytes dropped)", out.size(), expected);
                    out.resize(expected);
                }
                return true;
            }
            if (expected && got % maxPacket != 0) {
                err = "short packet before the container was complete (" + std::to_string(out.size()) + " of " + std::to_string(expected) + " bytes)";
                return false;
            }
        }
    }

    PtpResult Transact(uint16_t op, const std::vector<uint32_t>& params, const std::vector<uint8_t>* dataOut = nullptr, unsigned responseTimeoutMs = 15000) {
        PtpResult r;
        auto t0 = std::chrono::steady_clock::now();
        uint32_t tid = ++transactionID;
        if (op == ptp::OpenSession) tid = transactionID = 0;  // OpenSession uses transaction ID 0

        std::vector<uint8_t> cmd;
        Put32(cmd, (uint32_t)(12 + 4 * params.size()));
        Put16(cmd, ptp::ContainerCommand);
        Put16(cmd, op);
        Put32(cmd, tid);
        for (uint32_t p : params) Put32(cmd, p);
        if (!Write(cmd, 5000, r.error)) {
            r.error = "command: " + r.error;
            r.seconds = Since(t0);
            return r;
        }
        if (dataOut) {
            std::vector<uint8_t> data;
            data.reserve(12 + dataOut->size());
            Put32(data, (uint32_t)(12 + dataOut->size()));
            Put16(data, ptp::ContainerData);
            Put16(data, op);
            Put32(data, tid);
            data.insert(data.end(), dataOut->begin(), dataOut->end());
            if (!Write(data, 15000, r.error)) {
                r.error = "data to the camera: " + r.error;
                r.seconds = Since(t0);
                return r;
            }
        }
        std::vector<uint8_t> c;
        for (int containers = 0; containers < 3; ++containers) {
            if (!ReadContainer(c, responseTimeoutMs, r.error)) {
                r.seconds = Since(t0);
                return r;
            }
            uint16_t type = U16(c, 4);
            uint32_t ctid = U32(c, 8);
            if (ctid != tid) Log("  (container for transaction %u while waiting for %u)", ctid, tid);
            if (type == ptp::ContainerData) {
                r.data.assign(c.begin() + 12, c.end());
                continue;
            }
            if (type == ptp::ContainerResponse) {
                r.code = U16(c, 6);
                for (size_t at = 12; at + 4 <= c.size(); at += 4) r.params.push_back(U32(c, at));
                r.transportOK = true;
                r.seconds = Since(t0);
                return r;
            }
            Log("  (unexpected container type %u on the bulk pipe: %s)", type, Hex(c, 24).c_str());
        }
        r.error = "no response container";
        r.seconds = Since(t0);
        return r;
    }
};

static std::string Describe(const char* what, const PtpResult& r) {
    char b[512];
    if (!r.transportOK) {
        snprintf(b, sizeof(b), "%s: TRANSPORT FAILED (%s) after %.2f s", what, r.error.c_str(), r.seconds);
        return b;
    }
    std::string params;
    for (size_t i = 0; i < r.params.size(); ++i) {
        char p[16];
        snprintf(p, sizeof(p), "%s%u", i ? ", " : "", r.params[i]);
        params += p;
    }
    snprintf(b, sizeof(b), "%s: %s, params [%s], %zu data bytes, %.3f s", what, ResponseName(r.code).c_str(), params.c_str(), r.data.size(), r.seconds);
    return b;
}

// ---------------------------------------------------------------------------
// Steps and summary

struct StepResult {
    std::string name;
    std::string outcome;  // PASS, FAIL, SKIPPED, INFO
    std::string note;
};
static std::vector<StepResult> gSteps;

static void Record(const std::string& name, const std::string& outcome, const std::string& note = "") {
    gSteps.push_back({name, outcome, note});
    Log("== %s: %s%s%s", name.c_str(), outcome.c_str(), note.empty() ? "" : " - ", note.c_str());
}

static std::string gOutDir;

static bool SaveFile(const std::string& name, const std::vector<uint8_t>& data, std::string& path) {
    std::string safe;
    for (char c : name) {
        bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        safe += ok ? c : '_';
    }
    if (safe.empty() || safe[0] == '.') safe = "file" + safe;
    std::string full = gOutDir + "/" + safe;
    FILE* f = fopen(full.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    path = full;
    return ok;
}

// ---------------------------------------------------------------------------
// Pentax status block (GetAllConditions), offsets from docs/PROTOCOL.md

struct Conditions {
    std::vector<uint8_t> raw;
    uint32_t state() const { return U32(raw, 24) & 0xFF; }
    uint32_t candidateFlag() const { return U32(raw, 32); }
    uint32_t candidateHandle() const { return U32(raw, 36); }
    uint32_t activity() const { return U32(raw, 104); }
    uint32_t exposureMode() const { return U32(raw, 184); }
    uint32_t afMode() const { return U32(raw, 196); }
    uint32_t openAv() const { return U32(raw, 328); }
    uint32_t driveMode() const { return U32(raw, 492); }
    uint32_t changeable() const { return U32(raw, 504); }
    uint32_t fileFormat() const { return raw.size() >= 528 ? U32(raw, 524) : 0xFFFFFFFF; }
    bool hasCandidate() const { return candidateFlag() == 1 && candidateHandle() != 0; }
    bool isBusy() const { return (activity() & 0x3) != 0 || (changeable() & 0x20) != 0; }
    bool isMovieMode() const { return (activity() & 0x100) != 0; }
    bool isContinuous() const { uint32_t d = driveMode(); return d == 4 || d == 5 || d == 6; }
    std::string summary() const {
        char b[300];
        snprintf(b, sizeof(b), "state %u, file waiting %u (handle %u), activity 0x%X, exposure mode %u, AF mode %u, open aperture %u, drive %u, changeable 0x%X, file format %d",
                 state(), candidateFlag(), candidateHandle(), activity(), exposureMode(), afMode(), openAv(), driveMode(), changeable(), (int)fileFormat());
        return b;
    }
};

// ---------------------------------------------------------------------------
// The probe: the same camera steps as the Windows PentaxProbe, plus focus moves

class Probe {
public:
    UsbCamera& cam;
    const Model* model = nullptr;
    bool vendorMode = false;
    bool liveView = false;
    int photosSaved = 0;

    explicit Probe(UsbCamera& c) : cam(c) {}

    bool Conditions_(Conditions& c, bool logIt) {
        PtpResult r = cam.Transact(pentax::GetAllConditions, {});
        if (logIt) Log("%s", Describe("GetAllConditions (0x900F)", r).c_str());
        if (!r.isOK() || r.data.size() < 508) return false;
        c.raw = r.data;
        return true;
    }

    bool SetLiveView(bool on) {
        std::vector<uint8_t> value = {(uint8_t)(on ? 1 : 0)};
        PtpResult r = cam.Transact(ptp::SetDevicePropValue, {pentax::PropUsbLiveView}, &value);
        Log("%s", Describe(on ? "Live view on (SetDevicePropValue 0xD035 = 1)" : "Live view off (SetDevicePropValue 0xD035 = 0)", r).c_str());
        if (r.isOK()) liveView = on;
        return r.isOK();
    }

    // One live view frame as a JPEG, or empty.
    std::vector<uint8_t> Frame(PtpResult* last = nullptr) {
        PtpResult f = cam.Transact(pentax::GetLiveViewFrame, {}, nullptr, 5000);
        if (last) *last = f;
        std::vector<uint8_t> jpeg;
        if (f.isOK())
            for (size_t i = 0; i + 2 < f.data.size(); ++i)
                if (f.data[i] == 0xFF && f.data[i + 1] == 0xD8 && f.data[i + 2] == 0xFF) {
                    jpeg.assign(f.data.begin() + (long)i, f.data.end());
                    break;
                }
        return jpeg;
    }

    void LeaveEverything() {
        if (liveView) {
            SetLiveView(false);
            Sleep_(1.5);
        }
        if (vendorMode && model) {
            PtpResult r = cam.Transact(pentax::SetVendorMode, {pentax::VendorID, model->modelNumber, 0, 1, 0});
            Log("%s", Describe("Leave control mode (SetVendorMode off)", r).c_str());
            Record("Leave Pentax control mode", r.isOK() ? "PASS" : "FAIL", r.isOK() ? "" : Describe("SetVendorMode", r));
            vendorMode = false;
        }
    }

    // The Pentax download sequence, as in TetherEngine.download in the Mac app.
    bool Download(const char* label) {
        auto t0 = std::chrono::steady_clock::now();
        std::string step = std::string("Download ") + label;
        PtpResult info = cam.Transact(pentax::GetTransferCandidateFileInfo, {0});
        Log("%s", Describe("GetTransferCandidateFileInfo (0x900B)", info).c_str());
        if (!info.isOK() || info.data.size() < 4) {
            Record(step, "FAIL", "no candidate info");
            return false;
        }
        static const char* ext[] = {"bin", "JPG", "PEF", "DNG", "TIF"};
        uint8_t format = info.data[0];
        std::string name;
        for (int i = 0, at = 4; i < info.data[3] && at + 1 < (int)info.data.size(); ++i, at += 2) {
            uint16_t ch = U16(info.data, (size_t)at);
            if (!ch) break;
            AppendUtf8(name, ch);
        }
        if (name.empty()) name = std::string("photo.") + (format <= 4 ? ext[format] : "bin");
        Log("Candidate file: %s, format %u, quality %u, size code %u", name.c_str(), format, info.data[1], info.data[2]);

        std::vector<uint8_t> file;
        size_t position = 0;
        bool began = false, ended = false;
        int commands = 0, restarts = 0, reads = 0;
        size_t blocks = 0;
        while (!ended) {
            if (Stopping()) { Log("Stopped by Ctrl+C during the download"); return false; }
            if (++commands > 100000) { Record(step, "FAIL", "too many file commands"); return false; }
            PtpResult opr = cam.Transact(pentax::GetCamFileOperationCommand, {});
            if (!opr.isOK() || opr.data.size() < 5) {
                Log("%s", Describe("GetCamFileOperationCommand (0x900C)", opr).c_str());
                Record(step, "FAIL", "file command failed");
                return false;
            }
            uint8_t kind = opr.data[0];
            int32_t value = (int32_t)U32(opr.data, 1);
            static const char* names[] = {"?", "begin", "end", "read", "seek from start", "seek from current", "seek from end"};
            if (commands <= 3 || kind != 3) Log("file command %s(%d)", kind <= 6 ? names[kind] : "unknown", value);
            if (commands == 1 && kind != 1) { Record(step, "FAIL", "first file command wasn't begin"); return false; }
            switch (kind) {
                case 1:
                    if (began) {
                        ++restarts;
                        if (restarts > 80) { Record(step, "FAIL", "the camera started the file over 80 times"); return false; }
                        Log("The camera started the file over (%d), most likely still writing it", restarts);
                        file.clear();
                        position = 0;
                        Sleep_(0.3);
                    }
                    began = true;
                    break;
                case 2:
                    ended = true;
                    break;
                case 3: {
                    if (value <= 0) { Record(step, "FAIL", "read of zero bytes"); return false; }
                    ++reads;
                    size_t remaining = (size_t)value;
                    while (remaining > 0) {
                        if (Stopping()) { Log("Stopped by Ctrl+C during the download"); return false; }
                        uint32_t request = (uint32_t)std::min<size_t>(remaining, 2 * 1024 * 1024);
                        PtpResult blk = cam.Transact(pentax::GetTransferFileDataBlock, {request});
                        if (!blk.isOK()) {
                            Log("%s", Describe("GetTransferFileDataBlock (0x900D)", blk).c_str());
                            Record(step, "FAIL", "data block failed");
                            return false;
                        }
                        size_t valid = blk.params.empty() ? blk.data.size() : (size_t)blk.params[0];
                        if (valid > blk.data.size() || valid > request || valid == 0) {
                            Log("Block says %zu valid bytes, got %zu, asked %u", valid, blk.data.size(), request);
                            Record(step, "FAIL", "bad data block");
                            return false;
                        }
                        ++blocks;
                        if (position + valid > file.size()) file.resize(position + valid);
                        std::copy(blk.data.begin(), blk.data.begin() + (long)valid, file.begin() + (long)position);
                        position += valid;
                        remaining -= valid;
                        if (valid < request) {
                            Log("short block: %zu of %u bytes, %zu left in this read", valid, request, remaining);
                            break;
                        }
                    }
                    break;
                }
                case 4: case 5: case 6: {
                    long long base = kind == 4 ? 0 : (kind == 5 ? (long long)position : (long long)file.size());
                    long long target = base + value;
                    if (target < 0 || target > 0x7FFFFFFFLL) { Record(step, "FAIL", "bad seek"); return false; }
                    position = (size_t)target;
                    break;
                }
                default:
                    Record(step, "FAIL", "unknown file command");
                    return false;
            }
        }
        double seconds = Since(t0);
        std::string check = "unrecognised start";
        if (file.size() >= 4 && file[0] == 0xFF && file[1] == 0xD8) {
            bool endMarker = false;
            for (size_t i = file.size() >= 64 ? file.size() - 64 : 0; i + 1 < file.size(); ++i)
                if (file[i] == 0xFF && file[i + 1] == 0xD9) endMarker = true;
            check = endMarker ? "JPEG, end marker present" : "JPEG, END MARKER MISSING";
        } else if (file.size() >= 4 && ((file[0] == 0x49 && file[1] == 0x49) || (file[0] == 0x4D && file[1] == 0x4D))) {
            check = "TIFF-based RAW (PEF/DNG)";
        }
        std::string path;
        bool saved = !file.empty() && SaveFile(name, file, path);
        PtpResult fin = cam.Transact(pentax::DeleteTransferCandidate, {});
        Log("%s", Describe("DeleteTransferCandidate (0x900E, the photo stays on the card)", fin).c_str());
        char note[600];
        snprintf(note, sizeof(note), "%s: %zu bytes in %.2f s (%.1f MB/s), %d file commands, %d reads, %zu blocks, %d restarts, %s%s%s",
                 name.c_str(), file.size(), seconds, seconds > 0 ? (double)file.size() / seconds / 1e6 : 0.0, commands, reads, blocks, restarts,
                 check.c_str(), saved ? ", saved to " : ", NOT SAVED", saved ? path.c_str() : "");
        Record(step, saved && fin.isOK() ? "PASS" : "FAIL", note);
        if (saved) ++photosSaved;
        return saved;
    }

    // New in the Linux probe: one move of 3 focus steps farther, then 3 nearer,
    // in live view, with a live view frame saved after each. Moves of 3 steps
    // work on the KP (docs/PROTOCOL.md); a single step can be refused there.
    void FocusMoves() {
        const char* step = "Focus moves (vendor command 0x9016 or 0x9017)";
        Conditions c;
        if (!Conditions_(c, false)) { Record(step, "FAIL", "no status block before the move"); return; }
        if (c.afMode() == 0) {
            Record(step, "SKIPPED", "the camera or lens is set to manual focus; set AF to test focus moves");
            return;
        }
        bool ok = true;
        std::string notes;
        const int steps = 3;
        for (int pass = 0; pass < 2 && !Stopping(); ++pass) {
            bool far = pass == 0;
            PtpResult r;
            if (model->newFocus) {
                if (c.openAv() == 0) { Record(step, "FAIL", "the camera reported no open aperture, needed for 0x9017"); return; }
                int unit = (int)c.openAv() * 5 / 6;
                int32_t displacement = unit * steps * (far ? 1 : -1);
                r = cam.Transact(pentax::FocusControlNew, {(uint32_t)displacement});
                char what[160];
                snprintf(what, sizeof(what), "Focus %d steps %s (0x9017, displacement %d)", steps, far ? "farther" : "nearer", displacement);
                Log("%s", Describe(what, r).c_str());
            } else {
                r = cam.Transact(pentax::FocusControl, {(uint32_t)(5 * steps), far ? 1u : 0u});
                char what[160];
                snprintf(what, sizeof(what), "Focus %d steps %s (0x9016, amount %d, direction %d)", steps, far ? "farther" : "nearer", 5 * steps, far ? 1 : 0);
                Log("%s", Describe(what, r).c_str());
            }
            if (!r.isOK()) {
                ok = false;
                notes += std::string(far ? "far: " : "near: ") + (r.transportOK ? ResponseName(r.code) : r.error) + "; ";
            }
            Sleep_(1.0);
            std::vector<uint8_t> frame;
            for (int tries = 0; tries < 10 && frame.empty() && !Stopping(); ++tries) {
                frame = Frame();
                if (frame.empty()) Sleep_(0.2);
            }
            std::string path;
            if (!frame.empty() && SaveFile(far ? "liveview-after-far.jpg" : "liveview-after-near.jpg", frame, path))
                Log("Saved the live view after the move to %s", path.c_str());
        }
        Record(step, ok ? "PASS" : "FAIL",
               ok ? "the camera accepted both moves; compare liveview-after-far.jpg and liveview-after-near.jpg to see the lens moved"
                  : notes);
    }

    int Run(int productID, bool doLiveView, bool doFocus, bool doShot) {
        // 1. GetDeviceInfo
        PtpResult di = cam.Transact(ptp::GetDeviceInfo, {});
        Log("%s", Describe("GetDeviceInfo (0x1001)", di).c_str());
        if (!di.isOK()) {
            Record("Read camera info (GetDeviceInfo)", "FAIL", di.transportOK ? ResponseName(di.code) : di.error);
            return 1;
        }
        Reader rd(di.data);
        uint16_t stdVersion = rd.u16();
        uint32_t extID = rd.u32();
        uint16_t extVersion = rd.u16();
        std::string extDesc = rd.str();
        rd.u16();  // functional mode
        std::vector<uint16_t> ops = rd.arr16();
        rd.arr16();  // events
        std::vector<uint16_t> props = rd.arr16();
        rd.arr16();  // capture formats
        rd.arr16();  // image formats
        std::string manufacturer = rd.str();
        std::string modelName = rd.str();
        std::string firmware = rd.str();
        // The serial number follows; it is never read into the log.
        Log("Camera: %s %s, firmware %s, PTP version %u, vendor extension %u version %u \"%s\"",
            manufacturer.c_str(), modelName.c_str(), firmware.c_str(), stdVersion, extID, extVersion, extDesc.c_str());
        std::string opList;
        for (uint16_t o : ops) {
            char b[10];
            snprintf(b, sizeof(b), "%s%04X", opList.empty() ? "" : " ", o);
            opList += b;
        }
        Log("Operations listed (%zu): %s", ops.size(), opList.c_str());
        Log("Device properties listed: %zu", props.size());
        Record("Read camera info (GetDeviceInfo)", rd.ok ? "PASS" : "FAIL", modelName + ", firmware " + firmware);

        // 2. Battery level, standard PTP
        PtpResult bat = cam.Transact(ptp::GetDevicePropValue, {ptp::PropBatteryLevel});
        Log("%s", Describe("Battery level (GetDevicePropValue 0x5001)", bat).c_str());
        Record("Read battery level", bat.isOK() && !bat.data.empty() ? "PASS" : "FAIL",
               bat.isOK() && !bat.data.empty() ? "value " + std::to_string(bat.data[0]) : (bat.transportOK ? ResponseName(bat.code) : bat.error));

        model = Identify(modelName, productID);
        if (!model) {
            Record("Identify the body", "FAIL", "not a body PentaxUtility controls over USB; stopping before Pentax commands");
            return 1;
        }
        Log("Identified %s: model number %u, focus command %s", model->name, model->modelNumber, model->newFocus ? "0x9017" : "0x9016");

        // 3. Pentax control mode
        PtpResult vm = cam.Transact(pentax::SetVendorMode, {pentax::VendorID, model->modelNumber, 1, 1, 0});
        Log("%s", Describe("Enter control mode (SetVendorMode 0x9001)", vm).c_str());
        if (!vm.isOK()) {
            Record("Enter Pentax control mode (vendor command 0x9001)", "FAIL",
                   vm.transportOK ? "the camera answered " + ResponseName(vm.code) : "the command didn't get through: " + vm.error);
            return 1;
        }
        vendorMode = true;
        Record("Enter Pentax control mode (vendor command 0x9001)", "PASS");

        // 4. Status block
        Conditions c;
        bool haveConditions = Conditions_(c, true);
        if (haveConditions) {
            Log("Status block: %zu bytes. %s", c.raw.size(), c.summary().c_str());
            Log("Status block start: %s", Hex(c.raw, 64).c_str());
        }
        Record("Read status block (vendor command 0x900F)", haveConditions ? "PASS" : "FAIL",
               haveConditions ? std::to_string(c.raw.size()) + " bytes" : "");
        if (!haveConditions) { LeaveEverything(); return 1; }

        if (c.hasCandidate()) {
            Log("A photo was already waiting in the camera; downloading it first");
            Download("of a photo already waiting");
            Conditions_(c, false);
        }

        // 5. Live view, and focus moves while it runs
        if (doLiveView && !Stopping()) {
            if (SetLiveView(true)) {
                Record("Live view on (data sent to the camera)", "PASS");
                Sleep_(0.5);
                std::vector<uint8_t> first;
                int tries = 0, frames = 0;
                auto t0 = std::chrono::steady_clock::now();
                while (Since(t0) < 6 && !Stopping()) {
                    PtpResult f;
                    std::vector<uint8_t> jpeg = Frame(&f);
                    ++tries;
                    if (f.isOK() && f.data.size() > 3) {
                        ++frames;
                        if (first.empty()) {
                            Log("%s", Describe("First live view frame (0x9006)", f).c_str());
                            first = jpeg;
                            if (first.empty()) Log("The frame has no JPEG start marker: %s", Hex(f.data, 32).c_str());
                        }
                        if (frames >= 30) break;
                    } else if (tries <= 3 || !f.transportOK) {
                        Log("%s", Describe("Live view frame (0x9006)", f).c_str());
                        if (!f.transportOK) break;
                        Sleep_(0.2);
                    }
                }
                double secs = Since(t0);
                std::string path;
                bool saved = !first.empty() && SaveFile("liveview-frame.jpg", first, path);
                char note[300];
                snprintf(note, sizeof(note), "%d frames in %.1f s (%.1f a second), %d requests%s%s", frames, secs, secs > 0 ? frames / secs : 0.0, tries,
                         saved ? ", first frame saved to " : "", saved ? path.c_str() : "");
                Record("Live view frames (vendor command 0x9006)", saved ? "PASS" : "FAIL", note);

                if (doFocus && !Stopping()) FocusMoves();
                else if (!doFocus) Record("Focus moves", "SKIPPED", "--no-focus");

                bool off = SetLiveView(false);
                Record("Live view off", off ? "PASS" : "FAIL");
                Sleep_(1.5);
            } else {
                Record("Live view on (data sent to the camera)", "FAIL");
            }
        } else if (!doLiveView) {
            Record("Live view and focus moves", "SKIPPED", "--no-liveview");
        }

        // 6. One shot without autofocus, then the download
        if (doShot && !Stopping()) {
            Conditions_(c, false);
            double waited = 0;
            while (c.isBusy() && waited < 5) { Sleep_(0.25); waited += 0.25; Conditions_(c, false); }
            Log("Before the shot: %s", c.summary().c_str());
            if (c.isMovieMode()) {
                Record("Take a photo (vendor command 0x9011)", "SKIPPED", "the camera is in movie mode; switch it to still photos");
            } else if (c.isContinuous()) {
                Record("Take a photo (vendor command 0x9011)", "SKIPPED", "the camera is in continuous drive; set single frame");
            } else {
                PtpResult cap = cam.Transact(pentax::InitiateCapture, {0, 2, 0, 0, 0});
                int tries = 1;
                while (cap.transportOK && cap.code == ptp::DeviceBusy && tries < 4) {
                    Sleep_(0.4);
                    cap = cam.Transact(pentax::InitiateCapture, {0, 2, 0, 0, 0});
                    ++tries;
                }
                Log("%s", Describe("Take a photo without autofocus (InitiateCapture 0x9011, focus mode 2)", cap).c_str());
                Record("Take a photo (vendor command 0x9011)", cap.isOK() ? "PASS" : "FAIL",
                       cap.isOK() ? "" : (cap.transportOK ? ResponseName(cap.code) : cap.error));
                if (cap.isOK()) {
                    auto t0 = std::chrono::steady_clock::now();
                    bool got = false;
                    while (Since(t0) < 40 && !Stopping()) {
                        if (Conditions_(c, false) && c.hasCandidate()) { got = true; break; }
                        Sleep_(0.25);
                    }
                    if (!got) {
                        Record("Download the photo", "FAIL", "the camera reported no new file within 40 s");
                    } else {
                        Log("File waiting after %.2f s: %s", Since(t0), c.summary().c_str());
                        Download("the photo");
                        // With RAW+JPEG the second file follows the first.
                        auto t1 = std::chrono::steady_clock::now();
                        while (Since(t1) < 6 && !Stopping()) {
                            if (Conditions_(c, false) && c.hasCandidate()) {
                                Download("the second file of RAW+JPEG");
                                break;
                            }
                            Sleep_(0.25);
                        }
                    }
                }
            }
        } else if (!doShot) {
            Record("Take a photo", "SKIPPED", "--no-shot");
        }

        LeaveEverything();
        return 0;
    }
};

// ---------------------------------------------------------------------------
// Finding the camera on USB

struct UsbCandidate {
    libusb_device* dev = nullptr;
    int bus = 0, address = 0, productID = 0;
    std::string port;          // like 1-2.3, from the USB topology; holds no serial number
    int configValue = 1;
    int ptpInterface = -1;     // class 6, subclass 1, protocol 1
    bool massStorage = false;  // class 8: a camera in MSC mode
};

static std::string Sysfs(const std::string& path) { return Trim(ReadFileText(path)); }

static std::string DriverOf(const std::string& port, int configValue, int iface) {
    char rel[128];
    snprintf(rel, sizeof(rel), "/sys/bus/usb/devices/%s:%d.%d/driver", port.c_str(), configValue, iface);
    char target[512];
    ssize_t n = readlink(rel, target, sizeof(target) - 1);
    if (n <= 0) return "none";
    target[n] = 0;
    const char* slash = strrchr(target, '/');
    return slash ? slash + 1 : target;
}

static std::vector<UsbCandidate> ListRicohUsbDevices(libusb_device** list, ssize_t count) {
    std::vector<UsbCandidate> found;
    for (ssize_t i = 0; i < count; ++i) {
        libusb_device_descriptor dd;
        if (libusb_get_device_descriptor(list[i], &dd) != 0 || dd.idVendor != pentax::VendorUSB) continue;
        UsbCandidate c;
        c.dev = list[i];
        c.bus = libusb_get_bus_number(list[i]);
        c.address = libusb_get_device_address(list[i]);
        c.productID = dd.idProduct;
        uint8_t ports[8];
        int np = libusb_get_port_numbers(list[i], ports, 8);
        c.port = std::to_string(c.bus) + "-";
        for (int p = 0; p < np; ++p) c.port += (p ? "." : "") + std::to_string(ports[p]);
        static const char* speeds[] = {"unknown", "low", "full (USB 1.1)", "high (USB 2)", "super (USB 3)", "super plus (USB 3.1)"};
        int sp = libusb_get_device_speed(list[i]);
        std::string product = Sysfs("/sys/bus/usb/devices/" + c.port + "/product");
        Log("USB device from Ricoh Imaging: \"%s\", 25FB:%04X, bus %03d device %03d, port %s, speed %s",
            product.c_str(), c.productID, c.bus, c.address, c.port.c_str(), sp >= 0 && sp <= 5 ? speeds[sp] : "?");
        libusb_config_descriptor* cfg = nullptr;
        if (libusb_get_active_config_descriptor(list[i], &cfg) == 0 && cfg) {
            c.configValue = cfg->bConfigurationValue;
            for (int f = 0; f < cfg->bNumInterfaces; ++f) {
                for (int a = 0; a < cfg->interface[f].num_altsetting; ++a) {
                    const libusb_interface_descriptor& d = cfg->interface[f].altsetting[a];
                    std::string eps;
                    for (int e = 0; e < d.bNumEndpoints; ++e) {
                        const libusb_endpoint_descriptor& ep = d.endpoint[e];
                        int type = ep.bmAttributes & 3;
                        char b[64];
                        snprintf(b, sizeof(b), "%s0x%02X %s %s %d", eps.empty() ? "" : ", ", ep.bEndpointAddress,
                                 type == 2 ? "bulk" : type == 3 ? "interrupt" : type == 1 ? "isochronous" : "control",
                                 (ep.bEndpointAddress & 0x80) ? "in" : "out", ep.wMaxPacketSize);
                        eps += b;
                    }
                    Log("  interface %d alt %d: class %d subclass %d protocol %d, kernel driver %s, endpoints [%s]", d.bInterfaceNumber, a,
                        d.bInterfaceClass, d.bInterfaceSubClass, d.bInterfaceProtocol, DriverOf(c.port, c.configValue, d.bInterfaceNumber).c_str(), eps.c_str());
                    if (d.bInterfaceClass == 6 && d.bInterfaceSubClass == 1 && c.ptpInterface < 0) c.ptpInterface = d.bInterfaceNumber;
                    if (d.bInterfaceClass == 8) c.massStorage = true;
                }
            }
            libusb_free_config_descriptor(cfg);
        } else {
            Log("  couldn't read its configuration");
        }
        found.push_back(c);
    }
    if (found.empty()) Log("No USB device from Ricoh Imaging (vendor ID 25FB) is plugged in and switched on.");
    return found;
}

// Who may open the camera's device file, and what udev says about it.
static bool CheckAccess(const UsbCandidate& c) {
    char path[64];
    snprintf(path, sizeof(path), "/dev/bus/usb/%03d/%03d", c.bus, c.address);
    struct stat st;
    if (stat(path, &st) != 0) {
        Log("Device file %s: not found (%s)", path, strerror(errno));
        return false;
    }
    struct passwd* pw = getpwuid(st.st_uid);
    struct group* gr = getgrgid(st.st_gid);
    bool acl = getxattr(path, "system.posix_acl_access", nullptr, 0) > 0;
    Log("Device file %s: mode %03o, owner %s, group %s, %s", path, st.st_mode & 0777, pw ? pw->pw_name : "?", gr ? gr->gr_name : "?",
        acl ? "with an access list (as udev's uaccess tag gives the desktop user)" : "no access list");
    bool ran = false;
    std::string props = RunCapture({"udevadm", "info", "--query=property", std::string("--name=") + path}, ran);
    if (ran) {
        static const char* keep[] = {"ID_GPHOTO2=", "ID_MEDIA_PLAYER=", "ID_MTP_DEVICE=", "TAGS=", "CURRENT_TAGS=", "ID_USB_INTERFACES=", "DRIVER=", "ID_PTP"};
        for (const auto& line : Lines(props))
            for (const char* k : keep)
                if (line.rfind(k, 0) == 0) Log("  udev: %s", line.c_str());
    } else {
        Log("  udevadm didn't answer, so udev's view of the camera isn't shown");
    }
    bool ok = access(path, R_OK | W_OK) == 0;
    Log("This user (%s) %s read and write it", Env("USER").c_str(), ok ? "can" : "can NOT");
    return ok;
}

static bool Writable(const std::string& dir) { return access(dir.c_str(), W_OK) == 0; }

static std::string ProgramDir() {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return ".";
    exe[n] = 0;
    std::string s = exe;
    size_t slash = s.find_last_of('/');
    return slash == std::string::npos ? "." : s.substr(0, slash);
}

static void PrintUdevHelp() {
    printf("\nTo let your user open Pentax cameras without root, add this udev rule once:\n\n");
    printf("  echo 'SUBSYSTEM==\"usb\", ATTR{idVendor}==\"25fb\", TAG+=\"uaccess\"' | sudo tee /etc/udev/rules.d/70-pentaxutility.rules\n");
    printf("  sudo udevadm control --reload-rules\n\n");
    printf("Then unplug the camera and plug it in again. The same rule is in 70-pentaxutility.rules beside this program.\n");
}

int main(int argc, char** argv) {
    gStart = std::chrono::steady_clock::now();
    bool doShot = true, doLiveView = true, doFocus = true, doRelease = true;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--no-shot") doShot = false;
        else if (a == "--no-liveview") doLiveView = false;
        else if (a == "--no-focus") doFocus = false;
        else if (a == "--no-release") doRelease = false;
        else if (a == "--udev-rule") { fputs(kUdevRule, stdout); return 0; }
        else if (a == "--version") { printf("PentaxProbe %s\n", kVersion); return 0; }
        else {
            printf("Usage: %s [--no-shot] [--no-liveview] [--no-focus] [--no-release] [--udev-rule] [--version]\n", argv[0]);
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }

    // Output folder beside the program, or in the current folder, or at home.
    time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    char stamp[64];
    strftime(stamp, sizeof(stamp), "PentaxProbe-%Y%m%d-%H%M%S", &lt);
    std::string base = ProgramDir();
    if (!Writable(base)) {
        char cwd[4096];
        base = getcwd(cwd, sizeof(cwd)) && Writable(cwd) ? cwd : Env("HOME");
    }
    gOutDir = base + "/" + stamp;
    if (mkdir(gOutDir.c_str(), 0755) != 0) {
        gOutDir = std::string("/tmp/") + stamp;
        mkdir(gOutDir.c_str(), 0755);
    }
    gLog = fopen((gOutDir + "/PentaxProbe.log").c_str(), "w");
    signal(SIGINT, OnSignal);
    signal(SIGTERM, OnSignal);

    struct utsname un;
    uname(&un);
    Log("PentaxProbe %s, the camera test for PentaxUtility for Linux", kVersion);
    Log("%s, kernel %s, %s", OsName().c_str(), un.release, un.machine);
    Log("Desktop: %s, session %s%s", Env("XDG_CURRENT_DESKTOP").empty() ? "unknown" : Env("XDG_CURRENT_DESKTOP").c_str(),
        Env("XDG_SESSION_TYPE").empty() ? "unknown" : Env("XDG_SESSION_TYPE").c_str(), geteuid() == 0 ? ", RUNNING AS ROOT" : "");
    Log("Output folder: %s", gOutDir.c_str());
    Log("Options: live view %s, focus moves %s, test shot %s, release from GNOME Files %s", doLiveView ? "on" : "off",
        doFocus ? "on" : "off", doShot ? "on" : "off", doRelease ? "on" : "off");

    int exitCode = 1;
    libusb_context* ctx = nullptr;
    int rc = libusb_init(&ctx);
    const libusb_version* v = libusb_get_version();
    Log("libusb %u.%u.%u", v->major, v->minor, v->micro);
    if (rc != 0) {
        Log("libusb didn't start: %s", libusb_error_name(rc));
        Record("Start libusb", "FAIL", libusb_error_name(rc));
    } else {
        Log("-- USB devices");
        libusb_device** list = nullptr;
        ssize_t count = libusb_get_device_list(ctx, &list);
        std::vector<UsbCandidate> found = count >= 0 ? ListRicohUsbDevices(list, count) : std::vector<UsbCandidate>();
        const UsbCandidate* chosen = nullptr;
        for (const auto& c : found)
            if (c.ptpInterface >= 0) { chosen = &c; break; }
        if (found.empty()) {
            Record("Camera seen on USB", "FAIL", "check the cable carries data, the camera is on and in PTP mode");
        } else if (!chosen) {
            bool msc = std::any_of(found.begin(), found.end(), [](const UsbCandidate& c) { return c.massStorage; });
            Record("Camera seen on USB", "FAIL", msc ? "the camera is connected as a drive (USB set to MSC); set its USB connection to PTP"
                                                     : "the Ricoh device has no still-image (PTP) interface");
        } else {
            Record("Camera seen on USB", "PASS", "PTP interface " + std::to_string(chosen->ptpInterface));
        }

        Log("-- Other programs");
        std::vector<std::string> programs = CameraPrograms();
        std::string plist;
        for (const auto& p : programs) plist += (plist.empty() ? "" : ", ") + p;
        Log("Programs running that can open cameras: %s", plist.empty() ? "none" : plist.c_str());
        bool gioRan = false;
        std::vector<std::string> mounts = GphotoMounts(gioRan);
        if (!gioRan) Log("`gio mount -l` didn't run, so GNOME Files mounts aren't shown");
        for (const auto& m : mounts) Log("GNOME Files (gvfs) has a camera mounted: %s", ForLog(m).c_str());

        if (chosen) {
            Log("-- Access without root");
            bool access = CheckAccess(*chosen);
            if (geteuid() == 0) Record("Device file open to this user without root", "SKIPPED", "the probe runs as root; run it again without sudo");
            else Record("Device file open to this user without root", access ? "PASS" : "FAIL", access ? "" : "a udev rule is needed; see the end of this log");

            Log("-- Opening the camera");
            libusb_device_handle* h = nullptr;
            rc = libusb_open(chosen->dev, &h);
            if (rc != 0) {
                Record("Open the camera", "FAIL", std::string(libusb_error_name(rc)) + (rc == LIBUSB_ERROR_ACCESS ? " (no permission: the udev rule is needed)" : ""));
            } else {
                Record("Open the camera", "PASS");
                libusb_set_auto_detach_kernel_driver(h, 1);
                std::string mount = MountFor(mounts, chosen->bus, chosen->address);
                if (!mount.empty()) Log("GNOME Files has this camera mounted as %s", ForLog(mount).c_str());
                rc = libusb_claim_interface(h, chosen->ptpInterface);
                if (rc == 0) {
                    Record("Claim the camera's PTP interface", "PASS", mount.empty() ? "GNOME Files wasn't holding it" : "");
                } else {
                    Log("Claiming the interface failed: %s", libusb_error_name(rc));
                    if (rc == LIBUSB_ERROR_BUSY && !mount.empty() && doRelease) {
                        Record("Claim the camera's PTP interface", "INFO", "busy: GNOME Files (gvfs) was holding the camera, as expected on GNOME");
                        bool ok = false;
                        auto t0 = std::chrono::steady_clock::now();
                        RunCapture({"gio", "mount", "-u", mount}, ok);
                        Log("`gio mount -u %s` %s after %.2f s", ForLog(mount).c_str(), ok ? "succeeded" : "FAILED", Since(t0));
                        for (int tries = 0; tries < 10; ++tries) {
                            Sleep_(0.5);
                            rc = libusb_claim_interface(h, chosen->ptpInterface);
                            if (rc == 0) break;
                        }
                        Record("Release from GNOME Files (gio mount -u), then claim", rc == 0 ? "PASS" : "FAIL",
                               rc == 0 ? "" : std::string("still ") + libusb_error_name(rc) + " after unmounting");
                    } else if (rc == LIBUSB_ERROR_BUSY) {
                        Record("Claim the camera's PTP interface", "FAIL",
                               mount.empty() ? "busy: another program holds the camera (" + (plist.empty() ? std::string("none found by name") : plist) + ")"
                                             : "busy: GNOME Files holds the camera, and --no-release was given");
                    } else {
                        Record("Claim the camera's PTP interface", "FAIL", libusb_error_name(rc));
                    }
                }

                if (rc == 0) {
                    UsbCamera cam;
                    cam.h = h;
                    cam.interfaceNumber = chosen->ptpInterface;
                    libusb_config_descriptor* cfg = nullptr;
                    if (libusb_get_active_config_descriptor(chosen->dev, &cfg) == 0 && cfg) {
                        for (int f = 0; f < cfg->bNumInterfaces; ++f) {
                            const libusb_interface_descriptor& d = cfg->interface[f].altsetting[0];
                            if (d.bInterfaceNumber != chosen->ptpInterface) continue;
                            for (int e = 0; e < d.bNumEndpoints; ++e) {
                                const libusb_endpoint_descriptor& ep = d.endpoint[e];
                                int type = ep.bmAttributes & 3;
                                bool in = ep.bEndpointAddress & 0x80;
                                if (type == 2 && in && !cam.epIn) { cam.epIn = ep.bEndpointAddress; cam.maxPacket = ep.wMaxPacketSize; }
                                else if (type == 2 && !in && !cam.epOut) cam.epOut = ep.bEndpointAddress;
                                else if (type == 3 && in && !cam.epEvent) cam.epEvent = ep.bEndpointAddress;
                            }
                        }
                        libusb_free_config_descriptor(cfg);
                    }
                    if (cam.maxPacket <= 0) cam.maxPacket = 512;
                    Log("Endpoints: bulk in 0x%02X, bulk out 0x%02X, events 0x%02X, packet size %d", cam.epIn, cam.epOut, cam.epEvent, cam.maxPacket);
                    if (!cam.epIn || !cam.epOut) {
                        Record("Find the camera's endpoints", "FAIL", "no bulk endpoints on the PTP interface");
                    } else {
                        cam.StartEvents();

                        // Files may try to mount the camera again while the probe has it.
                        Sleep_(2.0);
                        bool again = false;
                        std::string remount = MountFor(GphotoMounts(again), chosen->bus, chosen->address);
                        if (!remount.empty()) Log("GNOME Files lists the camera again while the probe holds it: %s", remount.c_str());
                        if (!again)
                            Record("GNOME Files leaves the camera alone while it is claimed", "INFO", "gio didn't run, so this wasn't checked");
                        else
                            Record("GNOME Files leaves the camera alone while it is claimed", remount.empty() ? "PASS" : "INFO",
                                   remount.empty() ? "" : "Files lists it again; see whether the next steps still work");

                        Log("-- Camera commands");
                        PtpResult os = cam.Transact(ptp::OpenSession, {1});
                        Log("%s", Describe("OpenSession (0x1002)", os).c_str());
                        if (os.transportOK && os.code == ptp::SessionAlreadyOpen) {
                            PtpResult cs = cam.Transact(ptp::CloseSession, {});
                            Log("%s", Describe("CloseSession (0x1003), to start afresh", cs).c_str());
                            os = cam.Transact(ptp::OpenSession, {1});
                            Log("%s", Describe("OpenSession (0x1002) again", os).c_str());
                        }
                        Record("Open a PTP session", os.isOK() ? "PASS" : "FAIL", os.isOK() ? "" : (os.transportOK ? ResponseName(os.code) : os.error));
                        if (os.isOK()) {
                            Probe probe(cam);
                            exitCode = probe.Run(chosen->productID, doLiveView, doFocus, doShot);
                            if (probe.vendorMode || probe.liveView) probe.LeaveEverything();
                            PtpResult cs = cam.Transact(ptp::CloseSession, {});
                            Log("%s", Describe("CloseSession (0x1003)", cs).c_str());
                        }
                        cam.StopEvents();
                        Log("Bytes: %.1f MB from the camera, %.1f MB to it; %d events", cam.bytesIn / 1e6, cam.bytesOut / 1e6, cam.eventCount.load());
                    }
                    libusb_release_interface(h, chosen->ptpInterface);
                }
                libusb_close(h);
            }
        }
        if (count >= 0) libusb_free_device_list(list, 1);
        libusb_exit(ctx);
    }

    Log("-- Summary");
    int failed = 0;
    bool accessFailed = false;
    for (const auto& s : gSteps) {
        if (s.outcome == "FAIL") ++failed;
        if (s.outcome == "FAIL" && (s.name.find("without root") != std::string::npos || s.note.find("udev rule") != std::string::npos)) accessFailed = true;
        Log("%-8s %s%s%s", s.outcome.c_str(), s.name.c_str(), s.note.empty() ? "" : ": ", s.note.c_str());
    }
    Log("%d steps, %d failed. Please send the whole folder %s, or at least PentaxProbe.log.", (int)gSteps.size(), failed, gOutDir.c_str());
    if (gLog) fclose(gLog);
    if (accessFailed) PrintUdevHelp();
    return failed ? 1 : exitCode;
}
