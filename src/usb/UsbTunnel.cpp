#include "UsbTunnel.h"
#include "../core/SessionLog.h"
#include "UsbDriverInstaller.h"
#include <setupapi.h>
#include <cfgmgr32.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

std::mutex g_usbLogCbMutex;
std::function<void(const std::string&)> g_usbLogCb;
std::mutex g_portClosedCbMutex;
UsbViewerBridge::PortClosedFn g_portClosedCb;

// Viewer only lines: written here, never sent to the other PC
void TraceLine(const std::string& text) {
    SessionLog::Write(text);
}

void UsbLog(const char* fmt, ...) {
    char msg[512]{};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg) - 1, fmt, ap);
    va_end(ap);

    SYSTEMTIME st{};
    GetLocalTime(&st);
    char stamp[32]{};
    snprintf(stamp, sizeof(stamp), "[%02d:%02d:%02d.%03d] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

    SessionLog::WriteStamped(std::string(stamp) + msg);

    std::function<void(const std::string&)> cb;
    {
        std::lock_guard<std::mutex> lk(g_usbLogCbMutex);
        cb = g_usbLogCb;
    }
    if (cb) cb(std::string(stamp) + msg);
}

// VBoxUSB device interface GUID: {00873FDF-CAFE-80EE-AA5E-00C04FB1720B}
static const GUID GUID_VBOXUSB = {
    0x00873fdf, 0xCAFE, 0x80EE, { 0xaa, 0x5e, 0x00, 0xc0, 0x4f, 0xb1, 0x72, 0x0b }
};

// Linux errno values used in USB/IP status fields
constexpr int32_t kEPIPE      = -32;
constexpr int32_t kENOSYS     = -38;
constexpr int32_t kEOVERFLOW  = -75;
constexpr int32_t kECONNRESET = -104;

constexpr size_t   kBulkChunk   = 65536;             // max bytes per single VBoxUSB bulk request
constexpr int32_t  kMaxTransfer = 16 * 1024 * 1024;  // sanity limit for one USB/IP transfer
constexpr DWORD    kPlugTimeout = 30000;             // virtual port plug-in timeout (ms)

std::wstring FindFirstInterfacePath(const GUID& guid) {
    HDEVINFO devs = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return L"";

    std::wstring result;
    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);

    if (SetupDiEnumDeviceInterfaces(devs, nullptr, &guid, 0, &ifData)) {
        DWORD reqSize = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &ifData, nullptr, 0, &reqSize, nullptr);
        if (reqSize > 0) {
            std::vector<uint8_t> buf(reqSize, 0);
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if (SetupDiGetDeviceInterfaceDetailW(devs, &ifData, detail, reqSize, nullptr, nullptr)) {
                result = detail->DevicePath;
            }
        }
    }

    SetupDiDestroyDeviceInfoList(devs);
    return result;
}

bool SendAllTcp(SOCKET s, const uint8_t* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = send(s, reinterpret_cast<const char*>(data + sent), static_cast<int>(len - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}

// Overlapped DeviceIoControl. When `reg` is given the OVERLAPPED is published
// there while the request is pending, so that another thread can CancelIoEx it
// (used for CMD_UNLINK). GetLastError() is preserved for the caller.
bool OverlappedIoctl(HANDLE h, DWORD code, void* inBuf, DWORD inSz, void* outBuf, DWORD outSz,
                     std::atomic<OVERLAPPED*>* reg = nullptr) {
    if (h == INVALID_HANDLE_VALUE) { SetLastError(ERROR_INVALID_HANDLE); return false; }
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;
    if (reg) reg->store(&ov);
    DWORD bytesRet = 0;
    DWORD err = 0;
    BOOL ok = DeviceIoControl(h, code, inBuf, inSz, outBuf, outSz, &bytesRet, &ov);
    if (!ok) {
        err = GetLastError();
        if (err == ERROR_IO_PENDING) {
            ok = GetOverlappedResult(h, &ov, &bytesRet, TRUE);
            err = ok ? 0 : GetLastError();
        }
    }
    if (reg) reg->store(nullptr);
    CloseHandle(ov.hEvent);
    SetLastError(err);
    return ok != FALSE;
}

// One USB control transfer through VBoxUSB (MSG urb: buffer = 8 setup bytes + data stage).
// For IN transfers `data` receives the bytes actually returned.
bool ControlTransfer(HANDLE hDev, const uint8_t setup[8], bool in, std::vector<uint8_t>& data, size_t len,
                     std::atomic<OVERLAPPED*>* reg, uint32_t& urbErr, DWORD& winErr) {
    std::vector<uint8_t> buf(8 + len, 0);
    memcpy(buf.data(), setup, 8);
    if (!in && !data.empty()) {
        memcpy(buf.data() + 8, data.data(), (std::min)(data.size(), len));
    }
    UsbIpProto::VBoxUsbSupUrb urb{};
    urb.type = 4; // MSG
    urb.ep = 0;
    urb.dir = in ? 1 : 2;
    urb.flags = in ? 1 : 0; // SHORT_OK for IN
    urb.len = buf.size();
    urb.buf = reinterpret_cast<uintptr_t>(buf.data());

    BOOL ioOk = OverlappedIoctl(hDev, UsbIpProto::IOCTL_VBOXUSB_SEND_URB, &urb, sizeof(urb), &urb, sizeof(urb), reg);
    winErr = GetLastError();
    urbErr = urb.error;
    if (!ioOk || urb.error != 0) return false;
    size_t got = (urb.len > 8) ? static_cast<size_t>(urb.len - 8) : 0;
    if (got > len) got = len;
    if (in) data.assign(buf.begin() + 8, buf.begin() + 8 + got);
    else    data.resize(got);
    return true;
}

bool IsDeviceGoneError(DWORD werr) {
    return werr == ERROR_DEVICE_NOT_CONNECTED ||
           werr == ERROR_GEN_FAILURE || werr == ERROR_INVALID_HANDLE ||
           werr == ERROR_NO_SUCH_DEVICE || werr == ERROR_DEV_NOT_EXIST;
}

} // namespace

uint32_t UsbTunnelUtil::TagFor(const std::wstring& instanceId) {
    uint32_t h = 2166136261u; // FNV-1a
    for (wchar_t ch : instanceId) {
        wchar_t c = static_cast<wchar_t>(towlower(ch));
        h ^= static_cast<uint32_t>(c & 0xFF);
        h *= 16777619u;
        h ^= static_cast<uint32_t>((c >> 8) & 0xFF);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

// ---------------- UsbViewerBridge ----------------

UsbViewerBridge::~UsbViewerBridge() {
    DetachAll();
}

std::wstring UsbViewerBridge::FindUdeDevicePath() {
    return FindFirstInterfacePath(UsbIpProto::GUID_DEVINTERFACE_USBIP_VHCI);
}

void UsbViewerBridge::SetLogCallback(std::function<void(const std::string&)> cb) {
    std::lock_guard<std::mutex> lk(g_usbLogCbMutex);
    g_usbLogCb = std::move(cb);
}

void UsbViewerBridge::SetPortClosedCallback(PortClosedFn cb) {
    std::lock_guard<std::mutex> lk(g_portClosedCbMutex);
    g_portClosedCb = std::move(cb);
}

bool UsbViewerBridge::IsUdeDriverAvailable() {
    return !FindUdeDevicePath().empty();
}

UsbTunnelError UsbViewerBridge::AttachDevice(const UsbDeviceInfo& dev, SendUrbFn sendUrb) {
    UsbLog("Viewer AttachDevice start vid=%04x pid=%04x build " __DATE__ " " __TIME__, dev.vid, dev.pid);
    if (!UsbDriverInstaller::EnsureViewerUdeInstalled()) {
        UsbLog("Viewer EnsureViewerUdeInstalled FAILED err=%lu", GetLastError());
        return UsbTunnelError::DriverMissingViewer;
    }

    std::wstring path = FindUdeDevicePath();
    if (path.empty()) {
        UsbLog("Viewer FindUdeDevicePath EMPTY");
        return UsbTunnelError::DriverMissingViewer;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_ports) {
            if (_wcsicmp(kv.first.c_str(), dev.instanceId.c_str()) == 0) {
                return kv.second->ready.load() ? UsbTunnelError::Ok : UsbTunnelError::Busy;
            }
        }
    }

    // Create local loopback TCP server for usbip2_ude.sys WSK client
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) return UsbTunnelError::IoError;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(ls, 2) != 0) {
        closesocket(ls);
        return UsbTunnelError::IoError;
    }

    sockaddr_in bound{};
    int boundLen = sizeof(bound);
    getsockname(ls, reinterpret_cast<sockaddr*>(&bound), &boundLen);
    uint16_t localPort = ntohs(bound.sin_port);

    // Overlapped handle: the plug-in IOCTL gets a timeout instead of hanging forever
    HANDLE hUde = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (hUde == INVALID_HANDLE_VALUE) {
        UsbLog("Viewer CreateFileW(VHCI) FAILED err=%lu", GetLastError());
        closesocket(ls);
        return UsbTunnelError::OpenFailed;
    }
    UsbLog("Viewer CreateFileW(VHCI) OK localPort=%u", (unsigned)localPort);

    auto portObj = std::make_shared<AttachedPort>();
    portObj->instanceId = dev.instanceId;
    portObj->tag = UsbTunnelUtil::TagFor(dev.instanceId);
    portObj->hUde = hUde;
    // Serial boot / diagnostic ports whose tools use short write timeouts
    portObj->earlyAck = dev.vid == 0x1782 ||                                      // Spreadtrum / Unisoc
                        (dev.vid == 0x0E8D && (dev.pid == 0x0003 || dev.pid == 0x2000)) ||   // MediaTek BROM / preloader
                        (dev.vid == 0x05C6 && dev.pid == 0x9008);                 // Qualcomm EDL
    portObj->listenSock.store(ls);
    portObj->running.store(true);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_ports) {
            if (_wcsicmp(kv.first.c_str(), dev.instanceId.c_str()) == 0) {
                closesocket(ls);
                CloseHandle(hUde);
                return UsbTunnelError::Busy;
            }
        }
        m_ports[dev.instanceId] = portObj;
    }
    portObj->bridgeThread = std::thread(&UsbViewerBridge::TcpBridgeLoop, this, portObj, std::move(sendUrb));

    // Trigger usbip2_ude.sys to connect to 127.0.0.1:<localPort>
    struct PlugCtx {
        UsbIpProto::VhciPluginHardware plugin{};
        OVERLAPPED ov{};
    };
    auto* pc = new PlugCtx();   // leaked on timeout: the driver may still write into it
    pc->plugin.size = sizeof(pc->plugin);
    snprintf(pc->plugin.loc.host, sizeof(pc->plugin.loc.host), "127.0.0.1");
    snprintf(pc->plugin.loc.service, sizeof(pc->plugin.loc.service), "%u", static_cast<unsigned>(localPort));
    snprintf(pc->plugin.loc.busid, sizeof(pc->plugin.loc.busid), "1-1");
    pc->plugin.wsk_events = 0;
    pc->ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    DWORD bytesRet = 0;
    BOOL ok = DeviceIoControl(hUde, UsbIpProto::IOCTL_VHCI_PLUGIN_HARDWARE_ONCE,
                              &pc->plugin, sizeof(pc->plugin), &pc->plugin, sizeof(pc->plugin),
                              &bytesRet, &pc->ov);
    DWORD plugErr = ok ? 0 : GetLastError();
    bool timedOut = false;
    if (!ok && plugErr == ERROR_IO_PENDING) {
        DWORD w = WaitForSingleObject(pc->ov.hEvent, kPlugTimeout);
        if (w == WAIT_OBJECT_0) {
            ok = GetOverlappedResult(hUde, &pc->ov, &bytesRet, FALSE);
            plugErr = ok ? 0 : GetLastError();
        } else {
            CancelIoEx(hUde, &pc->ov);
            timedOut = true;
            plugErr = WAIT_TIMEOUT;
        }
    }
    int32_t gotPort = pc->plugin.loc.port;
    UsbLog("Viewer PLUGIN_HARDWARE_ONCE ok=%d port=%d err=%lu%s", ok ? 1 : 0, gotPort, plugErr,
           timedOut ? " (TIMEOUT)" : "");
    if (!timedOut) {
        CloseHandle(pc->ov.hEvent);
        delete pc;
    }

    if (!ok || gotPort <= 0) {
        DetachDevice(dev.instanceId);
        return timedOut ? UsbTunnelError::OpenFailed : UsbTunnelError::IoError;
    }

    portObj->port = gotPort;
    portObj->ready.store(true);
    return UsbTunnelError::Ok;
}

bool UsbViewerBridge::DetachDevice(const std::wstring& instanceId) {
    std::shared_ptr<AttachedPort> portObj;
    bool othersRemain = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_ports.begin(); it != m_ports.end(); ++it) {
            if (_wcsicmp(it->first.c_str(), instanceId.c_str()) == 0) {
                portObj = it->second;
                m_ports.erase(it);
                break;
            }
        }
        if (!portObj) return false;
        othersRemain = !m_ports.empty();
    }

    portObj->ready.store(false);
    portObj->running.store(false);
    SOCKET cs = portObj->clientSock.exchange(INVALID_SOCKET);
    if (cs != INVALID_SOCKET) {
        shutdown(cs, SD_BOTH);
        closesocket(cs);
    }
    SOCKET ls = portObj->listenSock.exchange(INVALID_SOCKET);
    if (ls != INVALID_SOCKET) closesocket(ls);

    if (portObj->hUde != INVALID_HANDLE_VALUE) {
        // Never use PORT_ALL (-1) while other devices are still attached
        if (portObj->port > 0 || !othersRemain) {
            UsbIpProto::VhciPlugoutHardware unplug{};
            unplug.size = sizeof(unplug);
            unplug.port = (portObj->port > 0) ? portObj->port : -1;
            DWORD bytesRet = 0;
            BOOL uok = OverlappedIoctl(portObj->hUde, UsbIpProto::IOCTL_VHCI_PLUGOUT_HARDWARE,
                                       &unplug, sizeof(unplug), nullptr, 0) ? TRUE : FALSE;
            (void)bytesRet;
            UsbLog("Viewer PLUGOUT_HARDWARE ok=%d port=%d err=%lu", uok ? 1 : 0, unplug.port, GetLastError());
        }
    }
    if (portObj->bridgeThread.joinable()) {
        portObj->bridgeThread.join();
    }
    if (portObj->hUde != INVALID_HANDLE_VALUE) {
        CloseHandle(portObj->hUde);
        portObj->hUde = INVALID_HANDLE_VALUE;
    }
    return true;
}

void UsbViewerBridge::DetachAll() {
    std::vector<std::wstring> ids;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_ports) ids.push_back(kv.first);
    }
    for (const auto& id : ids) {
        DetachDevice(id);
    }
    if (ids.empty()) return;
    std::wstring path = FindUdeDevicePath();
    if (!path.empty()) {
        HANDLE hUde = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr);
        if (hUde != INVALID_HANDLE_VALUE) {
            UsbIpProto::VhciPlugoutHardware unplug{};
            unplug.size = sizeof(unplug);
            unplug.port = -1; // PORT_ALL
            BOOL ok = OverlappedIoctl(hUde, UsbIpProto::IOCTL_VHCI_PLUGOUT_HARDWARE,
                                      &unplug, sizeof(unplug), nullptr, 0) ? TRUE : FALSE;
            UsbLog("Viewer DetachAll PORT_ALL ok=%d err=%lu", ok ? 1 : 0, GetLastError());
            CloseHandle(hUde);
        }
    }
}

bool UsbViewerBridge::IsAttached(const std::wstring& instanceId) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& kv : m_ports) {
        if (_wcsicmp(kv.first.c_str(), instanceId.c_str()) == 0) return kv.second->ready.load();
    }
    return false;
}

bool UsbViewerBridge::HasAttached() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_ports.empty();
}

void UsbViewerBridge::PushUrbResponse(uint32_t tag, const std::vector<uint8_t>& packet) {
    if (packet.empty()) return;
    std::shared_ptr<AttachedPort> target;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& kv : m_ports) {
            if (kv.second->tag == tag) { target = kv.second; break; }
        }
    }
    if (!target) return; // device already detached: drop stale traffic

    // The (possibly blocking) socket send happens without holding m_mutex
    std::lock_guard<std::mutex> sl(target->sendMutex);
    SOCKET cs = target->clientSock.load();
    if (cs == INVALID_SOCKET) return;
    target->trace.Feed(false, packet.data(), packet.size(), GetTickCount64(), [](const std::string& t) { TraceLine(t); });
    if (!target->earlyAck) {
        const bool sent = SendAllTcp(cs, packet.data(), packet.size());
        if ((packet.size() >= 1024 && target->rxTrace < 200) || !sent) {
            ++target->rxTrace;
            UsbLog("Viewer RX chunk=%zu toDriver=%d", packet.size(), sent ? 1 : 0);
        }
        return;
    }
    std::vector<uint8_t> toDriver;
    if (target->ack.FromHost(packet.data(), packet.size(), toDriver) > 0) {
        UsbLog("Viewer early-acked bulk OUT failed on host");
    }
    if (!toDriver.empty()) SendAllTcp(cs, toDriver.data(), toDriver.size());
}

void UsbViewerBridge::TcpBridgeLoop(std::shared_ptr<AttachedPort> portObj, SendUrbFn sendUrb) {
    UsbLog("Viewer TcpBridgeLoop waiting accept...");
    SOCKET cs = INVALID_SOCKET;
    SOCKET ls = portObj->listenSock.load();
    if (ls != INVALID_SOCKET) cs = accept(ls, nullptr, nullptr);
    if (cs == INVALID_SOCKET) {
        UsbLog("Viewer TcpBridgeLoop accept failed wsa=%d", WSAGetLastError());
    } else {
        UsbLog("Viewer TcpBridgeLoop UDE connected!");
        BOOL nodelay = TRUE;
        setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
        portObj->clientSock.store(cs);
        if (!portObj->running.load()) {
            SOCKET old = portObj->clientSock.exchange(INVALID_SOCKET);
            if (old != INVALID_SOCKET) closesocket(old);
            return;
        }

        std::vector<uint8_t> buf(16384);
        while (portObj->running.load()) {
            int n = recv(cs, reinterpret_cast<char*>(buf.data()), static_cast<int>(buf.size()), 0);
            if (n <= 0) {
                UsbLog("Viewer TcpBridgeLoop recv ended n=%d wsa=%d", n, WSAGetLastError());
                break;
            }
            if (n >= 512 && portObj->txTrace < 200) {
                ++portObj->txTrace;
                UsbLog("Viewer TX chunk=%d from driver", n);
            }
            {
                std::lock_guard<std::mutex> sl(portObj->sendMutex);
                portObj->trace.Feed(true, buf.data(), static_cast<size_t>(n), GetTickCount64(), [portObj](const std::string& t) {
                    const bool early = portObj->earlyAck && t.find(" OUT req=") != std::string::npos && t.find(" ep0 ") == std::string::npos;
                    TraceLine(early ? t + " [confirmed locally]" : t);
                });
            }
            std::vector<uint8_t> toHost;
            if (portObj->earlyAck) {
                {
                    std::lock_guard<std::mutex> sl(portObj->sendMutex);
                    std::vector<uint8_t> toDriver;
                    portObj->ack.FromDriver(buf.data(), static_cast<size_t>(n), toHost, toDriver);
                    if (!toDriver.empty()) SendAllTcp(cs, toDriver.data(), toDriver.size());
                }
                // Outside the lock: sending to the host must not block incoming replies
                for (size_t off = 0; sendUrb && off < toHost.size(); off += buf.size()) {
                    size_t take = (std::min)(toHost.size() - off, buf.size());
                    sendUrb(std::vector<uint8_t>(toHost.begin() + off, toHost.begin() + off + take));
                }
            } else if (sendUrb) {
                sendUrb(std::vector<uint8_t>(buf.begin(), buf.begin() + n));
            }
        }
    }

    // The port went away by itself (not through DetachDevice): tell the app so the
    // UI and the host side are cleaned up instead of showing a stale "connected" state.
    if (portObj->running.load()) {
        UsbViewerBridge::PortClosedFn cb;
        {
            std::lock_guard<std::mutex> lk(g_portClosedCbMutex);
            cb = g_portClosedCb;
        }
        if (cb) {
            std::wstring id = portObj->instanceId;
            std::thread([cb, id]() { cb(id); }).detach();
        }
    }
}

// ---------------- UsbHostBridge ----------------

UsbHostBridge::~UsbHostBridge() {
    DetachAll();
}

bool UsbHostBridge::IsFilterDriverAvailable() {
    return UsbDriverInstaller::IsHostVBoxReady();
}

bool UsbHostBridge::RestartDeviceByInstance(const std::wstring& instanceId) {
    HDEVINFO devs = SetupDiCreateDeviceInfoList(nullptr, nullptr);
    if (devs == INVALID_HANDLE_VALUE) return false;
    SP_DEVINFO_DATA devData{};
    devData.cbSize = sizeof(devData);
    bool ok = false;
    if (SetupDiOpenDeviceInfoW(devs, instanceId.c_str(), nullptr, 0, &devData)) {
        SP_PROPCHANGE_PARAMS pcp{};
        pcp.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        pcp.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        pcp.StateChange = DICS_PROPCHANGE;
        pcp.Scope = DICS_FLAG_CONFIGSPECIFIC;
        pcp.HwProfile = 0;
        if (SetupDiSetClassInstallParamsW(devs, &devData, &pcp.ClassInstallHeader, sizeof(pcp))) {
            ok = SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devs, &devData) != FALSE;
        }
    }
    SetupDiDestroyDeviceInfoList(devs);
    return ok;
}

HANDLE UsbHostBridge::OpenVBoxUsbDevice(uint16_t vid, uint16_t pid, const std::wstring& wantInst, std::wstring& outPath) {
    outPath.clear();
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_VBOXUSB, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    HANDLE result = INVALID_HANDLE_VALUE;
    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);

    wchar_t vidPat[16]{}, pidPat[16]{};
    swprintf(vidPat, 16, L"vid_%04x", vid);
    swprintf(pidPat, 16, L"pid_%04x", pid);

    std::wstring wantLower = wantInst;
    for (wchar_t& ch : wantLower) ch = towlower(ch);
    bool wantExactVBox = (wantLower.find(L"vid_80ee") != std::wstring::npos && wantLower.find(L"pid_cafe") != std::wstring::npos);

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(devs, nullptr, &GUID_VBOXUSB, i, &ifData); ++i) {
        DWORD reqSize = 0;
        SetupDiGetDeviceInterfaceDetailW(devs, &ifData, nullptr, 0, &reqSize, nullptr);
        if (reqSize == 0) continue;
        std::vector<uint8_t> buf(reqSize, 0);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devInfo{};
        devInfo.cbSize = sizeof(devInfo);
        if (SetupDiGetDeviceInterfaceDetailW(devs, &ifData, detail, reqSize, nullptr, &devInfo)) {
            if (wantExactVBox) {
                wchar_t instBuf[512]{};
                if (!SetupDiGetDeviceInstanceIdW(devs, &devInfo, instBuf, _countof(instBuf), nullptr) ||
                    _wcsicmp(instBuf, wantInst.c_str()) != 0) {
                    continue;
                }
            }
            // several captured phones all look like 80EE:CAFE: take the right one
            uint16_t realVid = 0, realPid = 0;
            if (UsbEnumerator::RealId(devInfo.DevInst, realVid, realPid) && (realVid != vid || realPid != pid)) continue;
            std::wstring lower = detail->DevicePath;
            for (wchar_t& ch : lower) ch = towlower(ch);
            bool alreadyUsed = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                for (const auto& kv : m_devices) {
                    if (_wcsicmp(kv.second->devicePath.c_str(), detail->DevicePath) == 0) {
                        alreadyUsed = true;
                        break;
                    }
                }
            }
            if (alreadyUsed) continue;
            bool matchOrig = (lower.find(vidPat) != std::wstring::npos && lower.find(pidPat) != std::wstring::npos);
            bool matchVBox = (lower.find(L"vid_80ee") != std::wstring::npos && lower.find(L"pid_cafe") != std::wstring::npos);
            if (matchOrig || matchVBox) {
                result = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_OVERLAPPED, nullptr);
                if (result == INVALID_HANDLE_VALUE) {
                    UsbLog("Host CreateFileW(VBoxUSB) failed err=%lu", GetLastError());
                } else {
                    outPath = detail->DevicePath;
                    UsbLog("Host CreateFileW(VBoxUSB) OK (%s)", matchOrig ? "orig" : "80ee:cafe");
                    break;
                }
            }
        }
    }

    SetupDiDestroyDeviceInfoList(devs);
    return result;
}

void UsbHostBridge::SyncArmedFiltersLocked() {
    std::vector<uint32_t> keys;
    keys.reserve(m_persistentFilters.size());
    for (const auto& kv : m_persistentFilters) {
        keys.push_back(kv.first);
    }
    UsbEnumerator::SetArmedFilters(std::move(keys));
}

void UsbHostBridge::ArmFilter(uint16_t vid, uint16_t pid, bool runNow) {
    if (!UsbDriverInstaller::EnsureHostVBoxInstalled()) return;
    uint32_t vpKey = (static_cast<uint32_t>(vid) << 16) | static_cast<uint32_t>(pid);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_persistentFilters.count(vpKey)) return;
    }

    HANDLE hMon = CreateFileW(L"\\\\.\\VBoxUSBMon", GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (hMon == INVALID_HANDLE_VALUE) {
        UsbLog("Host ArmFilter(%04x:%04x) VBoxUSBMon failed err=%lu", vid, pid, GetLastError());
        return;
    }

    UsbIpProto::VBoxUsbFilter flt{};
    flt.u32Magic = UsbIpProto::VBOX_USBFILTER_MAGIC;
    flt.enmType = 4; // CAPTURE
    for (int i = 0; i < 11; ++i) flt.aFields[i].enmMatch = 1; // IGNORE
    flt.aFields[0].enmMatch = 3; // VENDOR_ID = NUM_EXACT
    flt.aFields[0].u16Value = vid;
    flt.aFields[1].enmMatch = 3; // PRODUCT_ID = NUM_EXACT
    flt.aFields[1].u16Value = pid;

    UsbIpProto::VBoxUsbFltAddOut addOut{};
    DWORD bytesRet = 0;
    if (!DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_ADD_FILTER, &flt, sizeof(flt),
                         &addOut, sizeof(addOut), &bytesRet, nullptr) || addOut.rc != 0) {
        UsbLog("Host ArmFilter(%04x:%04x) ADD_FILTER failed err=%lu rc=%d", vid, pid, GetLastError(), addOut.rc);
        CloseHandle(hMon);
        return;
    }

    if (runNow) {
        DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_RUN_FILTERS, nullptr, 0, nullptr, 0, &bytesRet, nullptr);
    }
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_persistentFilters.count(vpKey)) {
            uint64_t fId = addOut.uId;
            DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_REMOVE_FILTER, &fId, sizeof(fId), nullptr, 0, &bytesRet, nullptr);
            CloseHandle(hMon);
        } else {
            m_persistentFilters[vpKey] = FilterEntry{ hMon, addOut.uId };
            SyncArmedFiltersLocked();
            UsbLog("Host ArmFilter(%04x:%04x) armed id=%llu", vid, pid, (unsigned long long)addOut.uId);
        }
    }
}

std::vector<UsbDeviceInfo> UsbHostBridge::GetExportedDevices() const {
    std::vector<UsbDeviceInfo> out;
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& kv : m_devices) {
        UsbDeviceInfo d = kv.second->info;
        d.attached = true;
        out.push_back(std::move(d));
    }
    return out;
}

std::shared_ptr<UsbHostBridge::ExportedDevice> UsbHostBridge::FindByTag(uint32_t tag) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& kv : m_devices) {
        if (kv.second->tag == tag) return kv.second;
    }
    return nullptr;
}

// Reads the real device / configuration descriptors so the virtual device that
// usbip2_ude.sys creates on the viewer matches the physical one (speed, class,
// interface count, endpoint transfer types). Falls back to safe defaults.
void UsbHostBridge::PrepareDescriptors(ExportedDevice* devObj) {
    auto& w = devObj->wireInfo;
    w = {};
    w.idVendor = htons(devObj->info.vid);
    w.idProduct = htons(devObj->info.pid);
    w.bcdDevice = htons(0x0100);
    w.bConfigurationValue = 1;
    w.bNumConfigurations = 1;
    w.bNumInterfaces = 1;
    w.speed = htonl(3);
    w.busnum = htonl(1);
    w.devnum = htonl(2);

    uint32_t urbErr = 0;
    DWORD winErr = 0;

    uint8_t setupDev[8] = { 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 18, 0 };
    std::vector<uint8_t> d;
    if (ControlTransfer(devObj->hDev, setupDev, true, d, 18, nullptr, urbErr, winErr) && d.size() >= 18) {
        uint16_t bcdUsb = static_cast<uint16_t>(d[2] | (d[3] << 8));
        w.bDeviceClass = d[4];
        w.bDeviceSubClass = d[5];
        w.bDeviceProtocol = d[6];
        w.bcdDevice = htons(static_cast<uint16_t>(d[12] | (d[13] << 8)));
        w.bNumConfigurations = d[17] ? d[17] : 1;
        uint32_t speed = (bcdUsb >= 0x0300) ? 5 : (bcdUsb >= 0x0200 ? 3 : 2);
        w.speed = htonl(speed);
        devObj->cachedDevDesc = d;
        UsbLog("Host device descriptor OK bcdUSB=%04x class=%02x speed=%u", bcdUsb, d[4], speed);
    } else {
        UsbLog("Host GET_DESCRIPTOR(device) failed urbErr=%u winErr=%lu (using defaults)", urbErr, winErr);
    }

    uint8_t setupCfg9[8] = { 0x80, 0x06, 0x00, 0x02, 0x00, 0x00, 9, 0 };
    std::vector<uint8_t> c;
    if (ControlTransfer(devObj->hDev, setupCfg9, true, c, 9, nullptr, urbErr, winErr) && c.size() >= 9) {
        uint16_t total = static_cast<uint16_t>(c[2] | (c[3] << 8));
        w.bNumInterfaces = c[4] ? c[4] : 1;
        w.bConfigurationValue = c[5] ? c[5] : 1;
        if (total > 9 && total <= 4096) {
            uint8_t setupCfg[8] = { 0x80, 0x06, 0x00, 0x02, 0x00, 0x00,
                                    static_cast<uint8_t>(total & 0xFF), static_cast<uint8_t>(total >> 8) };
            std::vector<uint8_t> full;
            if (ControlTransfer(devObj->hDev, setupCfg, true, full, total, nullptr, urbErr, winErr)) {
                devObj->cachedCfgDesc = full;
                size_t off = 0;
                while (off + 2 <= full.size()) {
                    uint8_t len = full[off], type = full[off + 1];
                    if (len < 2 || off + len > full.size()) break;
                    if (type == 0x05 && len >= 7) { // ENDPOINT
                        uint8_t addr = full[off + 2];
                        uint8_t attr = full[off + 3] & 0x03;
                        size_t idx = (addr & 0x0F) | ((addr & 0x80) ? 0x10 : 0);
                        devObj->epType[idx] = static_cast<uint8_t>(attr + 1);
                    }
                    off += len;
                }
            }
        }
        UsbLog("Host config descriptor OK interfaces=%u cfgValue=%u", w.bNumInterfaces, w.bConfigurationValue);
    } else {
        UsbLog("Host GET_DESCRIPTOR(config) failed urbErr=%u winErr=%lu (using defaults)", urbErr, winErr);
    }

    uint8_t setupStatus[8] = { 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 2, 0 };
    std::vector<uint8_t> st;
    if (ControlTransfer(devObj->hDev, setupStatus, true, st, 2, nullptr, urbErr, winErr) && st.size() >= 2) {
        devObj->cachedStatus = std::move(st);
    }

    if (devObj->cachedDevDesc.size() >= 18) {
        std::vector<uint8_t> strIndices = { 0 };
        for (int idxPos : { 14, 15, 16 }) {
            uint8_t si = devObj->cachedDevDesc[idxPos];
            if (si != 0 && std::find(strIndices.begin(), strIndices.end(), si) == strIndices.end()) {
                strIndices.push_back(si);
            }
        }
        uint16_t langId = 0x0409;
        for (uint8_t si : strIndices) {
            uint16_t wIdx = (si == 0) ? 0x0000 : langId;
            uint8_t setupStr[8] = {
                0x80, 0x06, si, 0x03,
                static_cast<uint8_t>(wIdx & 0xFF), static_cast<uint8_t>(wIdx >> 8),
                255, 0
            };
            std::vector<uint8_t> sd;
            if (ControlTransfer(devObj->hDev, setupStr, true, sd, 255, nullptr, urbErr, winErr) && !sd.empty()) {
                if (si == 0 && sd.size() >= 4) {
                    langId = static_cast<uint16_t>(sd[2] | (sd[3] << 8));
                }
                devObj->cachedStrings[si] = std::move(sd);
            }
        }
    }
}

UsbTunnelError UsbHostBridge::AttachDevice(const UsbDeviceInfo& dev, SendUrbFn sendUrb) {
    UsbLog("Host AttachDevice start vid=%04x pid=%04x build " __DATE__ " " __TIME__, dev.vid, dev.pid);
    if (!UsbDriverInstaller::EnsureHostVBoxInstalled()) {
        UsbLog("Host EnsureHostVBoxInstalled FAILED");
        return UsbTunnelError::DriverMissingHost;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_devices) {
            if (_wcsicmp(kv.first.c_str(), dev.instanceId.c_str()) == 0) {
                return UsbTunnelError::Ok;
            }
        }
    }

    uint32_t vpKey = (static_cast<uint32_t>(dev.vid) << 16) | static_cast<uint32_t>(dev.pid);
    HANDLE hMon = INVALID_HANDLE_VALUE;
    uint64_t filterId = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto fit = m_persistentFilters.find(vpKey);
        if (fit != m_persistentFilters.end()) {
            hMon = fit->second.hMon;
            filterId = fit->second.filterId;
        }
    }

    std::wstring devPath;
    HANDLE hDev = OpenVBoxUsbDevice(dev.vid, dev.pid, dev.instanceId, devPath);

    if (hDev == INVALID_HANDLE_VALUE) {
        if (hMon == INVALID_HANDLE_VALUE) {
            hMon = CreateFileW(L"\\\\.\\VBoxUSBMon", GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (hMon == INVALID_HANDLE_VALUE) {
                UsbLog("Host CreateFileW(VBoxUSBMon) failed err=%lu", GetLastError());
                return UsbTunnelError::DriverMissingHost;
            }

            UsbIpProto::VBoxUsbFilter flt{};
            flt.u32Magic = UsbIpProto::VBOX_USBFILTER_MAGIC;
            flt.enmType = 4; // CAPTURE
            for (int i = 0; i < 11; ++i) flt.aFields[i].enmMatch = 1; // IGNORE
            flt.aFields[0].enmMatch = 3; // VENDOR_ID = NUM_EXACT
            flt.aFields[0].u16Value = dev.vid;
            flt.aFields[1].enmMatch = 3; // PRODUCT_ID = NUM_EXACT
            flt.aFields[1].u16Value = dev.pid;

            UsbIpProto::VBoxUsbFltAddOut addOut{};
            DWORD bytesRet = 0;
            if (!DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_ADD_FILTER, &flt, sizeof(flt),
                                 &addOut, sizeof(addOut), &bytesRet, nullptr) || addOut.rc != 0) {
                UsbLog("Host ADD_FILTER failed err=%lu rc=%d", GetLastError(), addOut.rc);
                CloseHandle(hMon);
                return UsbTunnelError::IoError;
            }
            filterId = addOut.uId;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_persistentFilters[vpKey] = FilterEntry{ hMon, filterId };
                SyncArmedFiltersLocked();
            }
        }

        DWORD bytesRet = 0;
        DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_RUN_FILTERS, nullptr, 0, nullptr, 0, &bytesRet, nullptr);
        if (!dev.preArmed) {
            RestartDeviceByInstance(dev.instanceId);
        }

        const int maxAttempts = dev.preArmed ? 20 : 240;
        for (int attempt = 0; attempt < maxAttempts; ++attempt) {
            hDev = OpenVBoxUsbDevice(dev.vid, dev.pid, dev.instanceId, devPath);
            if (hDev != INVALID_HANDLE_VALUE) break;
            Sleep(25);
        }

        if (hDev == INVALID_HANDLE_VALUE) {
            UsbLog("Host OpenVBoxUsbDevice timed out after %s", dev.preArmed ? "500ms" : "6s");
            if (!dev.preArmed) {
                // Do not leave the capture filter behind for a non-pre-armed device we could not capture
                FilterEntry fe{};
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    auto fit = m_persistentFilters.find(vpKey);
                    if (fit != m_persistentFilters.end()) {
                        fe = fit->second;
                        m_persistentFilters.erase(fit);
                        SyncArmedFiltersLocked();
                    }
                }
                if (fe.hMon != INVALID_HANDLE_VALUE) {
                    uint64_t fId = fe.filterId;
                    DeviceIoControl(fe.hMon, UsbIpProto::IOCTL_VBOXMON_REMOVE_FILTER, &fId, sizeof(fId),
                                    nullptr, 0, &bytesRet, nullptr);
                    CloseHandle(fe.hMon);
                    RestartDeviceByInstance(dev.instanceId);
                }
            }
            return UsbTunnelError::OpenFailed;
        }
    }

    uintptr_t devPtr = 0;
    OverlappedIoctl(hDev, UsbIpProto::IOCTL_VBOXUSB_GET_DEVICE, &devPtr, sizeof(devPtr),
                    &devPtr, sizeof(devPtr));

    UsbIpProto::VBoxUsbSupClaimDev claim{};
    claim.bInterfaceNumber = 0;
    claim.fClaimed = 0;
    BOOL claimed = OverlappedIoctl(hDev, UsbIpProto::IOCTL_VBOXUSB_CLAIM_DEVICE, &claim, sizeof(claim),
                                   &claim, sizeof(claim));
    UsbLog("Host CLAIM_DEVICE ok=%d claimed=%d err=%lu", claimed ? 1 : 0, (int)claim.fClaimed, GetLastError());

    auto devObj = std::make_shared<ExportedDevice>();
    devObj->info = dev;
    devObj->tag = UsbTunnelUtil::TagFor(dev.instanceId);
    devObj->devicePath = std::move(devPath);
    devObj->hMon = hMon;
    devObj->filterId = filterId;
    devObj->hDev = hDev;
    devObj->sendUrb = std::move(sendUrb);
    PrepareDescriptors(devObj.get());

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_devices[dev.instanceId] = devObj;
    }
    return UsbTunnelError::Ok;
}

bool UsbHostBridge::DetachDevice(const std::wstring& instanceId, bool keepFilter) {
    std::shared_ptr<ExportedDevice> devObj;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_devices.begin(); it != m_devices.end(); ++it) {
            if (_wcsicmp(it->first.c_str(), instanceId.c_str()) == 0) {
                devObj = it->second;
                m_devices.erase(it);
                break;
            }
        }
        if (!devObj) return false;
    }

    devObj->closing.store(true);
    { std::lock_guard<std::mutex> io(devObj->ioMutex); } // wait for a PushUrbRequest that is still enqueuing

    // Stop all endpoint workers, abort their pending I/O, then join them
    std::vector<std::shared_ptr<EpQueue>> queues;
    {
        std::lock_guard<std::mutex> ql(devObj->qMutex);
        for (auto& kv : devObj->queues) queues.push_back(kv.second);
    }
    for (auto& q : queues) {
        std::lock_guard<std::mutex> lk(q->m);
        q->stop = true;
        q->cv.notify_all();
    }
    DWORD bytesRet = 0;
    if (devObj->hDev != INVALID_HANDLE_VALUE) CancelIoEx(devObj->hDev, nullptr);
    std::vector<uint32_t> pending;
    {
        std::lock_guard<std::mutex> ql(devObj->qMutex);
        for (auto& kv : devObj->inflight) pending.push_back(kv.first);
    }
    for (uint32_t seq : pending) AbortRunningUrb(devObj.get(), seq); // otherwise join() can hang
    for (auto& q : queues) {
        if (q->th.joinable()) q->th.join();
    }
    {
        std::lock_guard<std::mutex> ql(devObj->qMutex);
        devObj->queues.clear();
        devObj->inflight.clear();
    }

    if (devObj->hDev != INVALID_HANDLE_VALUE) {
        UsbIpProto::VBoxUsbSupClaimDev rel{};
        rel.bInterfaceNumber = 0;
        rel.fClaimed = 0;
        OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_RELEASE_DEVICE, &rel, sizeof(rel),
                        &rel, sizeof(rel));
        CloseHandle(devObj->hDev);
        devObj->hDev = INVALID_HANDLE_VALUE;
    }
    if (!keepFilter) {
        uint32_t vpKey = (static_cast<uint32_t>(devObj->info.vid) << 16) | static_cast<uint32_t>(devObj->info.pid);
        FilterEntry fe{};
        bool hadPersistent = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            auto fit = m_persistentFilters.find(vpKey);
            if (fit != m_persistentFilters.end()) {
                fe = fit->second;
                m_persistentFilters.erase(fit);
                SyncArmedFiltersLocked();
                hadPersistent = true;
            }
        }
        HANDLE hMon = hadPersistent ? fe.hMon : devObj->hMon;
        uint64_t fId = hadPersistent ? fe.filterId : devObj->filterId;
        if (hMon != INVALID_HANDLE_VALUE) {
            DeviceIoControl(hMon, UsbIpProto::IOCTL_VBOXMON_REMOVE_FILTER,
                            &fId, sizeof(fId), nullptr, 0, &bytesRet, nullptr);
            CloseHandle(hMon);
        }
        // Restart the 80EE:CAFE VirtualBox devnode so Windows restores the original device driver immediately
        HDEVINFO vdevs = SetupDiGetClassDevsW(&GUID_VBOXUSB, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
        if (vdevs != INVALID_HANDLE_VALUE) {
            SP_DEVINFO_DATA vinfo{};
            vinfo.cbSize = sizeof(vinfo);
            for (DWORD vi = 0; SetupDiEnumDeviceInfo(vdevs, vi, &vinfo); ++vi) {
                wchar_t vinst[512]{};
                if (SetupDiGetDeviceInstanceIdW(vdevs, &vinfo, vinst, _countof(vinst), nullptr)) {
                    RestartDeviceByInstance(vinst);
                }
            }
            SetupDiDestroyDeviceInfoList(vdevs);
        }
        RestartDeviceByInstance(devObj->info.instanceId);
    }
    UsbLog("Host DetachDevice done vid=%04x pid=%04x keepFlt=%d", devObj->info.vid, devObj->info.pid, keepFilter ? 1 : 0);
    return true;
}

void UsbHostBridge::DetachAll() {
    std::vector<std::wstring> ids;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& kv : m_devices) ids.push_back(kv.first);
    }
    for (const auto& id : ids) {
        DetachDevice(id, false);
    }
    std::unordered_map<uint32_t, FilterEntry> leftover;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        leftover.swap(m_persistentFilters);
        SyncArmedFiltersLocked();
    }
    DWORD bytesRet = 0;
    for (const auto& kv : leftover) {
        if (kv.second.hMon != INVALID_HANDLE_VALUE) {
            uint64_t fId = kv.second.filterId;
            DeviceIoControl(kv.second.hMon, UsbIpProto::IOCTL_VBOXMON_REMOVE_FILTER,
                            &fId, sizeof(fId), nullptr, 0, &bytesRet, nullptr);
            CloseHandle(kv.second.hMon);
        }
    }
}

void UsbHostBridge::PruneDisconnectedDevices() {
    struct Entry {
        std::wstring id;
        std::wstring path;
    };
    std::vector<Entry> snapshot;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_devices.empty()) return;
        snapshot.reserve(m_devices.size());
        for (const auto& kv : m_devices) {
            snapshot.push_back({ kv.first, kv.second->devicePath });
        }
    }

    std::vector<std::wstring> presentPaths;
    HDEVINFO devs = SetupDiGetClassDevsW(&GUID_VBOXUSB, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devs != INVALID_HANDLE_VALUE) {
        SP_DEVICE_INTERFACE_DATA ifData{};
        ifData.cbSize = sizeof(ifData);
        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(devs, nullptr, &GUID_VBOXUSB, i, &ifData); ++i) {
            DWORD reqSize = 0;
            SetupDiGetDeviceInterfaceDetailW(devs, &ifData, nullptr, 0, &reqSize, nullptr);
            if (reqSize == 0) continue;
            std::vector<uint8_t> buf(reqSize, 0);
            auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
            if (SetupDiGetDeviceInterfaceDetailW(devs, &ifData, detail, reqSize, nullptr, nullptr)) {
                presentPaths.emplace_back(detail->DevicePath);
            }
        }
        SetupDiDestroyDeviceInfoList(devs);
    }

    for (const auto& e : snapshot) {
        bool stillPresent = false;
        for (const auto& p : presentPaths) {
            if (_wcsicmp(p.c_str(), e.path.c_str()) == 0) {
                stillPresent = true;
                break;
            }
        }
        if (!stillPresent) {
            UsbLog("Host PruneDisconnectedDevices detaching lost device");
            if (DetachDevice(e.id, true) && m_onDeviceLost) {
                m_onDeviceLost(e.id);
            }
        }
    }
}

void UsbHostBridge::PushUrbRequest(uint32_t tag, const std::vector<uint8_t>& packet) {
    if (packet.empty()) return;
    std::shared_ptr<ExportedDevice> devObj = FindByTag(tag);
    if (!devObj || devObj->closing.load()) return;

    std::lock_guard<std::mutex> io(devObj->ioMutex);
    if (devObj->closing.load()) return;
    devObj->rxBuffer.insert(devObj->rxBuffer.end(), packet.begin(), packet.end());
    ProcessStream(devObj.get());
    if (packet.size() >= 512 && devObj->rxTrace < 200) {
        ++devObj->rxTrace; // guarded by ioMutex
        UsbLog("Host RX chunk=%zu left=%zu", packet.size(), devObj->rxBuffer.size());
    }
}

void UsbHostBridge::ProcessStream(ExportedDevice* devObj) {
    while (!devObj->rxBuffer.empty()) {
        if (devObj->rxBuffer.size() < sizeof(UsbIpProto::OpHeader)) break;

        uint16_t ver = ntohs(*reinterpret_cast<const uint16_t*>(devObj->rxBuffer.data()));
        uint16_t opCmd = ntohs(*reinterpret_cast<const uint16_t*>(devObj->rxBuffer.data() + 2));

        if (ver == UsbIpProto::USBIP_VERSION && opCmd == UsbIpProto::OP_REQ_IMPORT) {
            if (devObj->rxBuffer.size() < sizeof(UsbIpProto::OpReqImport)) break;
            UsbIpProto::OpReqImport req{};
            memcpy(&req, devObj->rxBuffer.data(), sizeof(req));
            devObj->rxBuffer.erase(devObj->rxBuffer.begin(), devObj->rxBuffer.begin() + sizeof(req));
            HandleOpReqImport(devObj, req);
            continue;
        }

        if (devObj->rxBuffer.size() < sizeof(UsbIpProto::UsbIpHeader)) break;
        UsbIpProto::UsbIpHeader hdr{};
        memcpy(&hdr, devObj->rxBuffer.data(), sizeof(hdr));
        uint32_t cmd = ntohl(hdr.base.command);
        uint32_t dir = ntohl(hdr.base.direction);

        if (cmd == UsbIpProto::CMD_SUBMIT) {
            int32_t len = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.u.cmd_submit.transfer_buffer_length)));
            if (len > kMaxTransfer) {
                // Not a sane transfer: framing is lost, drop everything and resync
                UsbLog("Host CMD_SUBMIT absurd length %d, dropping stream buffer", len);
                devObj->rxBuffer.clear();
                break;
            }
            int32_t nPk = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.u.cmd_submit.number_of_packets)));
            size_t isoBytes = (nPk > 0 && nPk <= 4096) ? static_cast<size_t>(nPk) * 16 : 0; // iso descriptors trail the data
            size_t outBytes = (dir == 0 && len > 0) ? static_cast<size_t>(len) : 0;
            size_t totalNeeded = sizeof(UsbIpProto::UsbIpHeader) + outBytes + isoBytes;
            if (devObj->rxBuffer.size() < totalNeeded) break;
            const uint8_t* outPtr = outBytes > 0 ? (devObj->rxBuffer.data() + sizeof(UsbIpProto::UsbIpHeader)) : nullptr;
            if (isoBytes > 0) {
                // Isochronous transfers are not supported through VBoxUSB here: fail cleanly
                // (and keep the stream framing intact) instead of corrupting the stream.
                UsbLog("Host isochronous URB rejected (packets=%d)", nPk);
                SendRetSubmit(devObj, hdr, kENOSYS, 0, {});
            } else {
                HandleCmdSubmit(devObj, hdr, outPtr, outBytes);
            }
            devObj->rxBuffer.erase(devObj->rxBuffer.begin(), devObj->rxBuffer.begin() + totalNeeded);
            continue;
        }

        if (cmd == UsbIpProto::CMD_UNLINK) {
            devObj->rxBuffer.erase(devObj->rxBuffer.begin(), devObj->rxBuffer.begin() + sizeof(UsbIpProto::UsbIpHeader));
            HandleCmdUnlink(devObj, hdr);
            continue;
        }

        // Unknown framing byte; drop to resync
        devObj->rxBuffer.erase(devObj->rxBuffer.begin());
    }
}

void UsbHostBridge::HandleOpReqImport(ExportedDevice* devObj, const UsbIpProto::OpReqImport& req) {
    UsbIpProto::OpRepImport rep{};
    rep.hdr.version = htons(UsbIpProto::USBIP_VERSION);
    rep.hdr.command = htons(UsbIpProto::OP_REP_IMPORT);
    rep.hdr.status = htonl(0);
    rep.dev = devObj->wireInfo;
    snprintf(rep.dev.path, sizeof(rep.dev.path), "/sys/devices/pci0000:00/1-1");
    memcpy(rep.dev.busid, req.busid, sizeof(rep.dev.busid));

    UsbLog("Host OpReqImport busid=%s -> OpRepImport vid=%04x pid=%04x speed=%u ifaces=%u", req.busid,
           devObj->info.vid, devObj->info.pid, ntohl(rep.dev.speed), rep.dev.bNumInterfaces);
    std::vector<uint8_t> pkt(sizeof(rep));
    memcpy(pkt.data(), &rep, sizeof(rep));
    std::lock_guard<std::mutex> sl(devObj->sendMutex);
    if (devObj->sendUrb) devObj->sendUrb(pkt);
}

void UsbHostBridge::SendRetSubmit(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr, int32_t status,
                                  int32_t actualLen, const std::vector<uint8_t>& inPayload) {
    UsbIpProto::UsbIpHeader ret{};
    ret.base.command = htonl(UsbIpProto::RET_SUBMIT);
    ret.base.seqnum = hdr.base.seqnum;
    ret.base.devid = hdr.base.devid;
    ret.base.direction = hdr.base.direction;
    ret.base.ep = hdr.base.ep;
    ret.u.ret_submit.status = htonl(static_cast<uint32_t>(status));
    ret.u.ret_submit.actual_length = htonl(static_cast<uint32_t>(actualLen));

    std::vector<uint8_t> pkt(sizeof(ret) + inPayload.size());
    memcpy(pkt.data(), &ret, sizeof(ret));
    if (!inPayload.empty()) {
        memcpy(pkt.data() + sizeof(ret), inPayload.data(), inPayload.size());
    }
    std::lock_guard<std::mutex> sl(devObj->sendMutex);
    if (!devObj->sendUrb) return;
    constexpr size_t kChunk = 16384;
    for (size_t off = 0; off < pkt.size(); off += kChunk) {
        size_t take = (pkt.size() - off < kChunk) ? (pkt.size() - off) : kChunk;
        std::vector<uint8_t> sub(pkt.begin() + off, pkt.begin() + off + take);
        devObj->sendUrb(sub);
    }
}

void UsbHostBridge::HandleCmdSubmit(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr,
                                    const uint8_t* outData, size_t outLen) {
    if (devObj->closing.load()) return;

    auto ctx = std::make_shared<UrbCtx>();
    ctx->hdr = hdr;
    if (outData && outLen > 0) ctx->out.assign(outData, outData + outLen);
    ctx->queuedAt = GetTickCount64();

    uint32_t ep = ntohl(hdr.base.ep) & 0x0F;
    uint32_t dir = ntohl(hdr.base.direction);
    uint32_t key = (ep == 0) ? 0u : (ep | (dir == 1 ? 0x100u : 0u));
    uint32_t seq = ntohl(hdr.base.seqnum);


    std::shared_ptr<EpQueue> q;
    {
        std::lock_guard<std::mutex> ql(devObj->qMutex);
        if (devObj->closing.load()) return;
        auto& slot = devObj->queues[key];
        if (!slot) {
            slot = std::make_shared<EpQueue>();
            slot->th = std::thread(&UsbHostBridge::EpWorker, this, devObj, slot.get());
        }
        q = slot;
        devObj->inflight[seq] = ctx;
    }
    {
        std::lock_guard<std::mutex> lk(q->m);
        q->q.push_back(ctx);
    }
    q->cv.notify_one();
}

void UsbHostBridge::EpWorker(ExportedDevice* devObj, EpQueue* q) {
    for (;;) {
        std::shared_ptr<UrbCtx> ctx;
        {
            std::unique_lock<std::mutex> lk(q->m);
            q->cv.wait(lk, [&] { return q->stop || !q->q.empty(); });
            if (q->stop) break;
            ctx = q->q.front();
            q->q.pop_front();
        }
        ExecuteUrb(devObj, ctx);
    }
}

void UsbHostBridge::ExecuteUrb(ExportedDevice* devObj, const std::shared_ptr<UrbCtx>& ctx) {
    const UsbIpProto::UsbIpHeader& hdr = ctx->hdr;
    const uint32_t seq = ntohl(hdr.base.seqnum);
    ctx->running.store(true); // must be set before 'unlinked' is checked
    const unsigned long long startedAt = GetTickCount64();

    auto finish = [&](bool send, int32_t status, int32_t actualLen, const std::vector<uint8_t>& payload) {
        bool wasUnlinked;
        {
            std::lock_guard<std::mutex> ql(devObj->qMutex);
            wasUnlinked = ctx->unlinked.load();
            devObj->inflight.erase(seq);
        }
        if (send && !wasUnlinked && !devObj->closing.load()) {
            SendRetSubmit(devObj, hdr, status, actualLen, payload);
        }
    };

    if (devObj->closing.load() || ctx->unlinked.load()) {
        finish(false, 0, 0, {});
        return;
    }

    bool deviceGone = false;
    const uint32_t dir = ntohl(hdr.base.direction);
    const uint32_t ep = ntohl(hdr.base.ep);
    int32_t xferLen = static_cast<int32_t>(ntohl(static_cast<uint32_t>(hdr.u.cmd_submit.transfer_buffer_length)));
    if (xferLen < 0) xferLen = 0;

    int32_t status = 0;
    int32_t actualLen = 0;
    std::vector<uint8_t> inPayload;
    uint8_t trBm = 0, trBr = 0;
    uint16_t trWv = 0, trWi = 0;

    if (xferLen > kMaxTransfer) {
        finish(true, kEOVERFLOW, 0, {});
        return;
    }

    if (ep == 0) {
        const uint8_t* setup = hdr.u.cmd_submit.setup;
        uint8_t bmReq = setup[0];
        uint8_t bReq = setup[1];
        uint16_t wVal = static_cast<uint16_t>(setup[2] | (setup[3] << 8));
        uint16_t wIdx = static_cast<uint16_t>(setup[4] | (setup[5] << 8));
        trBm = bmReq; trBr = bReq; trWv = wVal; trWi = wIdx;

        if (bmReq == 0x00 && bReq == 0x09) {
            UsbIpProto::VBoxUsbSupSetConfig sc{ static_cast<uint8_t>(wVal & 0xFF) };
            if (!OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_SET_CONFIG, &sc, sizeof(sc), nullptr, 0)) {
                UsbLog("Host SET_CONFIG(%u) failed err=%lu", (unsigned)(wVal & 0xFF), GetLastError());
                status = kEPIPE;
            }
        } else if (bmReq == 0x01 && bReq == 0x0B) {
            UsbIpProto::VBoxUsbSupSelectInterface si{ static_cast<uint8_t>(wIdx & 0xFF), static_cast<uint8_t>(wVal & 0xFF) };
            if (!OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_SELECT_INTERFACE, &si, sizeof(si), nullptr, 0)) {
                status = kEPIPE;
            }
        } else if (bmReq == 0x02 && bReq == 0x01 && wVal == 0x00) {
            UsbIpProto::VBoxUsbSupClearEndpoint ce{ static_cast<uint8_t>(wIdx & 0xFF) };
            OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_CLEAR_ENDPOINT, &ce, sizeof(ce), nullptr, 0);
        } else if (bmReq == 0x80 && bReq == 0x00 && wIdx == 0 && wVal == 0 && !devObj->cachedStatus.empty()) {
            size_t n = (std::min)(static_cast<size_t>(xferLen), devObj->cachedStatus.size());
            inPayload.assign(devObj->cachedStatus.begin(), devObj->cachedStatus.begin() + n);
            actualLen = static_cast<int32_t>(n);
        } else if (bmReq == 0x80 && bReq == 0x06 && wIdx == 0 && wVal == 0x0100 && !devObj->cachedDevDesc.empty()) {
            size_t n = (std::min)(static_cast<size_t>(xferLen), devObj->cachedDevDesc.size());
            inPayload.assign(devObj->cachedDevDesc.begin(), devObj->cachedDevDesc.begin() + n);
            actualLen = static_cast<int32_t>(n);
        } else if (bmReq == 0x80 && bReq == 0x06 && wIdx == 0 && wVal == 0x0200 && !devObj->cachedCfgDesc.empty()) {
            size_t n = (std::min)(static_cast<size_t>(xferLen), devObj->cachedCfgDesc.size());
            inPayload.assign(devObj->cachedCfgDesc.begin(), devObj->cachedCfgDesc.begin() + n);
            actualLen = static_cast<int32_t>(n);
        } else if (bmReq == 0x80 && bReq == 0x06 && (wVal & 0xFF00) == 0x0300 &&
                   devObj->cachedStrings.count(static_cast<uint16_t>(wVal & 0xFF))) {
            const auto& cs = devObj->cachedStrings[static_cast<uint16_t>(wVal & 0xFF)];
            size_t n = (std::min)(static_cast<size_t>(xferLen), cs.size());
            inPayload.assign(cs.begin(), cs.begin() + n);
            actualLen = static_cast<int32_t>(n);
        } else {
            bool in = (dir == 1);
            std::vector<uint8_t> data;
            if (!in) data = ctx->out;
            uint32_t urbErr = 0;
            DWORD werr = 0;
            bool ok = ControlTransfer(devObj->hDev, setup, in, data, static_cast<size_t>(xferLen), &ctx->curOv, urbErr, werr);
            if (ok) {
                devObj->consecutiveGone.store(0);
                actualLen = static_cast<int32_t>(data.size());
                if (in) inPayload = std::move(data);
            } else {
                // CDC SET_CONTROL_LINE_STATE is meaningless for the Unisoc BROM; a 22 here must not abort the session
                const bool ackLocal = (bmReq == 0x21 && bReq == 0x22 && werr == ERROR_BAD_COMMAND);
                if (!devObj->closing.load() && !ctx->unlinked.load()) {
                    UsbLog("Host EP0 SEND_URB fail urbErr=%u winErr=%lu bmReq=%02x bReq=%02x wVal=%04x wIdx=%04x len=%d",
                           urbErr, werr, bmReq, bReq, wVal, wIdx, xferLen);
                    if (werr == ERROR_BAD_COMMAND && !devObj->diagLogged.exchange(true)) {
                        DEVINST dn = 0;
                        ULONG dnStat = 0, dnProb = 0;
                        CONFIGRET cr = CM_Locate_DevNodeW(&dn, const_cast<wchar_t*>(devObj->info.instanceId.c_str()), CM_LOCATE_DEVNODE_NORMAL);
                        if (cr == CR_SUCCESS) cr = CM_Get_DevNode_Status(&dnStat, &dnProb, dn, 0);
                        uint8_t probeSetup[8] = { 0x80, 0x06, 0x00, 0x01, 0x00, 0x00, 18, 0 };
                        std::vector<uint8_t> probeData;
                        uint32_t pUrb = 0;
                        DWORD pWin = 0;
                        bool pOk = ControlTransfer(devObj->hDev, probeSetup, true, probeData, 18, nullptr, pUrb, pWin);
                        UsbLog("Host EP0 diag cr=%lu stat=0x%lx prob=%lu probeDevDescOk=%d urb=%u win=%lu",
                               (unsigned long)cr, (unsigned long)dnStat, (unsigned long)dnProb, pOk ? 1 : 0, pUrb, pWin);
                    }
                    bool isStringDesc = (bmReq == 0x80 && bReq == 0x06 && (wVal & 0xFF00) == 0x0300);
                    if (ackLocal) {
                        UsbLog("Host EP0 SET_CONTROL_LINE_STATE acknowledged locally");
                    } else if (IsDeviceGoneError(werr) || (!isStringDesc && werr == ERROR_BAD_COMMAND)) {
                        if (devObj->consecutiveGone.fetch_add(1) + 1 >= 2) {
                            deviceGone = true;
                        }
                    }
                }
                status = ackLocal ? 0 : kEPIPE;
            }
        }
    } else {
        const uint8_t addr = static_cast<uint8_t>(ep & 0x0F);
        const bool in = (dir == 1);
        const uint8_t known = devObj->epType[addr | (in ? 0x10 : 0)];
        const uint32_t type = known ? static_cast<uint32_t>(known - 1) : 2u; // unknown -> bulk
        const size_t chunk = (type == 2) ? kBulkChunk : static_cast<size_t>((std::max)(xferLen, 1));
        size_t total = static_cast<size_t>(xferLen);
        size_t done = 0;
        bool first = true;

        while ((done < total || first) && status == 0) {
            first = false;
            if (devObj->closing.load() || ctx->unlinked.load()) break;
            size_t req = (std::min)(total - done, chunk);
            std::vector<uint8_t> buf(req, 0);
            if (!in && req > 0) {
                size_t avail = ctx->out.size() > done ? ctx->out.size() - done : 0;
                memcpy(buf.data(), ctx->out.data() + done, (std::min)(req, avail));
            }
            UsbIpProto::VBoxUsbSupUrb urb{};
            urb.type = type;
            urb.ep = addr;
            urb.dir = in ? 1 : 2; // 1=IN, 2=OUT
            urb.flags = in ? 1 : 0; // SHORT_OK for IN
            urb.len = buf.size();
            urb.buf = reinterpret_cast<uintptr_t>(buf.data());

            BOOL ioOk = OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_SEND_URB,
                                        &urb, sizeof(urb), &urb, sizeof(urb), &ctx->curOv);
            if (ioOk && urb.error == 0) {
                devObj->consecutiveGone.store(0);
                size_t got = static_cast<size_t>((std::min<uint64_t>)(urb.len, req));
                if (in && got > 0) inPayload.insert(inPayload.end(), buf.begin(), buf.begin() + got);
                done += got;
                if (got < req) break; // short packet ends the transfer
                if (req == 0) break;
            } else {
                DWORD werr = GetLastError();
                if (in && urb.len > 0 && ctx->unlinked.load()) {
                    const size_t lost = static_cast<size_t>((std::min<uint64_t>)(urb.len, req));
                    UsbLog("PHONE seq=%u ep%u !!DATA DROPPED!! cancelled read held %s", seq, (unsigned)addr,
                           UsbTraceFmt::Data(buf.data(), lost).c_str());
                }
                if (!devObj->closing.load() && !ctx->unlinked.load()) {
                    UsbLog("Host BULK ep%u %s req=%zu fail ioOk=%d urbErr=%u winErr=%lu", (unsigned)addr, in ? "IN" : "OUT",
                           req, ioOk ? 1 : 0, (unsigned)urb.error, werr);
                }
                if (!ioOk && !devObj->closing.load() && !ctx->unlinked.load() &&
                    (IsDeviceGoneError(werr) || (werr == ERROR_BAD_COMMAND && devObj->consecutiveGone.fetch_add(1) + 1 >= 2))) {
                    deviceGone = true;
                }
                status = kEPIPE;
            }
        }
        actualLen = static_cast<int32_t>(done);
    }

    if (deviceGone && !devObj->closing.load()) {
        std::wstring lostId = devObj->info.instanceId;
        {
            std::lock_guard<std::mutex> ql(devObj->qMutex);
            devObj->inflight.erase(seq);
        }
        std::thread([this, lostId]() {
            if (DetachDevice(lostId, true) && m_onDeviceLost) {
                m_onDeviceLost(lostId);
            }
        }).detach();
        return;
    }

    if (devObj->traceCount.fetch_add(1) < 100000) {
        const char* tag = ctx->unlinked.load() ? " [unlinked]" : "";
        const std::string data = dir == 1
            ? UsbTraceFmt::Data(inPayload.data(), inPayload.size())
            : UsbTraceFmt::Data(ctx->out.data(), (std::min)(ctx->out.size(), static_cast<size_t>((std::max)(actualLen, 0))));
        const unsigned long long devMs = GetTickCount64() - startedAt, queueMs = startedAt - ctx->queuedAt;
        const bool dropped = ctx->unlinked.load() && dir == 1 && !inPayload.empty();
        if (ep == 0) {
            UsbLog("PHONE seq=%u ep0 %02x %02x %04x %04x req=%d status=%d actual=%d dev=%llums queue=%llums %s%s%s",
                   seq, trBm, trBr, trWv, trWi, xferLen, status, actualLen, devMs, queueMs, data.c_str(), tag,
                   dropped ? " !!DATA DROPPED!!" : "");
        } else {
            UsbLog("PHONE seq=%u ep%u %s req=%d status=%d actual=%d dev=%llums queue=%llums %s%s%s", seq, (unsigned)ep,
                   dir == 1 ? "IN " : "OUT", xferLen, status, actualLen, devMs, queueMs, data.c_str(), tag,
                   dropped ? " !!DATA DROPPED!!" : "");
        }
    }

    finish(true, status, actualLen, inPayload);
}

// Removes a running URB from the physical device. Without this a cancelled bulk IN stays
// pending inside VBoxUSB, blocks its endpoint queue and swallows the phone's next reply.
// Holding qMutex guarantees the worker cannot move on to the next URB while we abort.
// The loop covers the window between "picked up" and "submitted to the driver".
void UsbHostBridge::AbortRunningUrb(ExportedDevice* devObj, uint32_t seq) {
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        {
            std::lock_guard<std::mutex> ql(devObj->qMutex);
            auto it = devObj->inflight.find(seq);
            if (it == devObj->inflight.end() || !it->second->running.load()) return;
            if (devObj->hDev == INVALID_HANDLE_VALUE) return;

            const UsbIpProto::UsbIpHeader& h = it->second->hdr;
            const uint8_t addr = static_cast<uint8_t>(ntohl(h.base.ep) & 0x0F);
            if (addr == 0) {
                OVERLAPPED* ov = it->second->curOv.load();
                if (ov) CancelIoEx(devObj->hDev, ov);
                return; // the control pipe cannot be aborted
            }
            UsbIpProto::VBoxUsbSupClearEndpoint ep{
                static_cast<uint8_t>(addr | (ntohl(h.base.direction) == 1 ? 0x80 : 0)) };
            if (!OverlappedIoctl(devObj->hDev, UsbIpProto::IOCTL_VBOXUSB_ABORT_ENDPOINT,
                                 &ep, sizeof(ep), nullptr, 0)) {
                UsbLog("Host ABORT_ENDPOINT(%02x) failed err=%lu", (unsigned)ep.bEndpoint, GetLastError());
                return;
            }
        }
        if (GetTickCount64() - start > 500) {
            UsbLog("Host URB seq=%u still pending after abort", seq);
            return;
        }
        Sleep(1);
    }
}

void UsbHostBridge::HandleCmdUnlink(ExportedDevice* devObj, const UsbIpProto::UsbIpHeader& hdr) {
    uint32_t target = ntohl(hdr.u.cmd_unlink.seqnum);
    bool found = false;
    {
        std::lock_guard<std::mutex> ql(devObj->qMutex);
        auto it = devObj->inflight.find(target);
        if (it != devObj->inflight.end()) {
            it->second->unlinked.store(true);
            found = true;
        }
    }
    if (found) AbortRunningUrb(devObj, target);

    UsbLog("Host UNLINK target=%u found=%d", target, found ? 1 : 0);

    UsbIpProto::UsbIpHeader ret{};
    ret.base.command = htonl(UsbIpProto::RET_UNLINK);
    ret.base.seqnum = hdr.base.seqnum;
    ret.base.devid = hdr.base.devid;
    ret.base.direction = hdr.base.direction;
    ret.base.ep = hdr.base.ep;
    // -ECONNRESET: the URB was still pending and has been cancelled; 0: it had already completed
    ret.u.ret_unlink.status = htonl(static_cast<uint32_t>(found ? kECONNRESET : 0));

    std::vector<uint8_t> pkt(sizeof(ret));
    memcpy(pkt.data(), &ret, sizeof(ret));
    std::lock_guard<std::mutex> sl(devObj->sendMutex);
    if (devObj->sendUrb) devObj->sendUrb(pkt);
}
