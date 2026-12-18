#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "core/Math.h"
#include "graphics/D3D.h"
#include "graphics/GpuMemory.h"
#include "graphics/Graphics.h"

namespace astra {

class Texture {
public:
    Texture() = default;
    ~Texture() = default;

    Texture(const Texture&) = delete;
    Texture& operator=(const Texture&) = delete;

    bool LoadFromFile(Graphics& graphics, const std::filesystem::path& path, bool srgb);
    bool LoadFromMemory(Graphics& graphics, const void* data, std::size_t size, bool srgb);
    void CreateRGBA(Graphics& graphics, std::uint32_t width, std::uint32_t height,
        const void* rgbaPixels, bool srgb, bool generateMips);
    void CreateSolid(Graphics& graphics, const Vec4& color, bool srgb = false);
    void TrackMemory(const std::shared_ptr<GpuMemoryTracker>& tracker);

    ID3D11ShaderResourceView* View() const { return m_view.Get(); }
    ID3D11Texture2D* Resource() const { return m_texture.Get(); }
    std::uint32_t Width() const { return m_width; }
    std::uint32_t Height() const { return m_height; }
    std::uint32_t MipLevels() const { return m_mipLevels; }
    DXGI_FORMAT Format() const { return m_format; }
    std::uint64_t MemoryBytes() const { return m_memoryBytes; }

private:
    bool LoadDDS(Graphics& graphics, const std::filesystem::path& path, bool srgb);

    ComPtr<ID3D11Texture2D> m_texture;
    ComPtr<ID3D11ShaderResourceView> m_view;
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    std::uint32_t m_mipLevels = 0;
    DXGI_FORMAT m_format = DXGI_FORMAT_UNKNOWN;
    std::uint64_t m_memoryBytes = 0;
    std::unique_ptr<GpuMemoryAllocation> m_memoryAllocation;
};

} // namespace astra
