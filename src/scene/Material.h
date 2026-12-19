#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>

#include "core/Math.h"
#include "graphics/Texture.h"

namespace astra {

class ResourceManager;

enum class AlphaMode : std::uint32_t { Opaque = 0, Mask = 1, Blend = 2 };

struct Material {
    std::string Name = "Default";
    Vec4 BaseColor{1.0f, 1.0f, 1.0f, 1.0f};
    float Metallic = 0.0f;
    float Roughness = 1.0f;
    float NormalStrength = 1.0f;
    float OcclusionStrength = 1.0f;
    Vec3 Emission{};
    float EmissiveIntensity = 1.0f;
    Vec2 UvScale{1.0f, 1.0f};
    Vec2 UvOffset{};
    AlphaMode Mode = AlphaMode::Opaque;
    float AlphaCutoff = 0.5f;
    bool DoubleSided = false;

    std::shared_ptr<Texture> AlbedoTexture;
    std::shared_ptr<Texture> NormalTexture;
    std::shared_ptr<Texture> OrmTexture;
    std::shared_ptr<Texture> EmissiveTexture;
    // Project-relative/absolute sources used by scene save and game export.
    // Embedded images have an empty path and remain inside their model file.
    std::filesystem::path AlbedoSource;
    std::filesystem::path NormalSource;
    std::filesystem::path OrmSource;
    std::filesystem::path EmissiveSource;

    struct Constants {
        Vec4 BaseColor;
        Vec4 Params;       // metallic, roughness, normal strength, emissive intensity
        Vec4 Emission;     // rgb, unused
        Vec4 UvTransform;  // scale.xy, offset.zw
        Vec4 AlphaParams;  // cutoff, mode, occlusion strength, double-sided
    };

    Constants MakeConstants() const;
};

class MaterialSystem {
public:
    explicit MaterialSystem(ResourceManager& resources) : m_resources(resources) {}

    std::shared_ptr<Material> Load(const std::filesystem::path& path);
    std::shared_ptr<Material> CreateDefault() const { return std::make_shared<Material>(); }

private:
    ResourceManager& m_resources;
    std::unordered_map<std::string, std::weak_ptr<Material>> m_cache;
};

} // namespace astra
