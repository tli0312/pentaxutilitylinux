// Raw PTP over USB with libusb: the Linux counterpart of the Windows
// version's WPDBridge. CameraKitLinux calls these from Swift.
//
// PentaxUtility for Linux is free software under the GNU GPL version 3.

#ifndef PENTAXUTILITY_USBBRIDGE_H
#define PENTAXUTILITY_USBBRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// One USB device that may be a camera: anything from Ricoh Imaging, and any
/// other device with a still-image (PTP) interface.
typedef struct USBDeviceInfo {
    char id[24];             // "usb:BBB,DDD", the bus and device numbers; no serial number
    char name[128];          // the device's product string, as the kernel read it
    char manufacturer[128];
    int vendorID;
    int productID;
    int bus;
    int address;
    int ptpInterface;        // interface number of class 6 (still image), or -1
    int massStorage;         // 1 when the device has a mass-storage interface (a camera in MSC mode, a card reader)
} USBDeviceInfo;

/// Lists USB devices of interest. Returns the count, or -1 with error set.
int usb_list_devices(USBDeviceInfo* out, int capacity, char* error, size_t errorLength);

/// Writes a short report of the Ricoh Imaging devices on USB, their
/// interfaces and kernel drivers, and who may open them, for the log.
void usb_report(char* out, size_t length);

typedef struct USBCamera USBCamera;

enum {
    USB_OPEN_OK = 0,
    USB_OPEN_FAILED = 1,
    USB_OPEN_NO_ACCESS = 2,   // the device file isn't open to this user: the udev rule is missing
    USB_OPEN_BUSY = 3,        // another program has claimed the camera (GNOME Files, most often)
    USB_OPEN_GONE = 4,        // no device at that bus and address any more
};

/// Opens the camera, claims its PTP interface and opens a PTP session.
USBCamera* usb_open(int bus, int address, int* status, char* error, size_t errorLength);

/// Closes the session, releases the interface and frees the camera.
void usb_close(USBCamera* camera);

typedef struct USBResult {
    int transportOK;
    uint16_t code;
    uint32_t params[5];
    int paramCount;
    uint8_t* data;           // owned by the result; free with usb_free_result
    size_t dataLength;
    char error[256];
} USBResult;

/// Runs one PTP transaction. hasDataOut sends dataOut (which may be empty) in
/// a data phase to the camera. Data from the camera, if any, comes back in
/// result->data. timeoutMs bounds the wait for the camera's answer.
void usb_transact(USBCamera* camera, uint16_t operation, const uint32_t* params, int paramCount,
                  int hasDataOut, const uint8_t* dataOut, size_t dataOutLength,
                  unsigned timeoutMs, USBResult* result);

void usb_free_result(USBResult* result);

/// The number of PTP events the camera sent on its interrupt endpoint.
int usb_event_count(USBCamera* camera);

#ifdef __cplusplus
}
#endif

#endif
