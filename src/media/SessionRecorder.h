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
#include <vector>

struct IMFSinkWriter;

class SessionRecorder {
public:
    static constexpr int VIDEO_FPS = 15;

    ~SessionRecorder();

    bool Start(const std::wstring& folder, int width, int height);
    void PushVideoFrame(const BYTE* jpegData, size_t len);
    void PushAudioPcm(const BYTE* pcmData, size_t len);
    bool Stop(std::wstring& outFilePath);
    bool IsRecording() const { return m_recording.load(); }

private:
    std::atomic<bool> m_recording{ false };
    std::mutex m_mutex;

    HMODULE m_mfPlat = nullptr;
    HMODULE m_mfReadWrite = nullptr;
    bool m_mfStarted = false;
    bool m_comInited = false;
    IMFSinkWriter* m_writer = nullptr;
    DWORD m_videoStream = 0;
    DWORD m_audioStream = 0;

    std::wstring m_filePath;
    int m_width = 0;
    int m_height = 0;
    ULONGLONG m_startTick = 0;
    int64_t m_lastVideoPts = -1;
    uint64_t m_audioSamples48k = 0;
};
