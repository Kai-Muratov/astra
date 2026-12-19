#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "scene/Camera.h"
#include "scene/ScenePhysics.h"

namespace astra {

enum SceneTextureClearFlags : std::uint32_t {
    ClearAlbedoTexture = 1u << 0,
    ClearNormalTexture = 1u << 1,
    ClearOrmTexture = 1u << 2,
    ClearEmissiveTexture = 1u << 3,
    AllSceneTextureClearFlags = ClearAlbedoTexture | ClearNormalTexture |
        ClearOrmTexture | ClearEmissiveTexture
};

struct SceneMaterialData {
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
    std::uint32_t Mode = 0;
    float AlphaCutoff = 0.5f;
    bool DoubleSided = false;
    // Empty paths normally inherit embedded/generated maps from the model.
    // These flags distinguish an explicitly cleared slot from that inheritance.
    std::uint32_t ClearTextures = 0;
    std::string AlbedoTexture;
    std::string NormalTexture;
    std::string OrmTexture;
    std::string EmissiveTexture;
};

struct SceneObjectData {
    std::string Name;
    std::string ModelPath;
    std::string PrimitiveKind;
    Vec3 Position{};
    Quat Rotation = Quat::Identity();
    Vec3 Scale{1.0f, 1.0f, 1.0f};
    Vec4 Tint{1.0f, 1.0f, 1.0f, 1.0f};
    bool Visible = true;
    bool CastsShadow = true;
    ScenePhysicsData Physics;
    std::vector<SceneMaterialData> Materials;
};

struct ScenePointLightData {
    Vec3 Position{};
    Vec3 Color{1.0f, 1.0f, 1.0f};
    float Intensity = 8.0f;
    float Range = 6.0f;
};

struct SceneDirectionalLightData {
    Vec3 Direction = Normalize({-0.45f, -1.0f, -0.35f});
    Vec3 Color{1.0f, 0.95f, 0.88f};
    float Intensity = 3.0f;
    Vec3 Target{};
    float ShadowExtent = 11.0f;
    float ShadowNear = 0.5f;
    float ShadowFar = 45.0f;
    bool CastsShadow = true;
};

struct SceneData {
    std::string ScriptPath = "scripts/demo.lua";
    std::vector<SceneObjectData> Objects;
    SceneDirectionalLightData Sun;
    std::vector<ScenePointLightData> PointLights;
    Vec3 SkyColor{0.32f, 0.45f, 0.68f};
    Vec3 GroundColor{0.12f, 0.10f, 0.08f};
    float AmbientIntensity = 0.45f;
    Vec3 ClearColor{0.025f, 0.035f, 0.055f};
    bool SkyboxEnabled = true;
    std::string SkyboxPath;
    float SkyboxIntensity = 1.0f;
    float SkyboxRotationDegrees = 0.0f;
    Camera EditorCamera;
    Camera GameCamera;
};

} // namespace astra
