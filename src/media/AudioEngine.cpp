#include "AudioEngine.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <algorithm>
#include <cstring>

namespace {
constexpr GUID kSubFormatFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

int16_t FloatToInt16(float v) {
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return static_cast<int16_t>(v * 32767.0f);
}
} // namespace

AudioEngine::~AudioEngine() {
    StopCapture();
    StopPlayback();
}

void AudioEngine::StartCapture(PcmCallback cb) {
    if (m_capturing.exchange(true)) return;
    m_capCb = std::move(cb);
    m_capThread = std::thread(&AudioEngine::CaptureLoop, this);
}

void AudioEngine::StopCapture() {
    if (!m_capturing.exchange(false)) return;
    if (m_capThread.joinable()) m_capThread.join();
    m_capCb = nullptr;
}

void AudioEngine::CaptureLoop() {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IMMDeviceEnumerator* pEnum = nullptr;
    IMMDevice* pDev = nullptr;
    IAudioClient* pClient = nullptr;
    IAudioCaptureClient* pCap = nullptr;
    WAVEFORMATEX* pwfx = nullptr;

    do {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&pEnum)))) break;
        if (FAILED(pEnum->GetDefaultAudioEndpoint(eRender, eConsole, &pDev))) break;
        if (FAILED(pDev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&pClient)))) break;
        if (FAILED(pClient->GetMixFormat(&pwfx)) || !pwfx) break;

        if (FAILED(pClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
            400000 /* 40ms */, 0, pwfx, nullptr))) break;
        if (FAILED(pClient->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&pCap)))) break;
        if (FAILED(pClient->Start())) break;

        bool isFloat = (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
        if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(pwfx);
            isFloat = (IsEqualGUID(ext->SubFormat, kSubFormatFloat) != 0);
        }
        int srcRate = static_cast<int>(pwfx->nSamplesPerSec);
        int srcCh = static_cast<int>(pwfx->nChannels);
        int srcBits = static_cast<int>(pwfx->wBitsPerSample);

        std::vector<BYTE> outAccum;
        outAccum.reserve(CHUNK_BYTES * 4);
        double phase = 0.0;
        double step = static_cast<double>(srcRate) / static_cast<double>(SAMPLE_RATE);

        while (m_capturing.load()) {
            UINT32 packetFrames = 0;
            if (FAILED(pCap->GetNextPacketSize(&packetFrames))) break;
            if (packetFrames == 0) {
                Sleep(5);
                continue;
            }

            BYTE* pData = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            if (FAILED(pCap->GetBuffer(&pData, &numFrames, &flags, nullptr, nullptr))) break;

            if (numFrames > 0 && !(flags & AUDCLNT_BUFFERFLAGS_SILENT) && pData && srcCh > 0) {
                while (phase < static_cast<double>(numFrames)) {
                    UINT32 idx = static_cast<UINT32>(phase);
                    int16_t l = 0, r = 0;
                    if (isFloat && srcBits == 32) {
                        const float* f = reinterpret_cast<const float*>(pData) + idx * srcCh;
                        l = FloatToInt16(f[0]);
                        r = (srcCh >= 2) ? FloatToInt16(f[1]) : l;
                    } else if (!isFloat && srcBits == 16) {
                        const int16_t* s = reinterpret_cast<const int16_t*>(pData) + idx * srcCh;
                        l = s[0];
                        r = (srcCh >= 2) ? s[1] : l;
                    }
                    outAccum.push_back(static_cast<BYTE>(l & 0xFF));
                    outAccum.push_back(static_cast<BYTE>((l >> 8) & 0xFF));
                    outAccum.push_back(static_cast<BYTE>(r & 0xFF));
                    outAccum.push_back(static_cast<BYTE>((r >> 8) & 0xFF));
                    phase += step;
                }
                phase -= static_cast<double>(numFrames);

                while (outAccum.size() >= CHUNK_BYTES) {
                    if (m_capCb) m_capCb(outAccum.data(), CHUNK_BYTES);
                    outAccum.erase(outAccum.begin(), outAccum.begin() + CHUNK_BYTES);
                }
            } else {
                phase = 0.0;
            }

            pCap->ReleaseBuffer(numFrames);
        }

        pClient->Stop();
    } while (false);

    if (pwfx) CoTaskMemFree(pwfx);
    if (pCap) pCap->Release();
    if (pClient) pClient->Release();
    if (pDev) pDev->Release();
    if (pEnum) pEnum->Release();
    if (SUCCEEDED(hrCom)) CoUninitialize();
}

void AudioEngine::StartPlayback() {
    std::lock_guard<std::mutex> lock(m_playMutex);
    if (m_waveOut) return;

    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = CHANNELS;
    wfx.nSamplesPerSec = SAMPLE_RATE;
    wfx.wBitsPerSample = BITS_PER_SAMPLE;
    wfx.nBlockAlign = (CHANNELS * BITS_PER_SAMPLE) / 8;
    wfx.nAvgBytesPerSec = SAMPLE_RATE * wfx.nBlockAlign;

    if (waveOutOpen(&m_waveOut, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        m_waveOut = nullptr;
    }
}

void AudioEngine::PushPlaybackPcm(const BYTE* data, size_t len) {
    if (!data || len == 0) return;
    std::lock_guard<std::mutex> lock(m_playMutex);
    if (!m_waveOut) return;

    int freeIdx = -1;
    for (int i = 0; i < POOL_SIZE; ++i) {
        if (m_slots[i].inUse && (m_slots[i].hdr.dwFlags & WHDR_DONE)) {
            waveOutUnprepareHeader(m_waveOut, &m_slots[i].hdr, sizeof(WAVEHDR));
            m_slots[i].inUse = false;
        }
        if (!m_slots[i].inUse && freeIdx < 0) {
            freeIdx = i;
        }
    }
    if (freeIdx < 0) return; // drop packet if playback queue is full to avoid latency buildup

    WaveSlot& slot = m_slots[freeIdx];
    slot.buf.assign(data, data + len);
    memset(&slot.hdr, 0, sizeof(WAVEHDR));
    slot.hdr.lpData = reinterpret_cast<LPSTR>(slot.buf.data());
    slot.hdr.dwBufferLength = static_cast<DWORD>(slot.buf.size());

    if (waveOutPrepareHeader(m_waveOut, &slot.hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
        slot.inUse = true;
        if (waveOutWrite(m_waveOut, &slot.hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            waveOutUnprepareHeader(m_waveOut, &slot.hdr, sizeof(WAVEHDR));
            slot.inUse = false;
        }
    }
}

void AudioEngine::StopPlayback() {
    std::lock_guard<std::mutex> lock(m_playMutex);
    if (!m_waveOut) return;
    waveOutReset(m_waveOut);
    for (int i = 0; i < POOL_SIZE; ++i) {
        if (m_slots[i].inUse) {
            waveOutUnprepareHeader(m_waveOut, &m_slots[i].hdr, sizeof(WAVEHDR));
            m_slots[i].inUse = false;
        }
        m_slots[i].buf.clear();
    }
    waveOutClose(m_waveOut);
    m_waveOut = nullptr;
}
