#include "H264Codec.h"
#include "ColorConvert.h"
#include <objbase.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <strmif.h>
#include <codecapi.h>
#include <cstring>

namespace {
const GUID kEncoderClsid = { 0x6CA50344, 0x051A, 0x4DED, { 0x97, 0x79, 0xA4, 0x33, 0x05, 0x16, 0x5E, 0x35 } };
const GUID kDecoderClsid = { 0x62CE7E72, 0x4C71, 0x4D20, { 0xB1, 0x5D, 0x45, 0x28, 0x31, 0xA8, 0x7D, 0x9D } };
const GUID kCodecApiIid = { 0x901DB4C7, 0x31CE, 0x41A2, { 0x85, 0xDC, 0x8F, 0xA0, 0xBF, 0x41, 0xB8, 0xDA } };
const GUID kLowLatency = { STATIC_CODECAPI_AVLowLatencyMode };
const GUID kRateMode = { STATIC_CODECAPI_AVEncCommonRateControlMode };
const GUID kMeanBitrate = { STATIC_CODECAPI_AVEncCommonMeanBitRate };
const GUID kForceKey = { STATIC_CODECAPI_AVEncVideoForceKeyFrame };
const GUID kGop = { STATIC_CODECAPI_AVEncMPVGOPSize };

template <class T> void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Platform {
    decltype(&MFStartup) startup = nullptr;
    decltype(&MFCreateMediaType) type = nullptr;
    decltype(&MFCreateSample) sample = nullptr;
    decltype(&MFCreateMemoryBuffer) buffer = nullptr;
    bool ok = false;
    Platform() {
        HMODULE m = LoadLibraryW(L"mfplat.dll");     // missing on Windows "N" editions
        if (!m) return;
        auto get = [m](const char* n) { return reinterpret_cast<void*>(GetProcAddress(m, n)); };
        startup = reinterpret_cast<decltype(startup)>(get("MFStartup"));
        type = reinterpret_cast<decltype(type)>(get("MFCreateMediaType"));
        sample = reinterpret_cast<decltype(sample)>(get("MFCreateSample"));
        buffer = reinterpret_cast<decltype(buffer)>(get("MFCreateMemoryBuffer"));
        ok = startup && type && sample && buffer && SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE));
    }
};

const Platform& Mf() {
    static Platform p;
    return p;
}

// apartment: single threaded on the UI thread (file dialogs depend on it), multi threaded on workers
IMFTransform* Create(const GUID& clsid, DWORD apartment) {
    CoInitializeEx(nullptr, apartment);     // "changed mode" just means COM is already set up
    if (!Mf().ok) return nullptr;
    IMFTransform* mft = nullptr;
    CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IMFTransform), reinterpret_cast<void**>(&mft));
    return mft;
}

IMFMediaType* VideoType(const GUID& subtype, int width, int height, int fps) {
    IMFMediaType* t = nullptr;
    if (FAILED(Mf().type(&t))) return nullptr;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, subtype);
    t->SetUINT64(MF_MT_FRAME_SIZE, (static_cast<UINT64>(width) << 32) | static_cast<UINT32>(height));
    t->SetUINT64(MF_MT_FRAME_RATE, (static_cast<UINT64>(fps) << 32) | 1);
    t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    return t;
}

IMFSample* Sample(const uint8_t* data, DWORD size, DWORD capacity) {
    IMFSample* s = nullptr;
    IMFMediaBuffer* b = nullptr;
    if (FAILED(Mf().sample(&s)) || FAILED(Mf().buffer(capacity, &b))) { Release(s); return nullptr; }
    BYTE* p = nullptr;
    if (data && SUCCEEDED(b->Lock(&p, nullptr, nullptr))) {
        memcpy(p, data, size);
        b->Unlock();
        b->SetCurrentLength(size);
    }
    s->AddBuffer(b);
    b->Release();
    return s;
}

void SetValue(ICodecAPI* api, const GUID& key, ULONG value, bool boolean = false) {
    if (!api) return;
    VARIANT v{};
    if (boolean) { v.vt = VT_BOOL; v.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE; }
    else { v.vt = VT_UI4; v.ulVal = value; }
    api->SetValue(&key, &v);
}

// Pulls one output sample; returns S_OK, MF_E_TRANSFORM_NEED_MORE_INPUT, ...
HRESULT Pull(IMFTransform* mft, IMFSample*& out) {
    out = nullptr;
    MFT_OUTPUT_STREAM_INFO info{};
    HRESULT hr = mft->GetOutputStreamInfo(0, &info);
    if (FAILED(hr)) return hr;
    MFT_OUTPUT_DATA_BUFFER data{};
    const bool ownSample = !(info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES));
    if (ownSample) data.pSample = Sample(nullptr, 0, info.cbSize ? info.cbSize : 4 * 1024 * 1024);
    DWORD status = 0;
    hr = mft->ProcessOutput(0, 1, &data, &status);
    Release(data.pEvents);
    if (hr == S_OK) out = data.pSample;
    else Release(data.pSample);
    return hr;
}

bool Bytes(IMFSample* s, std::vector<BYTE>& out) {
    IMFMediaBuffer* b = nullptr;
    if (FAILED(s->ConvertToContiguousBuffer(&b))) return false;
    BYTE* p = nullptr;
    DWORD len = 0;
    const bool ok = SUCCEEDED(b->Lock(&p, nullptr, &len));
    if (ok) { out.assign(p, p + len); b->Unlock(); }
    b->Release();
    return ok;
}

// NAL unit types present in an Annex B stream, as a bit mask
uint32_t NalTypes(const std::vector<BYTE>& d) {
    uint32_t mask = 0;
    for (size_t i = 0; i + 3 < d.size(); ++i) {
        if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1) { mask |= 1u << (d[i + 3] & 31); i += 2; }
    }
    return mask;
}
} // namespace

bool H264Encoder::IsKeyFrame(const std::vector<BYTE>& d) { return (NalTypes(d) & (1u << 5)) != 0; }

void H264Encoder::Close() {
    Release(m_api);
    Release(m_mft);
    m_header.clear();
    m_width = m_height = 0;
}

bool H264Encoder::Open(int width, int height, int fps, int bitrate) {
    Close();
    m_mft = Create(kEncoderClsid, COINIT_MULTITHREADED);
    if (!m_mft) return false;
    m_mft->QueryInterface(kCodecApiIid, reinterpret_cast<void**>(&m_api));
    SetValue(m_api, kRateMode, 0 /* constant bitrate */);
    SetValue(m_api, kMeanBitrate, static_cast<ULONG>(bitrate));
    SetValue(m_api, kLowLatency, 1, true);
    SetValue(m_api, kGop, static_cast<ULONG>(fps * 600));   // key frames only on request

    IMFMediaType* out = VideoType(MFVideoFormat_H264, width, height, fps);
    IMFMediaType* in = VideoType(MFVideoFormat_NV12, width, height, fps);
    bool ok = out && in;
    if (ok) {
        out->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(bitrate));
        out->SetUINT32(MF_MT_MPEG2_PROFILE, 77 /* main */);
        ok = SUCCEEDED(m_mft->SetOutputType(0, out, 0)) && SUCCEEDED(m_mft->SetInputType(0, in, 0));
    }
    Release(out);
    Release(in);
    if (!ok) { Close(); return false; }
    m_mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    m_width = width;
    m_height = height;
    m_fps = fps;
    m_bitrate = bitrate;
    return true;
}

void H264Encoder::SetBitrate(int bitrate) {
    if (bitrate == m_bitrate) return;
    m_bitrate = bitrate;
    SetValue(m_api, kMeanBitrate, static_cast<ULONG>(bitrate));
}

bool H264Encoder::Encode(const uint8_t* nv12, bool keyFrame, std::vector<std::vector<BYTE>>& frames) {
    if (!m_mft) return false;
    if (keyFrame) SetValue(m_api, kForceKey, 1);
    const DWORD size = static_cast<DWORD>(m_width) * m_height * 3 / 2;
    IMFSample* in = Sample(nv12, size, size);
    if (!in) return false;
    const long long duration = 10000000LL / m_fps;
    in->SetSampleTime(m_time);
    in->SetSampleDuration(duration);
    m_time += duration;
    const HRESULT hr = m_mft->ProcessInput(0, in, 0);
    in->Release();
    if (FAILED(hr)) return false;

    for (;;) {
        IMFSample* out = nullptr;
        const HRESULT r = Pull(m_mft, out);
        if (r == MF_E_TRANSFORM_NEED_MORE_INPUT) return true;
        if (r != S_OK || !out) { Release(out); return false; }
        std::vector<BYTE> data;
        const bool ok = Bytes(out, data);
        out->Release();
        if (!ok) return false;
        if (IsKeyFrame(data) && !(NalTypes(data) & (1u << 7))) {
            if (m_header.empty()) {
                IMFMediaType* type = nullptr;
                UINT32 len = 0;
                if (SUCCEEDED(m_mft->GetOutputCurrentType(0, &type)) && SUCCEEDED(type->GetBlobSize(MF_MT_MPEG_SEQUENCE_HEADER, &len))) {
                    m_header.resize(len);
                    type->GetBlob(MF_MT_MPEG_SEQUENCE_HEADER, m_header.data(), len, nullptr);
                }
                Release(type);
            }
            data.insert(data.begin(), m_header.begin(), m_header.end());
        }
        frames.push_back(std::move(data));
    }
}

bool H264Decoder::Available() {
    static const bool available = [] {
        IMFTransform* t = Create(kDecoderClsid, COINIT_MULTITHREADED);
        const bool ok = t != nullptr;
        Release(t);
        return ok;
    }();
    return available;
}

void H264Decoder::Close() {
    Release(m_mft);
    m_width = m_height = 0;
}

bool H264Decoder::SelectOutputType() {
    IMFMediaType* t = nullptr;
    for (DWORD i = 0; SUCCEEDED(m_mft->GetOutputAvailableType(0, i, &t)); ++i) {
        GUID sub{};
        t->GetGUID(MF_MT_SUBTYPE, &sub);
        if (sub == MFVideoFormat_NV12 && SUCCEEDED(m_mft->SetOutputType(0, t, 0))) {
            UINT64 size = 0;
            UINT32 stride = 0;
            t->GetUINT64(MF_MT_FRAME_SIZE, &size);
            m_lines = static_cast<int>(size & 0xFFFFFFFFu);    // may be padded to a multiple of 16
            m_stride = SUCCEEDED(t->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? static_cast<int>(stride)
                                                                             : static_cast<int>(size >> 32);
            t->Release();
            return true;
        }
        Release(t);
    }
    return false;
}

bool H264Decoder::Open(int width, int height) {
    Close();
    m_mft = Create(kDecoderClsid, COINIT_APARTMENTTHREADED);
    if (!m_mft) return false;
    ICodecAPI* api = nullptr;
    if (SUCCEEDED(m_mft->QueryInterface(kCodecApiIid, reinterpret_cast<void**>(&api)))) {
        SetValue(api, kLowLatency, 1, true);
        api->Release();
    }
    IMFAttributes* attributes = nullptr;
    if (SUCCEEDED(m_mft->GetAttributes(&attributes))) {
        attributes->SetUINT32(kLowLatency, 1);
        attributes->Release();
    }
    IMFMediaType* in = VideoType(MFVideoFormat_H264, width, height, 30);
    const bool ok = in && SUCCEEDED(m_mft->SetInputType(0, in, 0)) && SelectOutputType();
    Release(in);
    if (!ok) { Close(); return false; }
    m_mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    m_width = width;
    m_height = height;
    return true;
}

bool H264Decoder::Decode(const uint8_t* data, size_t size, int width, int height, bool convert) {
    if ((!m_mft || width != m_width || height != m_height) && !Open(width, height)) return false;
    IMFSample* in = Sample(data, static_cast<DWORD>(size), static_cast<DWORD>(size));
    if (!in) return false;
    in->SetSampleTime(m_time);
    m_time += 333333;
    const HRESULT hr = m_mft->ProcessInput(0, in, 0);
    in->Release();
    if (FAILED(hr)) return false;

    bool picture = false;
    for (int guard = 0; guard < 8; ++guard) {
        IMFSample* out = nullptr;
        const HRESULT r = Pull(m_mft, out);
        if (r == MF_E_TRANSFORM_STREAM_CHANGE) {
            if (!SelectOutputType()) break;
            continue;
        }
        if (r != S_OK || !out) { Release(out); break; }
        std::vector<BYTE> nv12;
        if (convert && m_stride >= width && m_lines >= height && Bytes(out, nv12) &&
            nv12.size() >= static_cast<size_t>(m_stride) * m_lines * 3 / 2) {
            m_bgra.resize(static_cast<size_t>(width) * height);
            ColorConvert::Nv12ToBgra(nv12.data(), m_stride, m_lines, width, height, m_bgra.data());
            picture = true;
        } else if (!convert) {
            picture = true;
        }
        out->Release();
    }
    return picture;
}
