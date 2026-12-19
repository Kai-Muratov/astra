#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "core/Math.h"
#include "graphics/ResourceManager.h"
#include "graphics/Texture.h"

namespace astra {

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
    std::filesystem::path AlbedoSource;
    std::filesystem::path NormalSource;
    std::filesystem::path OrmSource;
    std::filesystem::path EmissiveSource;
};

class MaterialSystem {
public:
    explicit MaterialSystem(ResourceManager&) {}
    std::shared_ptr<Material> CreateDefault() const { return std::make_shared<Material>(); }
};

} // namespace astra
