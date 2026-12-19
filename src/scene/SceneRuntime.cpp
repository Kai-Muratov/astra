#include "scene/SceneRuntime.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "core/FileSystem.h"
#include "core/Log.h"
#include "graphics/ResourceManager.h"
#include "scene/Material.h"

namespace astra {
namespace {

std::string Lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
    return value;
}

SceneMaterialData CaptureMaterial(const Material& material) {
    SceneMaterialData data;
    data.Name = material.Name;
    data.BaseColor = material.BaseColor;
    data.Metallic = material.Metallic;
    data.Roughness = material.Roughness;
    data.NormalStrength = material.NormalStrength;
    data.OcclusionStrength = material.OcclusionStrength;
    data.Emission = material.Emission;
    data.EmissiveIntensity = material.EmissiveIntensity;
    data.UvScale = material.UvScale;
    data.UvOffset = material.UvOffset;
    data.Mode = static_cast<std::uint32_t>(material.Mode);
    data.AlphaCutoff = material.AlphaCutoff;
    data.DoubleSided = material.DoubleSided;
    if (material.AlbedoSource.empty() && !material.AlbedoTexture) data.ClearTextures |= ClearAlbedoTexture;
    if (material.NormalSource.empty() && !material.NormalTexture) data.ClearTextures |= ClearNormalTexture;
    if (material.OrmSource.empty() && !material.OrmTexture) data.ClearTextures |= ClearOrmTexture;
    if (material.EmissiveSource.empty() && !material.EmissiveTexture) data.ClearTextures |= ClearEmissiveTexture;
    data.AlbedoTexture = ProjectRelativePath(material.AlbedoSource);
    data.NormalTexture = ProjectRelativePath(material.NormalSource);
    data.OrmTexture = ProjectRelativePath(material.OrmSource);
    data.EmissiveTexture = ProjectRelativePath(material.EmissiveSource);
    return data;
}

void ApplyMaterial(const SceneMaterialData& data, Material& material,
    ResourceManager& resources) {
    material.Name = data.Name;
    material.BaseColor = data.BaseColor;
    material.Metallic = data.Metallic;
    material.Roughness = data.Roughness;
    material.NormalStrength = data.NormalStrength;
    material.OcclusionStrength = data.OcclusionStrength;
    material.Emission = data.Emission;
    material.EmissiveIntensity = data.EmissiveIntensity;
    material.UvScale = data.UvScale;
    material.UvOffset = data.UvOffset;
    material.Mode = static_cast<AlphaMode>(data.Mode);
    material.AlphaCutoff = data.AlphaCutoff;
    material.DoubleSided = data.DoubleSided;

    auto reload = [&](const std::string& source, bool srgb, bool clear,
        std::shared_ptr<Texture>& texture, std::filesystem::path& sourcePath) {
        if (source.empty()) {
            if (clear) {
                texture.reset();
                sourcePath.clear();
            }
            // Without a clear flag an empty path inherits the map reconstructed
            // from the model, including embedded images and generated ORM.
            return;
        }
        const std::filesystem::path path = ResolveProjectPath(source);
        auto loaded = resources.LoadTexture(path, srgb);
        if (loaded) {
            texture = std::move(loaded);
            sourcePath = path;
        } else {
            Log::Warn("Could not reload material texture '" + path.string() + "'; keeping the imported texture");
        }
    };
    reload(data.AlbedoTexture, true, (data.ClearTextures & ClearAlbedoTexture) != 0,
        material.AlbedoTexture, material.AlbedoSource);
    reload(data.NormalTexture, false, (data.ClearTextures & ClearNormalTexture) != 0,
        material.NormalTexture, material.NormalSource);
    reload(data.OrmTexture, false, (data.ClearTextures & ClearOrmTexture) != 0,
        material.OrmTexture, material.OrmSource);
    reload(data.EmissiveTexture, true, (data.ClearTextures & ClearEmissiveTexture) != 0,
        material.EmissiveTexture, material.EmissiveSource);
}

} // namespace

std::string ProjectRelativePath(const std::filesystem::path& path) {
    if (path.empty()) return {};
    if (path.is_relative()) return path.lexically_normal().generic_string();
    for (const auto& root : ProjectSearchRoots()) {
        std::error_code code;
        const std::filesystem::path relative = std::filesystem::relative(path, root, code);
        if (code || relative.empty() || relative.is_absolute()) continue;
        const std::string text = relative.generic_string();
        if (text != ".." && text.rfind("../", 0) != 0 && !text.empty() && text.front() != '/') {
            return text;
        }
    }
    return path.lexically_normal().generic_string();
}

std::filesystem::path ResolveProjectPath(const std::filesystem::path& path) {
    if (path.empty()) return {};
    // LocateAsset also enforces the game-root boundary for absolute paths.
    return LocateAsset(path);
}

SceneData CaptureScene(const Scene& scene, const Camera& editorCamera,
    const Camera& gameCamera) {
    SceneData data;
    data.ScriptPath = scene.ScriptPath;
    data.Sun.Direction = scene.Sun.Direction;
    data.Sun.Color = scene.Sun.Color;
    data.Sun.Intensity = scene.Sun.Intensity;
    data.Sun.Target = scene.Sun.Target;
    data.Sun.ShadowExtent = scene.Sun.ShadowExtent;
    data.Sun.ShadowNear = scene.Sun.ShadowNear;
    data.Sun.ShadowFar = scene.Sun.ShadowFar;
    data.Sun.CastsShadow = scene.Sun.CastsShadow;
    for (const auto& light : scene.PointLights) {
        data.PointLights.push_back({light.Position, light.Color, light.Intensity, light.Range});
    }
    data.SkyColor = scene.SkyColor;
    data.GroundColor = scene.GroundColor;
    data.AmbientIntensity = scene.AmbientIntensity;
    data.ClearColor = scene.ClearColor;
    data.SkyboxEnabled = scene.SkyboxEnabled;
    data.SkyboxPath = ProjectRelativePath(scene.SkyboxPath);
    data.SkyboxIntensity = scene.SkyboxIntensity;
    data.SkyboxRotationDegrees = scene.SkyboxRotationDegrees;
    data.EditorCamera = editorCamera;
    data.GameCamera = gameCamera;

    for (const auto& object : scene.Objects) {
        if (!object) continue;
        SceneObjectData objectData;
        objectData.Name = object->Name();
        objectData.ModelPath = ProjectRelativePath(object->SourcePath);
        objectData.PrimitiveKind = object->PrimitiveKind;
        objectData.Position = object->GetPosition();
        objectData.Rotation = object->GetRotation();
        objectData.Scale = object->GetScale();
        objectData.Tint = object->Tint();
        objectData.Visible = object->Visible;
        objectData.CastsShadow = object->CastsShadow;
        objectData.Physics = object->Physics;
        if (const auto& model = object->GetModel()) {
            for (const auto& material : model->Materials) {
                if (material) objectData.Materials.push_back(CaptureMaterial(*material));
            }
        }
        data.Objects.push_back(std::move(objectData));
    }
    return data;
}

bool ApplyScene(const SceneData& data, Scene& scene, Camera& editorCamera,
    Camera& gameCamera, ResourceManager& resources, ModelLoader& modelLoader,
    MaterialSystem& materials, std::string& error) {
    error.clear();
    try {
        Scene rebuilt;
        rebuilt.ScriptPath = data.ScriptPath;
        rebuilt.Sun.Direction = data.Sun.Direction;
        rebuilt.Sun.Color = data.Sun.Color;
        rebuilt.Sun.Intensity = data.Sun.Intensity;
        rebuilt.Sun.Target = data.Sun.Target;
        rebuilt.Sun.ShadowExtent = data.Sun.ShadowExtent;
        rebuilt.Sun.ShadowNear = data.Sun.ShadowNear;
        rebuilt.Sun.ShadowFar = data.Sun.ShadowFar;
        rebuilt.Sun.CastsShadow = data.Sun.CastsShadow;
        for (const auto& light : data.PointLights) {
            rebuilt.PointLights.push_back({light.Position, light.Color, light.Intensity, light.Range});
        }
        rebuilt.SkyColor = data.SkyColor;
        rebuilt.GroundColor = data.GroundColor;
        rebuilt.AmbientIntensity = data.AmbientIntensity;
        rebuilt.ClearColor = data.ClearColor;
        rebuilt.SkyboxEnabled = data.SkyboxEnabled;
        rebuilt.SkyboxPath = ResolveProjectPath(data.SkyboxPath);
        rebuilt.SkyboxIntensity = data.SkyboxIntensity;
        rebuilt.SkyboxRotationDegrees = data.SkyboxRotationDegrees;

        std::unordered_set<std::string> names;
        for (const auto& objectData : data.Objects) {
            if (objectData.Name.empty()) throw std::runtime_error("Scene object has an empty name");
            if (!names.insert(objectData.Name).second) {
                throw std::runtime_error("Duplicate scene object name: " + objectData.Name);
            }
            std::string physicsError;
            if (!ValidateScenePhysics(objectData.Physics, physicsError)) {
                throw std::runtime_error("Object '" + objectData.Name + "' has invalid physics: " + physicsError);
            }

            std::shared_ptr<Model> loaded;
            if (!objectData.ModelPath.empty()) {
                const std::filesystem::path path = ResolveProjectPath(objectData.ModelPath);
                loaded = modelLoader.Load(path);
                if (!loaded) throw std::runtime_error("Could not load model '" + path.string() + "'");
            } else {
                auto material = materials.CreateDefault();
                const std::string primitive = Lower(objectData.PrimitiveKind);
                if (primitive == "cube") {
                    material->Name = "Cube PBR";
                    material->BaseColor = {0.55f, 0.58f, 0.62f, 1.0f};
                    material->Roughness = 0.45f;
                    loaded = Model::CreateCube(resources, material);
                } else if (primitive == "plane") {
                    material->Name = "Plane PBR";
                    material->BaseColor = {0.18f, 0.20f, 0.23f, 1.0f};
                    material->Roughness = 0.8f;
                    loaded = Model::CreatePlane(resources, material);
                } else {
                    throw std::runtime_error("Object '" + objectData.Name +
                        "' has neither a model path nor a supported primitive");
                }
            }

            // Meshes and textures stay cached/shared, but each scene instance
            // receives its own Model/Material objects for independent edits.
            auto instanceModel = std::make_shared<Model>(*loaded);
            for (auto& material : instanceModel->Materials) {
                if (material) material = std::make_shared<Material>(*material);
            }
            for (std::size_t index = 0; index < objectData.Materials.size(); ++index) {
                if (index >= instanceModel->Materials.size()) {
                    instanceModel->Materials.push_back(std::make_shared<Material>());
                }
                if (!instanceModel->Materials[index]) {
                    instanceModel->Materials[index] = std::make_shared<Material>();
                }
                ApplyMaterial(objectData.Materials[index], *instanceModel->Materials[index], resources);
            }

            auto object = std::make_shared<SceneObject>(objectData.Name, instanceModel);
            object->SetPosition(objectData.Position);
            object->SetRotation(objectData.Rotation);
            object->SetScale(objectData.Scale);
            object->SetTint(objectData.Tint);
            object->Visible = objectData.Visible;
            object->CastsShadow = objectData.CastsShadow;
            object->Physics = objectData.Physics;
            object->SourcePath = objectData.ModelPath;
            object->PrimitiveKind = objectData.PrimitiveKind;
            rebuilt.AddObject(object);
        }
        rebuilt.BeginStep();
        scene = std::move(rebuilt);
        editorCamera = data.EditorCamera;
        gameCamera = data.GameCamera;
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

} // namespace astra
