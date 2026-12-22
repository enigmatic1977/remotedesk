#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#include <cstdint>

namespace UsbIpProto {

// usbip-win2 VHCI device interface GUID: {B4030C06-DC5F-4FCC-87EB-E5515A0935C0}
static const GUID GUID_DEVINTERFACE_USBIP_VHCI = {
    0xb4030c06, 0xdc5f, 0x4fcc, { 0x87, 0xeb, 0xe5, 0x51, 0x5a, 0x09, 0x35, 0xc0 }
};

constexpr DWORD IOCTL_VHCI_PLUGIN_HARDWARE =
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA);
constexpr DWORD IOCTL_VHCI_PLUGOUT_HARDWARE =
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x801, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA);
constexpr DWORD IOCTL_VHCI_PLUGIN_HARDWARE_ONCE =
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x806, METHOD_BUFFERED, FILE_READ_DATA | FILE_WRITE_DATA);

constexpr size_t BUS_ID_SIZE = 32;
constexpr size_t SERIAL_BUFSZ = 16;

#pragma pack(push, 8)
struct VhciLocation {
    int32_t  port;          // OUT, >= 1 or 0 on error
    uint32_t location_hash; // OUT
    char busid[BUS_ID_SIZE];
    char service[32];
    char host[1025];
};

struct VhciPluginHardware {
    uint32_t size;
    VhciLocation loc;
    char serial[SERIAL_BUFSZ];
    uint8_t wsk_events;
};
static_assert(sizeof(VhciPluginHardware) == 1124, "VhciPluginHardware must match usbip2_ude.sys v0.9.8.1 ABI");

struct VhciPlugoutHardware {
    uint32_t size;
    int32_t  port; // <= 0 means detach all
};
#pragma pack(pop)

// Standard USB/IP wire protocol (big-endian network order)
constexpr uint16_t USBIP_VERSION = 0x0111;
constexpr uint16_t OP_REQ_IMPORT = 0x8003;
constexpr uint16_t OP_REP_IMPORT = 0x0003;
constexpr uint32_t CMD_SUBMIT    = 0x00000001;
constexpr uint32_t CMD_UNLINK    = 0x00000002;
constexpr uint32_t RET_SUBMIT    = 0x00000003;
constexpr uint32_t RET_UNLINK    = 0x00000004;

#pragma pack(push, 1)
struct OpHeader {
    uint16_t version;
    uint16_t command;
    uint32_t status;
};

struct OpReqImport {
    OpHeader hdr;
    char busid[BUS_ID_SIZE];
};

struct UsbIpDeviceInfoWire {
    char path[256];
    char busid[BUS_ID_SIZE];
    uint32_t busnum;
    uint32_t devnum;
    uint32_t speed;
    uint16_t idVendor;
    uint16_t idProduct;
    uint16_t bcdDevice;
    uint8_t  bDeviceClass;
    uint8_t  bDeviceSubClass;
    uint8_t  bDeviceProtocol;
    uint8_t  bConfigurationValue;
    uint8_t  bNumConfigurations;
    uint8_t  bNumInterfaces;
};

struct OpRepImport {
    OpHeader hdr;
    UsbIpDeviceInfoWire dev;
};

struct UsbIpHeaderBasic {
    uint32_t command;
    uint32_t seqnum;
    uint32_t devid;
    uint32_t direction; // 0=OUT, 1=IN
    uint32_t ep;
};

struct UsbIpCmdSubmit {
    uint32_t transfer_flags;
    int32_t  transfer_buffer_length;
    int32_t  start_frame;
    int32_t  number_of_packets;
    int32_t  interval;
    uint8_t  setup[8];
};

struct UsbIpRetSubmit {
    int32_t status;
    int32_t actual_length;
    int32_t start_frame;
    int32_t number_of_packets;
    int32_t error_count;
    uint8_t pad[8];
};

struct UsbIpCmdUnlink {
    uint32_t seqnum;
    uint8_t  pad[24];
};

struct UsbIpRetUnlink {
    int32_t status;
    uint8_t pad[24];
};

struct UsbIpHeader {
    UsbIpHeaderBasic base;
    union {
        UsbIpCmdSubmit cmd_submit;
        UsbIpRetSubmit ret_submit;
        UsbIpCmdUnlink cmd_unlink;
        UsbIpRetUnlink ret_unlink;
        uint8_t raw[28];
    } u;
};
#pragma pack(pop)

// VBoxUSBMon & VBoxUSB IOCTL definitions (usbipd-win / VirtualBox signed driver)
constexpr uint32_t VBOX_USBFILTER_MAGIC = 0x19670408;

constexpr DWORD IOCTL_VBOXMON_ADD_FILTER =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x611 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXMON_REMOVE_FILTER =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x612 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXMON_RUN_FILTERS =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x615 << 2) | METHOD_BUFFERED;

constexpr DWORD IOCTL_VBOXUSB_GET_DEVICE =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x603 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_SEND_URB =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x607 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_RESET =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x608 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_SELECT_INTERFACE =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x609 << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_SET_CONFIG =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x60a << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_CLAIM_DEVICE =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x60b << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_RELEASE_DEVICE =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x60c << 2) | METHOD_BUFFERED;
constexpr DWORD IOCTL_VBOXUSB_CLEAR_ENDPOINT =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x60e << 2) | METHOD_BUFFERED;
// Aborts all pending URBs of one pipe. VBoxUSB has no cancel routine, so CancelIoEx() is not enough.
constexpr DWORD IOCTL_VBOXUSB_ABORT_ENDPOINT =
    (FILE_DEVICE_UNKNOWN << 16) | (FILE_WRITE_ACCESS << 14) | (0x610 << 2) | METHOD_BUFFERED;

#pragma pack(push, 4)
struct VBoxUsbFilterField {
    uint16_t enmMatch; // 1=IGNORE, 3=NUM_EXACT
    uint16_t u16Value;
};

struct VBoxUsbFilter {
    uint32_t u32Magic;
    uint32_t enmType; // 4=CAPTURE
    VBoxUsbFilterField aFields[11];
    uint32_t offCurEnd;
    uint8_t  achStrTab[256];
};

struct VBoxUsbFltAddOut {
    uint64_t uId;
    int32_t  rc;
};

struct VBoxUsbSupIsoPkt {
    uint16_t cb;
    uint16_t off;
    uint32_t stat;
};

struct VBoxUsbSupUrb {
    uint32_t type;       // 0=CTRL, 1=ISOC, 2=BULK, 3=INTR, 4=MSG
    uint32_t ep;
    uint32_t dir;        // 0=SETUP, 1=IN, 2=OUT
    uint32_t flags;      // 1=SHORT_OK
    uint32_t error;      // 0=OK
    uint64_t len;
    uintptr_t buf;
    uint32_t numIsoPkts;
    VBoxUsbSupIsoPkt aIsoPkts[8];
};
#pragma pack(pop)

#pragma pack(push, 1)
struct VBoxUsbSupClaimDev {
    uint8_t bInterfaceNumber;
    uint8_t fClaimed;
};

struct VBoxUsbSupSetConfig {
    uint8_t bConfigurationValue;
};

struct VBoxUsbSupSelectInterface {
    uint8_t bInterfaceNumber;
    uint8_t bAlternateSetting;
};

struct VBoxUsbSupClearEndpoint {
    uint8_t bEndpoint;
};
#pragma pack(pop)

} // namespace UsbIpProto
