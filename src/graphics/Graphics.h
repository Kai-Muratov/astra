#pragma once

#include <cstdint>

#include <windows.h>

#include "graphics/D3D.h"

namespace astra {

class Graphics {
public:
    Graphics() = default;
    ~Graphics() = default;

    Graphics(const Graphics&) = delete;
    Graphics& operator=(const Graphics&) = delete;

    void Initialize(HWND window, std::uint32_t width, std::uint32_t height, bool useWarp = false);
    void Resize(std::uint32_t width, std::uint32_t height);
    void Present(bool verticalSync = true);

    ID3D11Device* Device() const { return m_device.Get(); }
    ID3D11DeviceContext* Context() const { return m_context.Get(); }
    IDXGISwapChain* SwapChain() const { return m_swapChain.Get(); }
    ID3D11RenderTargetView* BackBuffer() const { return m_backBuffer.Get(); }
    D3D_FEATURE_LEVEL FeatureLevel() const { return m_featureLevel; }
    std::uint32_t Width() const { return m_width; }
    std::uint32_t Height() const { return m_height; }

private:
    void CreateBackBuffer();

    ComPtr<ID3D11Device> m_device;
    ComPtr<ID3D11DeviceContext> m_context;
    ComPtr<IDXGISwapChain> m_swapChain;
    ComPtr<ID3D11RenderTargetView> m_backBuffer;
    D3D_FEATURE_LEVEL m_featureLevel = D3D_FEATURE_LEVEL_11_0;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
};

} // namespace astra
