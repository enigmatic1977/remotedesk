#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "../media/VideoStreamer.h"
#include "../input/RemoteInput.h"
#include "../media/AudioEngine.h"
#include "../media/SessionRecorder.h"
#include "../usb/UsbEnumerator.h"
#include "../usb/UsbTunnel.h"
#include "FileTransfer.h"

enum class ServerState {
    Disconnected = 0,
    Connecting,
    Online
};

enum class SessionState {
    Idle = 0,
    WaitingApproval,
    ConnectingP2P,
    ConnectedP2P,
    ConnectingRelay,
    ConnectedRelay,
    PeerOffline,
    Rejected,
    Reconnecting,
    PeerReconnecting,
    PeerClosed
};

class ServerClient {
public:
    static constexpr UINT WM_SERVER_STATUS    = WM_APP + 101;
    static constexpr UINT WM_SESSION_STATUS   = WM_APP + 102;
    static constexpr UINT WM_VIDEO_FRAME      = WM_APP + 103;
    static constexpr UINT WM_INCOMING_REQUEST = WM_APP + 104;
    static constexpr UINT WM_HOST_EVENT       = WM_APP + 105; // wParam: 1=connected, 0=disconnected
    static constexpr UINT WM_CHAT_MESSAGE     = WM_APP + 107;
    static constexpr UINT WM_PRIVACY_MODE     = WM_APP + 110;
    static constexpr UINT WM_FILE_TRANSFER    = WM_APP + 111; // wParam: 1=manifestReady, 2=relayLimitError
    static constexpr UINT WM_USB_DEVICES      = WM_APP + 112;
    static constexpr UINT WM_USB_STATUS       = WM_APP + 113; // wParam: 0=attached,1=detached(lParam=1: lost),2=missingViewerDrv,3=missingHostDrv,4=error,
                                                                    // 5=hostCaptureFailed,6=viewerPortFailed,7=timeout

    static constexpr const char* SERVER_HOST = "185.255.94.134";
    static constexpr int SERVER_TLS_PORT = 5543;
    static constexpr int SERVER_UDP_PORT = 5544;

    ServerClient() = default;
    ~ServerClient();

    ServerClient(const ServerClient&) = delete;
    ServerClient& operator=(const ServerClient&) = delete;

    void Start(HWND notifyHwnd, const std::string& preferredId = "");
    void Stop();

    void ConnectToPeer(const std::string& rawTargetId);
    void DisconnectSession();
    void DisconnectHost();
    void SendRemoteInput(const RemoteInputEvent& ev);
    void SetStreamQuality(int level);
    void SendPrivacyMode(bool enabled);
    void SetRemoteAudioEnabled(bool enabled);
    bool IsRemoteAudioEnabled() const { return m_viewerAudioEnabled.load(); }
    bool StartRecording(const std::wstring& folder, int width, int height);
    bool StopRecording(std::wstring& outFilePath);
    bool IsRecording() const { return m_recorder.IsRecording(); }
    void RefreshHostUsbList();
    std::vector<UsbDeviceInfo> GetRemoteUsbDevices() const;
    void RequestUsbAttach(const std::wstring& instanceId);
    void RequestUsbDetach(const std::wstring& instanceId);
    // A virtual USB port on this (viewer) PC went away on its own, or the host lost the device.
    void OnViewerUsbGone(const std::wstring& instanceId, bool notifyHost);
    void SendChatMessage(const std::wstring& text);
    bool TakeIncomingChat(std::wstring& outText);
    void SendClipboardFiles(const std::vector<std::wstring>& paths);
    bool TakeReceivedManifest(uint32_t& outTransferId, std::vector<RemoteFileEntry>& outEntries);
    bool PullRemoteFile(uint32_t transferId, uint32_t fileId, uint64_t offset,
                        BYTE* dst, DWORD want, DWORD& outRead, bool& outEof);
    void CancelRemoteTransfer(uint32_t transferId);
    bool RespondToIncoming(const std::string& fromId, bool accept);

    ServerState State() const { return m_state.load(); }
    SessionState CurrentSessionState() const { return m_sessionState.load(); }
    bool IsOnline() const { return m_state.load() == ServerState::Online; }
    bool IsHostMouseLocked() const { return GetTickCount64() < m_hostMouseLockUntil.load(); }
    std::wstring MyFormattedId() const;
    std::string MyRawId() const;
    std::string HostViewerId() const;
    std::wstring PeerName() const;
    std::vector<std::vector<BYTE>> TakeFrames();
    void RequestVideoRefresh();
    void DisableH264();     // this PC cannot show the video stream: ask for JPEG
    bool IsRecordingVideo() const { return m_recorder.IsRecording(); }
    void RecordVideoFrame(const std::vector<BYTE>& jpeg) { m_recorder.PushVideoFrame(jpeg.data(), jpeg.size()); }
    std::string TakeIncomingFromRaw();
    static std::wstring FormatId(const std::string& raw);

private:
    struct PendingRequest {
        std::string fromId;
        std::string nameUtf8;
        std::string pubIp;
        int pubPort = 0;
        std::string lanIp;
        int lanPort = 0;
    };

    void WorkerLoop();
    void SetState(ServerState state, const std::wstring& formattedId);
    void SetSessionState(SessionState state);
    void OnFrameReceived(std::vector<BYTE>&& jpeg);
    static std::string ExtractJsonString(const std::string& json, const char* key);
    bool TryUdpPunch(SOCKET udpSock, const std::string& pubIp, int pubPort, const std::string& lanIp, int lanPort, sockaddr_in& outPeerAddr);

    HWND m_notifyHwnd = nullptr;
    std::atomic<bool> m_running{ false };
    std::atomic<ServerState> m_state{ ServerState::Disconnected };
    std::atomic<SessionState> m_sessionState{ SessionState::Idle };
    std::atomic<ULONGLONG> m_hostMouseLockUntil{ 0 };
    std::atomic<bool> m_hostUseP2P{ false };
    std::atomic<bool> m_viewerAudioEnabled{ true };
    mutable std::mutex m_mutex;
    std::wstring m_formattedId;
    std::string m_preferredId;
    std::string m_rawId;
    std::string m_pendingTarget;
    bool m_pendingReconnect = false;
    std::string m_activeTarget;
    std::string m_pendingDisconnect;
    std::string m_incomingFrom;
    PendingRequest m_pendingIncoming;
    std::string m_cancelledIncomingId;
    std::string m_pendingAcceptId;
    std::string m_pendingRejectId;
    std::string m_lastAcceptedViewer;
    std::string m_hostViewerId;
    std::wstring m_peerName;
    bool m_pendingHostDisconnect = false;
    int m_pendingQuality = -1;
    int m_savedQuality = 1;
    int m_pendingPrivacy = -1;
    int m_pendingAudioToggle = -1;
    std::mutex m_audioOutMutex;
    std::vector<BYTE> m_pendingAudioOut;
    std::vector<std::wstring> m_pendingChatsOut;
    std::vector<std::wstring> m_incomingChats;
    std::vector<std::string> m_pendingFileCtrl;
    std::vector<UsbDeviceInfo> m_remoteUsbDevices;
    std::vector<std::pair<std::wstring, ULONGLONG>> m_userDetached;
    std::vector<UsbDeviceInfo> m_hostAttaching;   // host: captures still in progress
    std::vector<std::wstring> m_initialUsbIds;
    std::vector<std::wstring> m_connectingUsbIds;
    std::vector<std::pair<std::wstring, ULONGLONG>> m_connectingSince; // attach start time (GetTickCount64)
    bool m_initialUsbCaptured = false;
    bool m_pendingHostUsbRefresh = false;
    uint32_t m_recvManifestTid = 0;
    std::vector<RemoteFileEntry> m_recvManifestEntries;
    std::map<uint32_t, uint64_t> m_recvFileSizes;
    uint32_t m_activePullTid = 0;
    uint32_t m_activePullFid = 0;
    std::vector<RemoteInputEvent> m_pendingInputs;
    FileTransfer m_fileTransfer;
    AudioEngine m_audio;
    SessionRecorder m_recorder;
    UsbViewerBridge m_usbViewer;
    UsbHostBridge m_usbHost;
    mutable std::mutex m_frameMutex;
    std::vector<std::vector<BYTE>> m_frameQueue;    // guarded by m_frameMutex
    std::atomic<uint32_t> m_videoAck{ 0 };          // highest received sequence still to be acknowledged
    std::atomic<bool> m_videoRefresh{ false };
    std::string m_usbDbgBuf;            // host trace waiting to be sent, guarded by m_mutex
    ULONGLONG m_usbDbgSince = 0;
    std::atomic<bool> m_videoIsJpeg{ false };       // viewer: the host still sends JPEG
    std::atomic<ULONGLONG> m_noH264Until{ 0 };      // viewer: too much loss for H.264
    VideoStreamer m_streamer;
    std::thread m_thread;
};


