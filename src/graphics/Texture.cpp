#include "graphics/Texture.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <vector>

#include "core/Log.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include "stb/stb_image.h"

namespace astra {
namespace {

#pragma pack(push, 1)
struct DDSPixelFormat {
    std::uint32_t Size;
    std::uint32_t Flags;
    std::uint32_t FourCC;
    std::uint32_t RGBBitCount;
    std::uint32_t RBitMask;
    std::uint32_t GBitMask;
    std::uint32_t BBitMask;
    std::uint32_t ABitMask;
};

struct DDSHeader {
    std::uint32_t Size;
    std::uint32_t Flags;
    std::uint32_t Height;
    std::uint32_t Width;
    std::uint32_t PitchOrLinearSize;
    std::uint32_t Depth;
    std::uint32_t MipMapCount;
    std::uint32_t Reserved1[11];
    DDSPixelFormat PixelFormat;
    std::uint32_t Caps1;
    std::uint32_t Caps2;
    std::uint32_t Caps3;
    std::uint32_t Caps4;
    std::uint32_t Reserved2;
};

struct DDSHeaderDXT10 {
    std::uint32_t DxgiFormat;
    std::uint32_t ResourceDimension;
    std::uint32_t MiscFlag;
    std::uint32_t ArraySize;
    std::uint32_t MiscFlags2;
};
#pragma pack(pop)

static_assert(sizeof(DDSPixelFormat) == 32, "Invalid DDS pixel format size");
static_assert(sizeof(DDSHeader) == 124, "Invalid DDS header size");
static_assert(sizeof(DDSHeaderDXT10) == 20, "Invalid DDS DX10 header size");

constexpr std::uint32_t MakeFourCC(char a, char b, char c, char d) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(a)) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 8) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 16) |
        (static_cast<std::uint32_t>(static_cast<unsigned char>(d)) << 24);
}

std::uint32_t BlockBytes(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
    case DXGI_FORMAT_BC4_UNORM:
    case DXGI_FORMAT_BC4_SNORM:
        return 8;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC5_UNORM:
    case DXGI_FORMAT_BC5_SNORM:
    case DXGI_FORMAT_BC6H_UF16:
    case DXGI_FORMAT_BC6H_SF16:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
        return 16;
    default:
        return 0;
    }
}

} // namespace

bool Texture::LoadFromFile(Graphics& graphics, const std::filesystem::path& path, bool srgb) {
    const std::string extension = path.extension().string();
    std::string lowerExtension = extension;
    std::transform(lowerExtension.begin(), lowerExtension.end(), lowerExtension.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

    try {
        if (lowerExtension == ".dds") {
            return LoadDDS(graphics, path, srgb);
        }

        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load(path.string().c_str(), &width, &height, &channels, 4);
        if (!pixels) {
            Log::Error("stb_image could not load '" + path.string() + "': " + stbi_failure_reason());
            return false;
        }
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> guard(pixels, &stbi_image_free);
        CreateRGBA(graphics, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), pixels, srgb, true);
        return true;
    } catch (const std::exception& exception) {
        Log::Error("Texture load failed for '" + path.string() + "': " + exception.what());
        return false;
    }
}

bool Texture::LoadFromMemory(Graphics& graphics, const void* data, std::size_t size, bool srgb) {
    if (!data || size == 0 || size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return false;
    }
    try {
        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(
            static_cast<const stbi_uc*>(data), static_cast<int>(size), &width, &height, &channels, 4);
        if (!pixels) {
            Log::Error(std::string("stb_image could not decode embedded image: ") + stbi_failure_reason());
            return false;
        }
        std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> guard(pixels, &stbi_image_free);
        CreateRGBA(graphics, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), pixels, srgb, true);
        return true;
    } catch (const std::exception& exception) {
        Log::Error(std::string("Embedded texture load failed: ") + exception.what());
        return false;
    }
}

void Texture::CreateRGBA(Graphics& graphics, std::uint32_t width, std::uint32_t height,
    const void* rgbaPixels, bool srgb, bool generateMips) {
    if (width == 0 || height == 0 || !rgbaPixels) {
        throw std::runtime_error("Invalid RGBA texture dimensions or data");
    }

    m_texture.Reset();
    m_view.Reset();
    m_format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;

    UINT formatSupport = 0;
    graphics.Device()->CheckFormatSupport(m_format, &formatSupport);
    const bool canGenerate = generateMips &&
        (formatSupport & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN) &&
        (formatSupport & D3D11_FORMAT_SUPPORT_RENDER_TARGET);

    D3D11_TEXTURE2D_DESC description{};
    description.Width = width;
    description.Height = height;
    description.MipLevels = canGenerate ? 0 : 1;
    description.ArraySize = 1;
    description.Format = m_format;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE |
        (canGenerate ? D3D11_BIND_RENDER_TARGET : 0);
    description.MiscFlags = canGenerate ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;

    ThrowIfFailed(graphics.Device()->CreateTexture2D(&description, nullptr, m_texture.Put()),
        "ID3D11Device::CreateTexture2D(RGBA)");
    graphics.Context()->UpdateSubresource(m_texture.Get(), 0, nullptr, rgbaPixels, width * 4, 0);

    D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
    viewDescription.Format = m_format;
    viewDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    viewDescription.Texture2D.MostDetailedMip = 0;
    viewDescription.Texture2D.MipLevels = static_cast<UINT>(-1);
    ThrowIfFailed(graphics.Device()->CreateShaderResourceView(m_texture.Get(), &viewDescription, m_view.Put()),
        "ID3D11Device::CreateShaderResourceView(RGBA)");
    if (canGenerate) {
        graphics.Context()->GenerateMips(m_view.Get());
    }

    D3D11_TEXTURE2D_DESC actual{};
    m_texture->GetDesc(&actual);
    m_width = actual.Width;
    m_height = actual.Height;
    m_mipLevels = actual.MipLevels;
    m_memoryBytes = 0;
    std::uint32_t mipWidth = width;
    std::uint32_t mipHeight = height;
    for (std::uint32_t level = 0; level < m_mipLevels; ++level) {
        m_memoryBytes += static_cast<std::uint64_t>(mipWidth) * mipHeight * 4;
        mipWidth = std::max(1u, mipWidth / 2);
        mipHeight = std::max(1u, mipHeight / 2);
    }
}

void Texture::CreateSolid(Graphics& graphics, const Vec4& color, bool srgb) {
    const auto toByte = [](float value) {
        return static_cast<std::uint8_t>(Saturate(value) * 255.0f + 0.5f);
    };
    const std::uint8_t pixel[4] = {toByte(color.x), toByte(color.y), toByte(color.z), toByte(color.w)};
    CreateRGBA(graphics, 1, 1, pixel, srgb, false);
}

bool Texture::LoadDDS(Graphics& graphics, const std::filesystem::path& path, bool srgb) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        Log::Error("Cannot open DDS file: " + path.string());
        return false;
    }
    const std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (file.size() < sizeof(std::uint32_t) + sizeof(DDSHeader) ||
        std::memcmp(file.data(), "DDS ", 4) != 0) {
        Log::Error("Invalid DDS header: " + path.string());
        return false;
    }

    DDSHeader header{};
    std::memcpy(&header, file.data() + 4, sizeof(header));
    if (header.Size != sizeof(DDSHeader) || header.PixelFormat.Size != sizeof(DDSPixelFormat) ||
        header.Width == 0 || header.Height == 0) {
        Log::Error("Unsupported DDS header: " + path.string());
        return false;
    }

    std::size_t dataOffset = 4 + sizeof(DDSHeader);
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    if (header.PixelFormat.FourCC == MakeFourCC('D', 'X', '1', '0')) {
        if (file.size() < dataOffset + sizeof(DDSHeaderDXT10)) {
            return false;
        }
        DDSHeaderDXT10 extended{};
        std::memcpy(&extended, file.data() + dataOffset, sizeof(extended));
        dataOffset += sizeof(extended);
        format = static_cast<DXGI_FORMAT>(extended.DxgiFormat);
        if (extended.ArraySize != 1 || extended.ResourceDimension != 3) {
            Log::Error("Only single-image 2D DDS textures are supported: " + path.string());
            return false;
        }
    } else {
        switch (header.PixelFormat.FourCC) {
        case MakeFourCC('D', 'X', 'T', '1'): format = DXGI_FORMAT_BC1_UNORM; break;
        case MakeFourCC('D', 'X', 'T', '3'): format = DXGI_FORMAT_BC2_UNORM; break;
        case MakeFourCC('D', 'X', 'T', '5'): format = DXGI_FORMAT_BC3_UNORM; break;
        case MakeFourCC('A', 'T', 'I', '2'):
        case MakeFourCC('B', 'C', '5', 'U'): format = DXGI_FORMAT_BC5_UNORM; break;
        default: break;
        }
    }

    if (srgb && format == DXGI_FORMAT_BC1_UNORM) format = DXGI_FORMAT_BC1_UNORM_SRGB;
    if (srgb && format == DXGI_FORMAT_BC2_UNORM) format = DXGI_FORMAT_BC2_UNORM_SRGB;
    if (srgb && format == DXGI_FORMAT_BC3_UNORM) format = DXGI_FORMAT_BC3_UNORM_SRGB;
    if (srgb && format == DXGI_FORMAT_BC7_UNORM) format = DXGI_FORMAT_BC7_UNORM_SRGB;

    const std::uint32_t bytesPerBlock = BlockBytes(format);
    if (bytesPerBlock == 0) {
        Log::Error("DDS format is not supported. Use BC1/BC3/BC5 (or PNG/JPG): " + path.string());
        return false;
    }

    const std::uint32_t mipCount = std::max(1u, header.MipMapCount);
    std::vector<D3D11_SUBRESOURCE_DATA> subresources(mipCount);
    std::uint64_t totalBytes = 0;
    std::size_t offset = dataOffset;
    std::uint32_t width = header.Width;
    std::uint32_t height = header.Height;
    for (std::uint32_t level = 0; level < mipCount; ++level) {
        const std::uint32_t blocksWide = std::max(1u, (width + 3) / 4);
        const std::uint32_t blocksHigh = std::max(1u, (height + 3) / 4);
        const std::uint32_t rowBytes = blocksWide * bytesPerBlock;
        const std::uint32_t imageBytes = rowBytes * blocksHigh;
        if (offset + imageBytes > file.size()) {
            Log::Error("DDS mip chain is truncated: " + path.string());
            return false;
        }
        subresources[level].pSysMem = file.data() + offset;
        subresources[level].SysMemPitch = rowBytes;
        subresources[level].SysMemSlicePitch = imageBytes;
        offset += imageBytes;
        totalBytes += imageBytes;
        width = std::max(1u, width / 2);
        height = std::max(1u, height / 2);
    }

    m_texture.Reset();
    m_view.Reset();
    D3D11_TEXTURE2D_DESC description{};
    description.Width = header.Width;
    description.Height = header.Height;
    description.MipLevels = mipCount;
    description.ArraySize = 1;
    description.Format = format;
    description.SampleDesc.Count = 1;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ThrowIfFailed(graphics.Device()->CreateTexture2D(&description, subresources.data(), m_texture.Put()),
        "ID3D11Device::CreateTexture2D(DDS)");
    ThrowIfFailed(graphics.Device()->CreateShaderResourceView(m_texture.Get(), nullptr, m_view.Put()),
        "ID3D11Device::CreateShaderResourceView(DDS)");

    m_width = header.Width;
    m_height = header.Height;
    m_mipLevels = mipCount;
    m_format = format;
    m_memoryBytes = totalBytes;
    return true;
}

void Texture::TrackMemory(const std::shared_ptr<GpuMemoryTracker>& tracker) {
    m_memoryAllocation = std::make_unique<GpuMemoryAllocation>(tracker, GpuResourceKind::Texture, m_memoryBytes);
}

} // namespace astra
