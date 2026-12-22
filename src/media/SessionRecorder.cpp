#include "SessionRecorder.h"
#include "AudioEngine.h"
#include "ScreenCapture.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <cstdio>
#include <cstring>

namespace {

using MFStartupFn = HRESULT(WINAPI*)(ULONG, DWORD);
using MFShutdownFn = HRESULT(WINAPI*)();
using MFCreateSinkWriterFromURLFn = HRESULT(WINAPI*)(LPCWSTR, IMFByteStream*, IMFAttributes*, IMFSinkWriter**);
using MFCreateMediaTypeFn = HRESULT(WINAPI*)(IMFMediaType**);
using MFCreateMemoryBufferFn = HRESULT(WINAPI*)(DWORD, IMFMediaBuffer**);
using MFCreateSampleFn = HRESULT(WINAPI*)(IMFSample**);

constexpr GUID kMFMediaType_Video      = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
constexpr GUID kMFMediaType_Audio      = { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
constexpr GUID kMFVideoFormat_H264     = { 0x34363248, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
constexpr GUID kMFVideoFormat_RGB32    = { 22,         0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
constexpr GUID kMFAudioFormat_AAC      = { 0x00001610, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };
constexpr GUID kMFAudioFormat_PCM      = { 1,          0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };

void CreateDirTree(const std::wstring& dir) {
    if (dir.empty()) return;
    size_t pos = 0;
    if (dir.size() >= 2 && dir[1] == L':') pos = 2;
    while ((pos = dir.find_first_of(L"\\/", pos + 1)) != std::wstring::npos) {
        std::wstring sub = dir.substr(0, pos);
        if (!sub.empty()) CreateDirectoryW(sub.c_str(), nullptr);
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

UINT64 PackU32Pair(UINT32 hi, UINT32 lo) {
    return (static_cast<UINT64>(hi) << 32) | static_cast<UINT64>(lo);
}

} // namespace

SessionRecorder::~SessionRecorder() {
    std::wstring dummy;
    Stop(dummy);
}

bool SessionRecorder::Start(const std::wstring& folder, int width, int height) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_recording.load() || width <= 0 || height <= 0) return false;

    // H.264 requires even dimensions
    int encW = (width + 1) & ~1;
    int encH = (height + 1) & ~1;

    m_mfPlat = LoadLibraryW(L"mfplat.dll");
    m_mfReadWrite = LoadLibraryW(L"mfreadwrite.dll");
    if (!m_mfPlat || !m_mfReadWrite) {
        if (m_mfReadWrite) { FreeLibrary(m_mfReadWrite); m_mfReadWrite = nullptr; }
        if (m_mfPlat) { FreeLibrary(m_mfPlat); m_mfPlat = nullptr; }
        return false;
    }

    auto fnStartup = reinterpret_cast<MFStartupFn>(GetProcAddress(m_mfPlat, "MFStartup"));
    auto fnCreateType = reinterpret_cast<MFCreateMediaTypeFn>(GetProcAddress(m_mfPlat, "MFCreateMediaType"));
    auto fnCreateWriter = reinterpret_cast<MFCreateSinkWriterFromURLFn>(GetProcAddress(m_mfReadWrite, "MFCreateSinkWriterFromURL"));
    if (!fnStartup || !fnCreateType || !fnCreateWriter) {
        FreeLibrary(m_mfReadWrite); m_mfReadWrite = nullptr;
        FreeLibrary(m_mfPlat); m_mfPlat = nullptr;
        return false;
    }

    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    m_comInited = SUCCEEDED(hrCom);

    if (FAILED(fnStartup(MF_VERSION, 0))) {
        if (m_comInited) { CoUninitialize(); m_comInited = false; }
        FreeLibrary(m_mfReadWrite); m_mfReadWrite = nullptr;
        FreeLibrary(m_mfPlat); m_mfPlat = nullptr;
        return false;
    }
    m_mfStarted = true;

    CreateDirTree(folder);
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t fname[96]{};
    _snwprintf_s(fname, _countof(fname), _TRUNCATE, L"RemoteDesk_%04d%02d%02d_%02d%02d%02d.mp4",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    m_filePath = folder;
    if (!m_filePath.empty() && m_filePath.back() != L'\\') m_filePath.push_back(L'\\');
    m_filePath += fname;

    IMFSinkWriter* writer = nullptr;
    IMFMediaType* vOut = nullptr;
    IMFMediaType* vIn = nullptr;
    IMFMediaType* aOut = nullptr;
    IMFMediaType* aIn = nullptr;
    bool ok = false;

    do {
        if (FAILED(fnCreateWriter(m_filePath.c_str(), nullptr, nullptr, &writer)) || !writer) break;

        // Output Video: H.264
        if (FAILED(fnCreateType(&vOut))) break;
        vOut->SetGUID(MF_MT_MAJOR_TYPE, kMFMediaType_Video);
        vOut->SetGUID(MF_MT_SUBTYPE, kMFVideoFormat_H264);
        vOut->SetUINT32(MF_MT_AVG_BITRATE, 2500000);
        vOut->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        vOut->SetUINT64(MF_MT_FRAME_SIZE, PackU32Pair(encW, encH));
        vOut->SetUINT64(MF_MT_FRAME_RATE, PackU32Pair(VIDEO_FPS, 1));
        vOut->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, PackU32Pair(1, 1));
        if (FAILED(writer->AddStream(vOut, &m_videoStream))) break;

        // Input Video: RGB32
        if (FAILED(fnCreateType(&vIn))) break;
        vIn->SetGUID(MF_MT_MAJOR_TYPE, kMFMediaType_Video);
        vIn->SetGUID(MF_MT_SUBTYPE, kMFVideoFormat_RGB32);
        vIn->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        vIn->SetUINT64(MF_MT_FRAME_SIZE, PackU32Pair(encW, encH));
        vIn->SetUINT64(MF_MT_FRAME_RATE, PackU32Pair(VIDEO_FPS, 1));
        vIn->SetUINT64(MF_MT_PIXEL_ASPECT_RATIO, PackU32Pair(1, 1));
        if (FAILED(writer->SetInputMediaType(m_videoStream, vIn, nullptr))) break;

        // Output Audio: AAC 48kHz stereo
        if (FAILED(fnCreateType(&aOut))) break;
        aOut->SetGUID(MF_MT_MAJOR_TYPE, kMFMediaType_Audio);
        aOut->SetGUID(MF_MT_SUBTYPE, kMFAudioFormat_AAC);
        aOut->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aOut->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        aOut->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        aOut->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 16000);
        if (FAILED(writer->AddStream(aOut, &m_audioStream))) break;

        // Input Audio: PCM 48kHz stereo 16-bit
        if (FAILED(fnCreateType(&aIn))) break;
        aIn->SetGUID(MF_MT_MAJOR_TYPE, kMFMediaType_Audio);
        aIn->SetGUID(MF_MT_SUBTYPE, kMFAudioFormat_PCM);
        aIn->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        aIn->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        aIn->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        aIn->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        aIn->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 192000);
        if (FAILED(writer->SetInputMediaType(m_audioStream, aIn, nullptr))) break;

        if (FAILED(writer->BeginWriting())) break;
        ok = true;
    } while (false);

    if (vOut) vOut->Release();
    if (vIn) vIn->Release();
    if (aOut) aOut->Release();
    if (aIn) aIn->Release();

    if (!ok) {
        if (writer) writer->Release();
        if (auto fnShut = reinterpret_cast<MFShutdownFn>(GetProcAddress(m_mfPlat, "MFShutdown"))) fnShut();
        m_mfStarted = false;
        if (m_comInited) { CoUninitialize(); m_comInited = false; }
        FreeLibrary(m_mfReadWrite); m_mfReadWrite = nullptr;
        FreeLibrary(m_mfPlat); m_mfPlat = nullptr;
        return false;
    }

    m_writer = writer;
    m_width = encW;
    m_height = encH;
    m_startTick = GetTickCount64();
    m_lastVideoPts = -1;
    m_audioSamples48k = 0;
    m_recording.store(true);
    return true;
}

void SessionRecorder::PushVideoFrame(const BYTE* jpegData, size_t len) {
    if (!m_recording.load() || !jpegData || len == 0) return;

    int srcW = 0, srcH = 0;
    HBITMAP srcBmp = ScreenCapture::DecodeJpegToBitmap(jpegData, len, srcW, srcH);
    if (!srcBmp) return;

    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_recording.load() || !m_writer || !m_mfPlat) {
        DeleteObject(srcBmp);
        return;
    }

    auto fnCreateBuf = reinterpret_cast<MFCreateMemoryBufferFn>(GetProcAddress(m_mfPlat, "MFCreateMemoryBuffer"));
    auto fnCreateSample = reinterpret_cast<MFCreateSampleFn>(GetProcAddress(m_mfPlat, "MFCreateSample"));
    if (!fnCreateBuf || !fnCreateSample) {
        DeleteObject(srcBmp);
        return;
    }

    DWORD bufSize = static_cast<DWORD>(m_width * m_height * 4);
    IMFMediaBuffer* pBuf = nullptr;
    if (SUCCEEDED(fnCreateBuf(bufSize, &pBuf)) && pBuf) {
        BYTE* dst = nullptr;
        if (SUCCEEDED(pBuf->Lock(&dst, nullptr, nullptr)) && dst) {
            HDC sdc = GetDC(nullptr);
            HDC memDc = CreateCompatibleDC(sdc);
            HDC srcDc = CreateCompatibleDC(sdc);
            HBITMAP tmpBmp = CreateCompatibleBitmap(sdc, m_width, m_height);
            HGDIOBJ oMem = SelectObject(memDc, tmpBmp);
            HGDIOBJ oSrc = SelectObject(srcDc, srcBmp);

            if (srcW == m_width && srcH == m_height) {
                BitBlt(memDc, 0, 0, m_width, m_height, srcDc, 0, 0, SRCCOPY);
            } else {
                SetStretchBltMode(memDc, HALFTONE);
                StretchBlt(memDc, 0, 0, m_width, m_height, srcDc, 0, 0, srcW, srcH, SRCCOPY);
            }

            BITMAPINFO bmi{};
            bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bmi.bmiHeader.biWidth = m_width;
            bmi.bmiHeader.biHeight = m_height; // bottom-up RGB32
            bmi.bmiHeader.biPlanes = 1;
            bmi.bmiHeader.biBitCount = 32;
            bmi.bmiHeader.biCompression = BI_RGB;
            GetDIBits(memDc, tmpBmp, 0, m_height, dst, &bmi, DIB_RGB_COLORS);

            SelectObject(srcDc, oSrc);
            SelectObject(memDc, oMem);
            DeleteObject(tmpBmp);
            DeleteDC(srcDc);
            DeleteDC(memDc);
            ReleaseDC(nullptr, sdc);

            pBuf->Unlock();
            pBuf->SetCurrentLength(bufSize);

            IMFSample* pSample = nullptr;
            if (SUCCEEDED(fnCreateSample(&pSample)) && pSample) {
                pSample->AddBuffer(pBuf);
                int64_t pts = static_cast<int64_t>((GetTickCount64() - m_startTick) * 10000ULL);
                if (pts <= m_lastVideoPts) pts = m_lastVideoPts + 10000;
                int64_t dur = (m_lastVideoPts >= 0) ? (pts - m_lastVideoPts) : (10000000LL / VIDEO_FPS);
                m_lastVideoPts = pts;
                pSample->SetSampleTime(pts);
                pSample->SetSampleDuration(dur);
                m_writer->WriteSample(m_videoStream, pSample);
                pSample->Release();
            }
        }
        pBuf->Release();
    }
    DeleteObject(srcBmp);
}

void SessionRecorder::PushAudioPcm(const BYTE* pcmData, size_t len) {
    if (!m_recording.load() || !pcmData || len < 4) return;
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_recording.load() || !m_writer || !m_mfPlat) return;

    auto fnCreateBuf = reinterpret_cast<MFCreateMemoryBufferFn>(GetProcAddress(m_mfPlat, "MFCreateMemoryBuffer"));
    auto fnCreateSample = reinterpret_cast<MFCreateSampleFn>(GetProcAddress(m_mfPlat, "MFCreateSample"));
    if (!fnCreateBuf || !fnCreateSample) return;

    // Pad silence if elapsed wall time advanced beyond written audio samples
    ULONGLONG elapsed = GetTickCount64() - m_startTick;
    uint64_t expected48k = (elapsed * 48000ULL) / 1000ULL;
    if (expected48k > m_audioSamples48k + 2400) {
        uint64_t padSamples = expected48k - m_audioSamples48k - 480;
        if (padSamples > 48000 * 5ULL) padSamples = 48000 * 5ULL;
        DWORD padBytes = static_cast<DWORD>(padSamples * 4);
        IMFMediaBuffer* sBuf = nullptr;
        if (SUCCEEDED(fnCreateBuf(padBytes, &sBuf)) && sBuf) {
            BYTE* dst = nullptr;
            if (SUCCEEDED(sBuf->Lock(&dst, nullptr, nullptr)) && dst) {
                memset(dst, 0, padBytes);
                sBuf->Unlock();
                sBuf->SetCurrentLength(padBytes);
                IMFSample* sSamp = nullptr;
                if (SUCCEEDED(fnCreateSample(&sSamp)) && sSamp) {
                    sSamp->AddBuffer(sBuf);
                    sSamp->SetSampleTime(static_cast<LONGLONG>((m_audioSamples48k * 10000000ULL) / 48000ULL));
                    sSamp->SetSampleDuration(static_cast<LONGLONG>((padSamples * 10000000ULL) / 48000ULL));
                    m_writer->WriteSample(m_audioStream, sSamp);
                    sSamp->Release();
                    m_audioSamples48k += padSamples;
                }
            }
            sBuf->Release();
        }
    }

    // Upsample 24kHz stereo 16-bit -> 48kHz stereo 16-bit (2x)
    size_t inSamples = len / 4;
    size_t outSamples = inSamples * 2;
    DWORD outBytes = static_cast<DWORD>(outSamples * 4);
    IMFMediaBuffer* pBuf = nullptr;
    if (SUCCEEDED(fnCreateBuf(outBytes, &pBuf)) && pBuf) {
        BYTE* dst = nullptr;
        if (SUCCEEDED(pBuf->Lock(&dst, nullptr, nullptr)) && dst) {
            const uint32_t* src32 = reinterpret_cast<const uint32_t*>(pcmData);
            uint32_t* dst32 = reinterpret_cast<uint32_t*>(dst);
            for (size_t i = 0; i < inSamples; ++i) {
                dst32[i * 2] = src32[i];
                dst32[i * 2 + 1] = src32[i];
            }
            pBuf->Unlock();
            pBuf->SetCurrentLength(outBytes);

            IMFSample* pSample = nullptr;
            if (SUCCEEDED(fnCreateSample(&pSample)) && pSample) {
                pSample->AddBuffer(pBuf);
                pSample->SetSampleTime(static_cast<LONGLONG>((m_audioSamples48k * 10000000ULL) / 48000ULL));
                pSample->SetSampleDuration(static_cast<LONGLONG>((outSamples * 10000000ULL) / 48000ULL));
                m_writer->WriteSample(m_audioStream, pSample);
                pSample->Release();
                m_audioSamples48k += outSamples;
            }
        }
        pBuf->Release();
    }
}

bool SessionRecorder::Stop(std::wstring& outFilePath) {
    outFilePath.clear();
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_recording.exchange(false)) return false;

    if (m_writer) {
        m_writer->Finalize();
        m_writer->Release();
        m_writer = nullptr;
    }
    if (m_mfStarted && m_mfPlat) {
        if (auto fnShut = reinterpret_cast<MFShutdownFn>(GetProcAddress(m_mfPlat, "MFShutdown"))) {
            fnShut();
        }
        m_mfStarted = false;
    }
    if (m_comInited) {
        CoUninitialize();
        m_comInited = false;
    }
    if (m_mfReadWrite) {
        FreeLibrary(m_mfReadWrite);
        m_mfReadWrite = nullptr;
    }
    if (m_mfPlat) {
        FreeLibrary(m_mfPlat);
        m_mfPlat = nullptr;
    }
    outFilePath = m_filePath;
    return !outFilePath.empty();
}
