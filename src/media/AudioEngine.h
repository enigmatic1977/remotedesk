#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

class AudioEngine {
public:
    static constexpr int SAMPLE_RATE = 24000;
    static constexpr int CHANNELS = 2;
    static constexpr int BITS_PER_SAMPLE = 16;
    static constexpr size_t CHUNK_BYTES = 960; // 10ms @ 24kHz stereo 16-bit

    using PcmCallback = std::function<void(const BYTE* data, size_t len)>;

    ~AudioEngine();

    // Host loopback capture
    void StartCapture(PcmCallback cb);
    void StopCapture();

    // Viewer playback
    void StartPlayback();
    void PushPlaybackPcm(const BYTE* data, size_t len);
    void StopPlayback();

private:
    void CaptureLoop();

    // Capture state
    std::atomic<bool> m_capturing{ false };
    std::thread m_capThread;
    PcmCallback m_capCb;

    // Playback state
    static constexpr int POOL_SIZE = 24;
    struct WaveSlot {
        WAVEHDR hdr{};
        std::vector<BYTE> buf;
        bool inUse = false;
    };
    std::mutex m_playMutex;
    HWAVEOUT m_waveOut = nullptr;
    WaveSlot m_slots[POOL_SIZE]{};
};
