#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

// Host side screen capture on its own thread, so that encoding never delays input or USB traffic.
// At most kWindow frames are on the way: a slow link lowers the frame rate instead of adding delay.
class VideoStreamer {
public:
    ~VideoStreamer() { Stop(); }
    void Start();
    void Stop();
    void Configure(bool active, int quality, bool usbBusy);
    void Refresh();                 // new session, or the viewer lost something
    void Ack(uint32_t seq);
    void SetH264(bool enable);      // the viewer says what it can decode
    std::vector<std::vector<BYTE>> Take();

private:
    void Run();
    bool m_wantH264 = false;
    ULONGLONG m_congested = 0;
    std::thread m_thread;
    std::mutex m_mutex;
    std::atomic<bool> m_running{ false };
    bool m_active = false, m_usbBusy = false, m_refresh = true;
    int m_quality = 1;
    std::vector<std::vector<BYTE>> m_ready;
    std::deque<uint32_t> m_inFlight;    // last sequence number of each unacknowledged frame
    uint32_t m_seq = 0;
    ULONGLONG m_lastPublish = 0;
};
