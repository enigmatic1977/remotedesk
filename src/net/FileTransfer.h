#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "VirtualClipboard.h"

#pragma pack(push, 1)
struct FileChunkHeader {
    char magic[4];        // "FCHK"
    uint32_t fileId;
    uint32_t chunkIndex;
    uint32_t chunkCount;
    uint32_t chunkLen;
};

struct FileAckHeader {
    char magic[4];        // "FACK"
    uint32_t fileId;
    uint32_t chunkIndex;
};
#pragma pack(pop)

class FileTransfer {
public:
    static constexpr size_t UDP_CHUNK_SIZE = 1200;
    static constexpr size_t RELAY_CHUNK_SIZE = 16384;
    static constexpr uint64_t RELAY_MAX_BYTES = 50ULL * 1024 * 1024;
    static constexpr int WINDOW_SIZE = 32;

    ~FileTransfer();

    void Reset();

    // Sender side (manifest on Copy, stream on PULL)
    bool QueueManifest(const std::vector<std::wstring>& paths, std::vector<std::string>& outControlMsgs);
    bool StartPullFile(uint32_t transferId, uint32_t fileId, bool isP2P, std::string& outErrMsg);
    void CancelOutgoing(uint32_t transferId);
    bool TickSend(bool isP2P, uintptr_t udpSock, const void* peerAddr, int peerAddrLen,
                  std::vector<std::string>& outRelayMsgs);
    bool OnUdpAck(const BYTE* pkt, size_t len);

    // Receiver side (manifest -> VirtualClipboard, chunks -> IStream::Read)
    bool OnControlMessage(const std::string& payload,
                          bool& outManifestReady, uint32_t& outTransferId, std::vector<RemoteFileEntry>& outEntries,
                          bool& outPullRequested, uint32_t& outPullTid, uint32_t& outPullFid,
                          bool& outCancelRequested, uint32_t& outCancelTid,
                          bool& outRelayLimitErr);
    bool OnUdpChunk(const BYTE* pkt, size_t len, uintptr_t udpSock, const void* fromAddr, int fromLen);

    void PreparePullFile(uint32_t transferId, uint32_t fileId, uint64_t totalSize);
    bool ReadStreamBytes(uint32_t transferId, uint32_t fileId, uint64_t offset,
                         BYTE* dst, DWORD want, DWORD& outRead, bool& outEof);
    void CancelPull(uint32_t transferId);

private:
    struct OutItem {
        uint32_t fileId = 0;
        bool isDir = false;
        uint64_t size = 0;
        std::wstring fullPath;
        std::wstring relPath;
    };

    struct SendState {
        HANDLE hFile = INVALID_HANDLE_VALUE;
        uint32_t transferId = 0;
        uint32_t fileId = 0;
        uint64_t totalSize = 0;
        uint32_t chunkCount = 0;
        uint32_t chunkSize = UDP_CHUNK_SIZE;
        uint32_t windowStart = 0;
        bool p2p = false;
        std::vector<uint8_t> acked;
        std::vector<std::chrono::steady_clock::time_point> sentAt;
    };

    void CollectPathRecursive(const std::wstring& fullPath, const std::wstring& relPath,
                              uint32_t& nextId, std::vector<OutItem>& items);
    void CloseSendState();

    mutable std::mutex m_mutex;
    std::condition_variable m_streamCv;

    // Outgoing offered manifest + active pull state
    uint32_t m_nextTransferId = 1;
    uint32_t m_nextFileId = 1;
    uint32_t m_offeredTransferId = 0;
    std::vector<OutItem> m_offeredItems;
    SendState m_sendState;

    // Incoming manifest building
    uint32_t m_buildingTransferId = 0;
    std::vector<RemoteFileEntry> m_buildingEntries;

    // Incoming active IStream pull state
    uint32_t m_streamTransferId = 0;
    uint32_t m_streamFileId = 0;
    uint64_t m_streamSize = 0;
    uint64_t m_streamReadPos = 0;
    uint32_t m_streamNextChunk = 0;
    std::vector<BYTE> m_streamCarry;
    size_t m_streamCarryOff = 0;
    std::map<uint32_t, std::vector<BYTE>> m_streamChunks;
    bool m_streamError = false;
    bool m_streamCancelled = false;
};
