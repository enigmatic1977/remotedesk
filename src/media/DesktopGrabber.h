#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>

// Primary screen as 32 bpp top-down pixels. Uses DXGI Desktop Duplication (the GPU reports when
// something changed) and falls back to GDI where that is unavailable (RDP, old drivers, rotation).
class DesktopGrabber {
public:
    enum class Result { Changed, Unchanged, Failed };
    ~DesktopGrabber();
    Result Grab();
    const uint32_t* Pixels() const { return m_pixels.data(); }
    int Width() const { return m_width; }
    int Height() const { return m_height; }
    bool UsingDxgi() const { return m_dup != nullptr; }

private:
    bool OpenDuplication();
    void CloseDuplication();
    Result GrabDxgi();
    Result GrabGdi();
    struct ID3D11Device* m_device = nullptr;
    struct ID3D11DeviceContext* m_context = nullptr;
    struct IDXGIOutputDuplication* m_dup = nullptr;
    struct ID3D11Texture2D* m_staging = nullptr;
    std::vector<uint32_t> m_pixels;
    int m_width = 0, m_height = 0;
    bool m_haveImage = false;
    ULONGLONG m_retryAt = 0;
};
