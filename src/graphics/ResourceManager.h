#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "graphics/GpuMemory.h"
#include "graphics/Graphics.h"
#include "graphics/Mesh.h"
#include "graphics/Shader.h"
#include "graphics/Texture.h"

namespace astra {

class ResourceManager {
public:
    explicit ResourceManager(Graphics& graphics);

    std::shared_ptr<Texture> LoadTexture(const std::filesystem::path& path, bool srgb);
    std::shared_ptr<Texture> LoadTextureFromMemory(const std::string& cacheKey,
        const void* data, std::size_t size, bool srgb);
    std::shared_ptr<Texture> CreateSolidTexture(const std::string& cacheKey, const Vec4& color, bool srgb = false);
    std::shared_ptr<Texture> CreateRGBATexture(const std::string& cacheKey,
        std::uint32_t width, std::uint32_t height, const void* pixels, bool srgb, bool generateMips);

    std::shared_ptr<Shader> LoadShader(const std::filesystem::path& path, const std::string& entryPoint,
        ShaderStage stage, const std::vector<D3D11_INPUT_ELEMENT_DESC>& inputLayout = {});

    std::shared_ptr<Mesh> FindMesh(const std::string& cacheKey) const;
    std::shared_ptr<Mesh> CreateMesh(const std::string& cacheKey, const MeshData& data);

    std::shared_ptr<Texture> DefaultAlbedo();
    std::shared_ptr<Texture> DefaultNormal();
    std::shared_ptr<Texture> DefaultORM();
    std::shared_ptr<Texture> DefaultEmissive();

    GpuMemorySnapshot Memory() const { return m_memory->Snapshot(); }
    void SetBudgetBytes(std::uint64_t bytes) { m_budgetBytes = bytes; }
    std::uint64_t BudgetBytes() const { return m_budgetBytes; }

private:
    void TrackTexture(const std::shared_ptr<Texture>& texture);
    void CheckBudget() const;

    Graphics& m_graphics;
    std::unordered_map<std::string, std::weak_ptr<Texture>> m_textures;
    std::unordered_map<std::string, std::weak_ptr<Shader>> m_shaders;
    std::unordered_map<std::string, std::weak_ptr<Mesh>> m_meshes;
    std::shared_ptr<GpuMemoryTracker> m_memory = std::make_shared<GpuMemoryTracker>();
    std::uint64_t m_budgetBytes = 512ull * 1024ull * 1024ull;
};

} // namespace astra
