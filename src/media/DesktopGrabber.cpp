#include "DesktopGrabber.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <cstring>

namespace {
template <class T> void Release(T*& p) { if (p) { p->Release(); p = nullptr; } }
using CreateFactoryFn = HRESULT(WINAPI*)(REFIID, void**);
}

DesktopGrabber::~DesktopGrabber() { CloseDuplication(); }

void DesktopGrabber::CloseDuplication() {
    Release(m_staging);
    Release(m_dup);
    Release(m_context);
    Release(m_device);
    m_haveImage = false;
}

bool DesktopGrabber::OpenDuplication() {
    static HMODULE dxgi = LoadLibraryW(L"dxgi.dll");
    static HMODULE d3d = LoadLibraryW(L"d3d11.dll");
    if (!dxgi || !d3d) return false;
    auto createFactory = reinterpret_cast<CreateFactoryFn>(reinterpret_cast<void*>(GetProcAddress(dxgi, "CreateDXGIFactory1")));
    auto createDevice = reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(reinterpret_cast<void*>(GetProcAddress(d3d, "D3D11CreateDevice")));
    IDXGIFactory1* factory = nullptr;
    if (!createFactory || !createDevice || FAILED(createFactory(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return false;

    IDXGIAdapter1* adapter = nullptr;
    for (UINT a = 0; !m_dup && factory->EnumAdapters1(a, &adapter) == S_OK; ++a) {
        IDXGIOutput* output = nullptr;
        for (UINT o = 0; !m_dup && adapter->EnumOutputs(o, &output) == S_OK; ++o) {
            DXGI_OUTPUT_DESC desc{};
            IDXGIOutput1* output1 = nullptr;
            const bool primary = SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop &&
                                 desc.DesktopCoordinates.left == 0 && desc.DesktopCoordinates.top == 0 &&
                                 (desc.Rotation == DXGI_MODE_ROTATION_IDENTITY || desc.Rotation == DXGI_MODE_ROTATION_UNSPECIFIED);
            if (primary && SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput1), reinterpret_cast<void**>(&output1))) &&
                SUCCEEDED(createDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                       nullptr, 0, D3D11_SDK_VERSION, &m_device, nullptr, &m_context))) {
                output1->DuplicateOutput(m_device, &m_dup);
            }
            Release(output1);
            Release(output);
        }
        Release(adapter);
    }
    Release(factory);
    if (!m_dup) CloseDuplication();
    return m_dup != nullptr;
}

DesktopGrabber::Result DesktopGrabber::GrabDxgi() {
    DXGI_OUTDUPL_FRAME_INFO info{};
    IDXGIResource* resource = nullptr;
    HRESULT hr = m_dup->AcquireNextFrame(m_haveImage ? 0 : 100, &info, &resource);
    if (hr == DXGI_ERROR_WAIT_TIMEOUT) return m_haveImage ? Result::Unchanged : Result::Failed;
    if (FAILED(hr)) { CloseDuplication(); return Result::Failed; }    // resolution change, UAC, ...

    Result result = Result::Unchanged;
    ID3D11Texture2D* texture = nullptr;
    // LastPresentTime 0: only the pointer moved
    if ((info.LastPresentTime.QuadPart != 0 || !m_haveImage) &&
        SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture)))) {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (m_staging) {
            D3D11_TEXTURE2D_DESC old{};
            m_staging->GetDesc(&old);
            if (old.Width != desc.Width || old.Height != desc.Height) Release(m_staging);
        }
        if (!m_staging) {
            D3D11_TEXTURE2D_DESC cpu = desc;
            cpu.Usage = D3D11_USAGE_STAGING;
            cpu.BindFlags = 0;
            cpu.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            cpu.MiscFlags = 0;
            cpu.MipLevels = 1;
            cpu.ArraySize = 1;
            m_device->CreateTexture2D(&cpu, nullptr, &m_staging);
        }
        D3D11_MAPPED_SUBRESOURCE map{};
        if (m_staging && desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM) {
            m_context->CopyResource(m_staging, texture);
            if (SUCCEEDED(m_context->Map(m_staging, 0, D3D11_MAP_READ, 0, &map))) {
                m_width = static_cast<int>(desc.Width);
                m_height = static_cast<int>(desc.Height);
                m_pixels.resize(static_cast<size_t>(m_width) * m_height);
                for (int y = 0; y < m_height; ++y) {
                    memcpy(&m_pixels[static_cast<size_t>(y) * m_width],
                           static_cast<const BYTE*>(map.pData) + static_cast<size_t>(y) * map.RowPitch,
                           static_cast<size_t>(m_width) * 4);
                }
                m_context->Unmap(m_staging, 0);
                m_haveImage = true;
                result = Result::Changed;
            }
        }
    }
    Release(texture);
    Release(resource);
    m_dup->ReleaseFrame();
    return m_haveImage ? result : Result::Failed;
}

DesktopGrabber::Result DesktopGrabber::GrabGdi() {
    const int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    if (w <= 0 || h <= 0) return Result::Failed;
    HDC screen = GetDC(nullptr);
    if (!screen) return Result::Failed;
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    Result result = Result::Failed;
    if (mem && dib) {
        HGDIOBJ old = SelectObject(mem, dib);
        if (BitBlt(mem, 0, 0, w, h, screen, 0, 0, SRCCOPY)) {
            GdiFlush();
            const size_t count = static_cast<size_t>(w) * h;
            if (w == m_width && h == m_height && m_pixels.size() == count && memcmp(m_pixels.data(), bits, count * 4) == 0) {
                result = Result::Unchanged;
            } else {
                m_pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + count);
                m_width = w;
                m_height = h;
                result = Result::Changed;
            }
        }
        SelectObject(mem, old);
    }
    if (dib) DeleteObject(dib);
    if (mem) DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return result;
}

DesktopGrabber::Result DesktopGrabber::Grab() {
    if (!m_dup && GetTickCount64() >= m_retryAt) {
        m_retryAt = GetTickCount64() + 3000;
        OpenDuplication();
    }
    if (m_dup) {
        const Result r = GrabDxgi();
        if (r != Result::Failed) return r;
    }
    return GrabGdi();
}
