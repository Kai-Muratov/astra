#include "graphics/ResourceManager.h"

#include "core/FileSystem.h"
#include "core/Log.h"

namespace astra {
namespace {

std::string TextureKey(const std::filesystem::path& path, bool srgb) {
    return PathCacheKey(path) + (srgb ? "|srgb" : "|linear");
}

std::string ShaderKey(const std::filesystem::path& path, const std::string& entryPoint,
    ShaderStage stage, const std::vector<D3D11_INPUT_ELEMENT_DESC>& layout) {
    std::string key = PathCacheKey(path) + "|" + entryPoint + "|" +
        (stage == ShaderStage::Vertex ? "vs" : "ps");
    for (const D3D11_INPUT_ELEMENT_DESC& element : layout) {
        key += "|" + std::string(element.SemanticName ? element.SemanticName : "") +
            ":" + std::to_string(element.SemanticIndex) +
            ":" + std::to_string(element.Format) +
            ":" + std::to_string(element.InputSlot) +
            ":" + std::to_string(element.AlignedByteOffset) +
            ":" + std::to_string(element.InputSlotClass) +
            ":" + std::to_string(element.InstanceDataStepRate);
    }
    return key;
}

} // namespace

ResourceManager::ResourceManager(Graphics& graphics) : m_graphics(graphics) {
}

std::shared_ptr<Texture> ResourceManager::LoadTexture(const std::filesystem::path& path, bool srgb) {
    const std::filesystem::path absolutePath = NormalizedAbsolutePath(path);
    const std::string key = TextureKey(absolutePath, srgb);
    if (const auto found = m_textures.find(key); found != m_textures.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }

    auto texture = std::make_shared<Texture>();
    if (!texture->LoadFromFile(m_graphics, absolutePath, srgb)) {
        return nullptr;
    }
    TrackTexture(texture);
    m_textures[key] = texture;
    CheckBudget();
    return texture;
}

std::shared_ptr<Texture> ResourceManager::LoadTextureFromMemory(const std::string& cacheKey,
    const void* data, std::size_t size, bool srgb) {
    const std::string key = cacheKey + (srgb ? "|srgb" : "|linear");
    if (const auto found = m_textures.find(key); found != m_textures.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }

    auto texture = std::make_shared<Texture>();
    if (!texture->LoadFromMemory(m_graphics, data, size, srgb)) {
        return nullptr;
    }
    TrackTexture(texture);
    m_textures[key] = texture;
    CheckBudget();
    return texture;
}

std::shared_ptr<Texture> ResourceManager::CreateSolidTexture(const std::string& cacheKey,
    const Vec4& color, bool srgb) {
    const std::string key = cacheKey + (srgb ? "|srgb" : "|linear");
    if (const auto found = m_textures.find(key); found != m_textures.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }
    auto texture = std::make_shared<Texture>();
    texture->CreateSolid(m_graphics, color, srgb);
    TrackTexture(texture);
    m_textures[key] = texture;
    return texture;
}

std::shared_ptr<Texture> ResourceManager::CreateRGBATexture(const std::string& cacheKey,
    std::uint32_t width, std::uint32_t height, const void* pixels, bool srgb, bool generateMips) {
    const std::string key = cacheKey + (srgb ? "|srgb" : "|linear");
    if (const auto found = m_textures.find(key); found != m_textures.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }
    auto texture = std::make_shared<Texture>();
    texture->CreateRGBA(m_graphics, width, height, pixels, srgb, generateMips);
    TrackTexture(texture);
    m_textures[key] = texture;
    CheckBudget();
    return texture;
}

std::shared_ptr<Shader> ResourceManager::LoadShader(const std::filesystem::path& path,
    const std::string& entryPoint, ShaderStage stage,
    const std::vector<D3D11_INPUT_ELEMENT_DESC>& inputLayout) {
    const std::filesystem::path absolutePath = NormalizedAbsolutePath(path);
    const std::string key = ShaderKey(absolutePath, entryPoint, stage, inputLayout);
    if (const auto found = m_shaders.find(key); found != m_shaders.end()) {
        if (auto existing = found->second.lock()) {
            return existing;
        }
    }

    auto shader = std::make_shared<Shader>();
    shader->Compile(m_graphics, absolutePath, entryPoint, stage, inputLayout);
    m_shaders[key] = shader;
    return shader;
}

std::shared_ptr<Mesh> ResourceManager::FindMesh(const std::string& cacheKey) const {
    const auto found = m_meshes.find(cacheKey);
    return found != m_meshes.end() ? found->second.lock() : nullptr;
}

std::shared_ptr<Mesh> ResourceManager::CreateMesh(const std::string& cacheKey, const MeshData& data) {
    if (auto existing = FindMesh(cacheKey)) {
        return existing;
    }
    auto mesh = std::make_shared<Mesh>();
    mesh->Create(m_graphics, data);
    mesh->TrackMemory(m_memory);
    m_meshes[cacheKey] = mesh;
    CheckBudget();
    return mesh;
}

std::shared_ptr<Texture> ResourceManager::DefaultAlbedo() {
    return CreateSolidTexture("__default_albedo", {1.0f, 1.0f, 1.0f, 1.0f}, true);
}

std::shared_ptr<Texture> ResourceManager::DefaultNormal() {
    return CreateSolidTexture("__default_normal", {0.5f, 0.5f, 1.0f, 1.0f}, false);
}

std::shared_ptr<Texture> ResourceManager::DefaultORM() {
    // R = ambient occlusion, G = roughness multiplier, B = metallic multiplier.
    return CreateSolidTexture("__default_orm", {1.0f, 1.0f, 1.0f, 1.0f}, false);
}

std::shared_ptr<Texture> ResourceManager::DefaultEmissive() {
    // White lets a material use a constant EmissionFactor without an emissive map.
    return CreateSolidTexture("__default_emissive", {1.0f, 1.0f, 1.0f, 1.0f}, true);
}

void ResourceManager::TrackTexture(const std::shared_ptr<Texture>& texture) {
    texture->TrackMemory(m_memory);
}

void ResourceManager::CheckBudget() const {
    const GpuMemorySnapshot memory = Memory();
    if (memory.CurrentTotal() > m_budgetBytes) {
        Log::Warn("GPU asset budget exceeded: " + std::to_string(memory.CurrentTotal() / (1024 * 1024)) +
            " MiB current, soft budget " + std::to_string(m_budgetBytes / (1024 * 1024)) + " MiB");
    }
}

} // namespace astra
