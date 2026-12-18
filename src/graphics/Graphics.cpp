#include "graphics/Graphics.h"

#include <array>

#include "core/Log.h"

namespace astra {

void Graphics::Initialize(HWND window, std::uint32_t width, std::uint32_t height, bool useWarp) {
    if (!window || width == 0 || height == 0) {
        throw std::runtime_error("Graphics requires a visible, non-zero-sized window");
    }

    DXGI_SWAP_CHAIN_DESC swapChainDescription{};
    swapChainDescription.BufferDesc.Width = width;
    swapChainDescription.BufferDesc.Height = height;
    swapChainDescription.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    swapChainDescription.BufferDesc.RefreshRate.Numerator = 60;
    swapChainDescription.BufferDesc.RefreshRate.Denominator = 1;
    swapChainDescription.SampleDesc.Count = 1;
    swapChainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDescription.BufferCount = 2;
    swapChainDescription.OutputWindow = window;
    swapChainDescription.Windowed = TRUE;
    swapChainDescription.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    swapChainDescription.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

    const D3D_FEATURE_LEVEL requestedLevels[] = {D3D_FEATURE_LEVEL_11_0};
    m_width = width;
    m_height = height;

    auto create = [&](D3D_DRIVER_TYPE driverType, bool debug, HRESULT& result) {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        if (debug) flags |= D3D11_CREATE_DEVICE_DEBUG;
        m_swapChain.Reset();
        m_device.Reset();
        m_context.Reset();
        result = D3D11CreateDeviceAndSwapChain(
            nullptr,
            driverType,
            nullptr,
            flags,
            requestedLevels,
            1,
            D3D11_SDK_VERSION,
            &swapChainDescription,
            m_swapChain.Put(),
            m_device.Put(),
            &m_featureLevel,
            m_context.Put());
    };

    HRESULT result = E_FAIL;
    if (useWarp) {
        create(D3D_DRIVER_TYPE_WARP, false, result);
    } else {
#ifdef _DEBUG
        create(D3D_DRIVER_TYPE_HARDWARE, true, result);
        if (FAILED(result)) {
            Log::Warn("DirectX debug layer is unavailable; retrying without it");
        }
#endif
        if (FAILED(result)) {
            create(D3D_DRIVER_TYPE_HARDWARE, false, result);
        }
        if (FAILED(result)) {
            Log::Warn("Hardware D3D11 device creation failed; trying WARP");
            create(D3D_DRIVER_TYPE_WARP, false, result);
        }
    }
    ThrowIfFailed(result, "D3D11CreateDeviceAndSwapChain");

    ComPtr<IDXGIDevice1> dxgiDevice;
    const HRESULT latencyInterface = m_device->QueryInterface(
        IID_IDXGIDevice1, reinterpret_cast<void**>(dxgiDevice.Put()));
    if (SUCCEEDED(latencyInterface)) {
        dxgiDevice->SetMaximumFrameLatency(1);
    } else {
        Log::Warn("IDXGIDevice1 is unavailable; using the default frame latency");
    }

    CreateBackBuffer();
    Log::Info("DirectX 11 device initialized at feature level 11_0 (" +
        std::to_string(width) + "x" + std::to_string(height) + ")");
}

void Graphics::CreateBackBuffer() {
    m_backBuffer.Reset();
    ComPtr<ID3D11Texture2D> backBuffer;
    ThrowIfFailed(
        m_swapChain->GetBuffer(0, IID_ID3D11Texture2D, reinterpret_cast<void**>(backBuffer.Put())),
        "IDXGISwapChain::GetBuffer");
    ThrowIfFailed(
        m_device->CreateRenderTargetView(backBuffer.Get(), nullptr, m_backBuffer.Put()),
        "ID3D11Device::CreateRenderTargetView(back buffer)");
}

void Graphics::Resize(std::uint32_t width, std::uint32_t height) {
    if (!m_swapChain || width == 0 || height == 0 || (width == m_width && height == m_height)) {
        return;
    }

    m_context->OMSetRenderTargets(0, nullptr, nullptr);
    m_backBuffer.Reset();
    ThrowIfFailed(
        m_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0),
        "IDXGISwapChain::ResizeBuffers");
    m_width = width;
    m_height = height;
    CreateBackBuffer();
}

void Graphics::Present(bool verticalSync) {
    if (m_swapChain) {
        m_swapChain->Present(verticalSync ? 1 : 0, 0);
    }
}

} // namespace astra
