#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

// Media Foundation H.264 in low latency mode (the codecs that ship with Windows).
// Both classes must be used from one thread each.
class H264Encoder {
public:
    ~H264Encoder() { Close(); }
    bool Open(int width, int height, int fps, int bitrate);
    void Close();
    void SetBitrate(int bitrate);
    // nv12 holds width*height*3/2 bytes; frames receives 0 or more encoded access units
    bool Encode(const uint8_t* nv12, bool keyFrame, std::vector<std::vector<BYTE>>& frames);
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    static bool IsKeyFrame(const std::vector<BYTE>& annexB);

private:
    struct IMFTransform* m_mft = nullptr;
    struct ICodecAPI* m_api = nullptr;
    int m_width = 0, m_height = 0, m_fps = 30, m_bitrate = 0;
    long long m_time = 0;
    std::vector<BYTE> m_header;     // SPS / PPS, put in front of key frames that lack them
};

class H264Decoder {
public:
    ~H264Decoder() { Close(); }
    static bool Available();
    void Close();
    // Returns true when a picture came out; Picture() then holds width*height BGRA pixels
    bool Decode(const uint8_t* data, size_t size, int width, int height, bool convert);
    const uint32_t* Picture() const { return m_bgra.data(); }

private:
    bool Open(int width, int height);
    bool SelectOutputType();
    struct IMFTransform* m_mft = nullptr;
    int m_width = 0, m_height = 0, m_stride = 0, m_lines = 0;
    long long m_time = 0;
    std::vector<uint32_t> m_bgra;
};
