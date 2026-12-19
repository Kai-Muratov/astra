#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/Math.h"
#include "scene/Animation.h"

namespace astra {

// CPU-only interchange between asset importers and the D3D resource loader.
// Keeping this independent of Graphics lets the OBJ/FBX importers be tested on
// non-Windows hosts without pretending to create GPU resources.
struct ImportedTexture {
    std::string Reference;
    std::string CacheKey;
    std::filesystem::path Path;
    std::vector<std::uint8_t> CompressedBytes;
    std::vector<std::uint8_t> RgbaBytes;
    std::uint32_t Width = 0;
    std::uint32_t Height = 0;

    bool Empty() const {
        return Path.empty() && CompressedBytes.empty() && RgbaBytes.empty();
    }
};

enum class ImportedAlphaMode : std::uint32_t { Opaque = 0, Mask = 1, Blend = 2 };

struct ImportedMaterial {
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
    ImportedAlphaMode Mode = ImportedAlphaMode::Opaque;
    float AlphaCutoff = 0.5f;
    bool DoubleSided = false;

    ImportedTexture Albedo;
    ImportedTexture Normal;
    ImportedTexture MetallicMap;
    ImportedTexture RoughnessMap;
    ImportedTexture OcclusionMap;
    ImportedTexture EmissiveMap;
    ImportedTexture OpacityMap;
    bool InvertRoughnessMap = false;
};

struct ImportedVertex {
    Vec3 Position{};
    Vec3 Normal{0.0f, 1.0f, 0.0f};
    Vec4 Tangent{1.0f, 0.0f, 0.0f, 1.0f};
    Vec2 Uv{};
    Vec4 Color{1.0f, 1.0f, 1.0f, 1.0f};
    std::uint16_t Joints[4]{};
    Vec4 Weights{};
    bool HasTangent = false;
};

struct ImportedPrimitive {
    std::vector<ImportedVertex> Vertices;
    std::vector<std::uint32_t> Indices;
    std::uint32_t MaterialIndex = 0;
    bool HasSkinning = false;
};

struct ImportedMesh {
    std::string Name;
    std::vector<ImportedPrimitive> Primitives;
    bool HasSkinning = false;
    int SkinIndex = -1;
};

struct ImportedNode {
    std::string Name;
    int Parent = -1;
    std::vector<int> Meshes;
    Vec3 Translation{};
    Quat Rotation = Quat::Identity();
    Vec3 Scale{1.0f, 1.0f, 1.0f};
    std::vector<int> Children;
};

struct ImportedSkin {
    std::vector<int> Joints;
    std::vector<Mat4> InverseBindMatrices;
};

struct ImportedAsset {
    std::string CacheKey;
    std::vector<ImportedNode> Nodes;
    std::vector<ImportedMesh> Meshes;
    std::vector<ImportedSkin> Skins;
    std::vector<ImportedMaterial> Materials;
    std::vector<AnimationClip> Animations;
};

class AssetImporter {
public:
    static bool IsSupported(const std::filesystem::path& path);

    // Supports Wavefront OBJ and Autodesk FBX through the pinned Assimp
    // importers. The returned asset owns all CPU data; embedded textures are
    // copied before the Assimp scene is released.
    bool Load(const std::filesystem::path& path, ImportedAsset& output,
        std::string& error) const;
};

} // namespace astra
