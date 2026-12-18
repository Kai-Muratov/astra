#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/Math.h"
#include "graphics/Mesh.h"
#include "scene/Animation.h"
#include "scene/Material.h"

namespace astra {

class ResourceManager;

struct ModelNode {
    std::string Name;
    int Parent = -1;
    int Mesh = -1;
    int Skin = -1;
    Vec3 Translation{};
    Quat Rotation = Quat::Identity();
    Vec3 Scale{1.0f, 1.0f, 1.0f};
    std::vector<int> Children;
};

struct ModelSkin {
    std::vector<int> Joints;
    std::vector<Mat4> InverseBindMatrices;
};

struct ModelMesh {
    std::shared_ptr<Mesh> Gpu;
    bool HasSkinning = false;
};

struct Model {
    std::vector<ModelNode> Nodes;
    std::vector<ModelSkin> Skins;
    std::vector<AnimationClip> Animations;
    std::vector<std::shared_ptr<Material>> Materials;
    std::vector<ModelMesh> Meshes;

    int FindAnimation(const std::string& name) const;

    static std::shared_ptr<Model> CreateCube(ResourceManager& resources,
        const std::shared_ptr<Material>& material);
    static std::shared_ptr<Model> CreatePlane(ResourceManager& resources,
        const std::shared_ptr<Material>& material);
};

class ModelLoader {
public:
    explicit ModelLoader(ResourceManager& resources);

    // Returns nullptr after logging an error; the caller can use a procedural fallback.
    std::shared_ptr<Model> Load(const std::filesystem::path& path);

private:
    ResourceManager& m_resources;
    std::shared_ptr<Material> m_defaultMaterial;
    std::unordered_map<std::string, std::weak_ptr<Model>> m_cache;
};

} // namespace astra
