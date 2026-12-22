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
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct RemoteFileEntry {
    uint32_t fileId = 0;
    bool isDir = false;
    uint64_t size = 0;
    std::wstring relPath;
};

class VirtualClipboard {
public:
    using PullFn = std::function<bool(uint32_t transferId, uint32_t fileId, uint64_t offset, BYTE* dst, DWORD want, DWORD& outRead, bool& outEof)>;
    using CancelFn = std::function<void(uint32_t transferId)>;

    ~VirtualClipboard();

    void Start(std::function<void(DWORD)> onClipSeqChanged);
    void Stop();
    void SetRemoteFiles(uint32_t transferId, std::vector<RemoteFileEntry> entries, PullFn pullFn, CancelFn cancelFn);
    void ClearIfOwned();

private:
    void StaLoop();

    std::atomic<bool> m_running{ false };
    std::atomic<DWORD> m_staThreadId{ 0 };
    std::thread m_thread;
    std::function<void(DWORD)> m_onClipSeqChanged;

    struct PendingOffer {
        uint32_t transferId = 0;
        std::vector<RemoteFileEntry> entries;
        PullFn pullFn;
        CancelFn cancelFn;
    };
    std::mutex m_mutex;
    PendingOffer m_pending;
    bool m_hasPending = false;
};
