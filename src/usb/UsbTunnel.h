#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "UsbEnumerator.h"
#include "UsbIpProtocol.h"
#include "UsbEarlyAck.h"
#include "UsbTrace.h"

enum class UsbTunnelError {
    Ok = 0,
    DriverMissingViewer,
    DriverMissingHost,
    DeviceNotFound,
    OpenFailed,
    IoError,
    Busy        // an attach for this device is already in progress
};

namespace UsbTunnelUtil {
// Stable 32-bit tag derived from a (case-insensitive) device instance id.
// Every tunnelled USB/IP packet carries this tag so that several devices can
// be attached at the same time without their traffic being mixed up.
uint32_t TagFor(const std::wstring& instanceId);
}

// Viewer-side virtual USB host controller bridge:
// Installs/opens usbip2_ude.sys, runs a local loopback TCP USB/IP server,
// and tunnels raw USB/IP packets between usbip2_ude.sys and RemoteDesk Host.
class UsbViewerBridge {
public:
    using SendUrbFn = std::function<void(const std::vector<uint8_t>& packet)>;
    using PortClosedFn = std::function<void(const std::wstring& instanceId)>;

    UsbViewerBridge() = default;
    ~UsbViewerBridge();

    UsbViewerBridge(const UsbViewerBridge&) = delete;
    UsbViewerBridge& operator=(const UsbViewerBridge&) = delete;

    static bool IsUdeDriverAvailable();
    static void SetLogCallback(std::function<void(const std::string&)> cb);
    // Called (on a helper thread) when the virtual USB port drops by itself
    // (driver closed the loopback connection, device unplugged on this PC...).
    static void SetPortClosedCallback(PortClosedFn cb);

    UsbTunnelError AttachDevice(const UsbDeviceInfo& dev, SendUrbFn sendUrb);
    bool DetachDevice(const std::wstring& instanceId);
    void DetachAll();
    // True only once the virtual port is fully plugged in (not while connecting).
    bool IsAttached(const std::wstring& instanceId) const;
    bool HasAttached() const;
    void PushUrbResponse(uint32_t tag, const std::vector<uint8_t>& packet);

private:
    struct AttachedPort {
        int32_t port = 0;
        std::wstring instanceId;
        uint32_t tag = 0;
        HANDLE hUde = INVALID_HANDLE_VALUE;
        std::atomic<SOCKET> listenSock{ INVALID_SOCKET };
        std::atomic<SOCKET> clientSock{ INVALID_SOCKET };
        std::mutex sendMutex;
        int rxTrace = 0;            // guarded by sendMutex
        int txTrace = 0;            // bridge thread only
        UsbTrace trace;             // guarded by sendMutex
        bool earlyAck = false;      // Spreadtrum/Unisoc only
        UsbEarlyAck ack;            // guarded by sendMutex
        std::atomic<bool> running{ false };
        std::atomic<bool> ready{ false };
        std::thread bridgeThread;
    };

    static std::wstring FindUdeDevicePath();
    void TcpBridgeLoop(std::shared_ptr<AttachedPort> portObj, SendUrbFn sendUrb);

    mutable std::mutex m_mutex;
    std::unordered_map<std::wstring, std::shared_ptr<AttachedPort>> m_ports;
};

// Host-side physical USB capture bridge:
// Installs/opens VBoxUSBMon + VBoxUSB, captures the target physical USB device,
// and executes USB/IP OP_REQ_IMPORT + CMD_SUBMIT / CMD_UNLINK packets.
class UsbHostBridge {
public:
    using SendUrbFn = std::function<void(const std::vector<uint8_t>& packet)>;
    using DeviceLostFn = std::function<void(const std::wstring& instanceId)>;

    UsbHostBridge() = default;
    ~UsbHostBridge();

    UsbHostBridge(const UsbHostBridge&) = delete;
    UsbHostBridge& operator=(const UsbHostBridge&) = delete;

    static bool IsFilterDriverAvailable();

    void SetDeviceLostCallback(DeviceLostFn cb) { m_onDeviceLost = std::move(cb); }
    // runNow=false: only capture devices plugged in from now on (do not re-enumerate one that is already present)
    void ArmFilter(uint16_t vid, uint16_t pid, bool runNow = true);
    UsbTunnelError AttachDevice(const UsbDeviceInfo& dev, SendUrbFn sendUrb);
    bool DetachDevice(const std::wstring& instanceId, bool keepFilter = false);
    void DetachAll();
    void PruneDisconnectedDevices();
    std::vector<UsbDeviceInfo> GetExportedDevices() const;
    void PushUrbRequest(uint32_t tag, const std::vector<uint8_t>& packet);

private:
    // One submitted USB/IP URB.
    struct UrbCtx {
        UsbIpProto::UsbIpHeader hdr{};
        std::vector<uint8_t> out;
        std::atomic<bool> unlinked{ false };
        std::atomic<bool> running{ false };   // the worker has picked it up
        std::atomic<OVERLAPPED*> curOv{ nullptr };
        unsigned long long queuedAt = 0;
    };

    // URBs of one endpoint/direction are executed strictly in order by one worker.
    struct EpQueue {
        std::mutex m;
        std::condition_variable cv;
        std::deque<std::shared_ptr<UrbCtx>> q;
        bool stop = false;
        std::thread th;
    };

    struct ExportedDevice {
        UsbDeviceInfo info;
        std::wstring devicePath;
        HANDLE hMon = INVALID_HANDLE_VALUE;
        uint64_t filterId = 0;
        HANDLE hDev = INVALID_HANDLE_VALUE;
        uint32_t tag = 0;
        SendUrbFn sendUrb;
        std::vector<uint8_t> rxBuffer;
        std::mutex ioMutex;
        std::mutex sendMutex;
        std::atomic<bool> closing{ false };

        // Real descriptor data (read from the device at attach time)
        UsbIpProto::UsbIpDeviceInfoWire wireInfo{};
        std::array<uint8_t, 32> epType{};   // transfer type + 1 (0 = unknown), index = (ep & 0x0F) | (IN ? 0x10 : 0)
        std::vector<uint8_t> cachedDevDesc;
        std::vector<uint8_t> cachedCfgDesc;
        std::vector<uint8_t> cachedStatus;
        std::unordered_map<uint16_t, std::vector<uint8_t>> cachedStrings;
        std::atomic<int> consecutiveGone{ 0 };
        std::atomic<bool> diagLogged{ false };
        std::atomic<int> traceCount{ 0 };   // limits the per-URB trace log
        int rxTrace = 0;
        std::atomic<int> submitTrace{ 0 };

        std::mutex qMutex;                  // guards queues + inflight
        std::map<uint32_t, std::shared_ptr<EpQueue>> queues;
        std::map<uint32_t, std::shared_ptr<UrbCtx>> inflight;   // key: seqnum (host order)
    };

    struct FilterEntry {
        HANDLE hMon = INVALID_HANDLE_VALUE;
        uint64_t filterId = 0;
    };

    static bool RestartDeviceByInstance(const std::wstring& instanceId);
    void SyncArmedFiltersLocked();
    HANDLE OpenVBoxUsbDevice(uint16_t vid, uint16_t pid, const std::wstring& wantInst, std::wstring& outPath);
    void PrepareDescriptors(ExportedDevice* devObj);
    void ProcessStream(ExportedDevice* devObj);
    void HandleOpReqImport(ExportedDevice* devObj, const UsbIpProto::OpReqImport& req);
    void HandleCmdSubmit(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr, const uint8_t* outData, size_t outLen);
    void AbortRunningUrb(ExportedDevice* devObj, uint32_t seq);
    void HandleCmdUnlink(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr);
    void EpWorker(ExportedDevice* devObj, EpQueue* q);
    void ExecuteUrb(ExportedDevice* devObj, const std::shared_ptr<UrbCtx>& ctx);
    void SendRetSubmit(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr, int32_t status,
                       int32_t actualLen, const std::vector<uint8_t>& inPayload);
    std::shared_ptr<ExportedDevice> FindByTag(uint32_t tag) const;

    mutable std::mutex m_mutex;
    std::unordered_map<std::wstring, std::shared_ptr<ExportedDevice>> m_devices;
    std::unordered_map<uint32_t, FilterEntry> m_persistentFilters;
    DeviceLostFn m_onDeviceLost;
};
