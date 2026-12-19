#include "scene/SceneRuntime.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

#include "core/FileSystem.h"
#include "graphics/ResourceManager.h"
#include "scene/Material.h"

namespace {
int failures = 0;
std::filesystem::path assetRoot;

void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

bool Near(float a, float b) { return std::fabs(a - b) < 1.0e-5f; }

std::shared_ptr<astra::Model> MakeModel(
    const std::shared_ptr<astra::Material>& material) {
    auto model = std::make_shared<astra::Model>();
    model->Materials.push_back(material ? material : std::make_shared<astra::Material>());
    model->Nodes.resize(1);
    model->Nodes[0].Name = "Root";
    return model;
}

std::shared_ptr<astra::Model> MakeImportedModel(astra::ResourceManager& resources) {
    auto material = std::make_shared<astra::Material>();
    material->Name = "Imported";
    material->AlbedoTexture = resources.MakeTexture("embedded-albedo");
    material->NormalTexture = resources.MakeTexture("imported-normal");
    material->NormalSource = assetRoot / "assets" / "normal.png";
    material->OrmTexture = resources.MakeTexture("generated-orm");
    // Emissive is intentionally null with an empty source: an explicit clear,
    // not an embedded/generated map that should be inherited on the next load.
    return MakeModel(material);
}
} // namespace

namespace astra {

ModelLoader::ModelLoader(ResourceManager& resources)
    : m_resources(resources), m_defaultMaterial(std::make_shared<Material>()) {
}

std::shared_ptr<Model> ModelLoader::Load(const std::filesystem::path&) {
    return MakeImportedModel(m_resources);
}

std::shared_ptr<Model> Model::CreateCube(ResourceManager&,
    const std::shared_ptr<Material>& material) {
    return MakeModel(material);
}

std::shared_ptr<Model> Model::CreatePlane(ResourceManager&,
    const std::shared_ptr<Material>& material) {
    return MakeModel(material);
}

} // namespace astra

int main() {
    using namespace astra;
    assetRoot = std::filesystem::temp_directory_path() /
        ("astra-scene-runtime-" +
            std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(assetRoot / "assets");
    std::filesystem::create_directories(assetRoot / "models");
    SetAssetRootOverride(assetRoot);

    ResourceManager resources;
    MaterialSystem materials(resources);
    ModelLoader loader(resources);
    Camera editorCamera;
    Camera gameCamera;

    Scene original;
    auto object = std::make_shared<SceneObject>("hero", MakeImportedModel(resources));
    object->SourcePath = assetRoot / "models" / "hero.fbx";
    object->Physics.Enabled = true;
    object->Physics.Shape = PhysicsShape::Sphere;
    object->Physics.Motion = PhysicsMotion::Dynamic;
    object->Physics.Radius = 0.8f;
    object->Physics.Mass = 3.0f;
    object->Physics.Friction = 0.65f;
    object->Physics.AllowSleeping = false;
    original.AddObject(object);

    SceneData captured = CaptureScene(original, editorCamera, gameCamera);
    Expect(captured.Objects.size() == 1 && captured.Objects[0].Materials.size() == 1,
        "capture includes the imported material");
    Expect(captured.Objects[0].Physics.Enabled &&
        captured.Objects[0].Physics.Shape == PhysicsShape::Sphere &&
        captured.Objects[0].Physics.Motion == PhysicsMotion::Dynamic &&
        Near(captured.Objects[0].Physics.Radius, 0.8f) &&
        Near(captured.Objects[0].Physics.Mass, 3.0f) &&
        Near(captured.Objects[0].Physics.Friction, 0.65f) &&
        !captured.Objects[0].Physics.AllowSleeping,
        "capture includes runtime physics properties");
    if (captured.Objects.empty() || captured.Objects[0].Materials.empty()) return EXIT_FAILURE;
    SceneMaterialData material = captured.Objects[0].Materials[0];
    Expect(material.AlbedoTexture.empty() && (material.ClearTextures & ClearAlbedoTexture) == 0,
        "embedded albedo is inherited rather than mistaken for a clear");
    Expect(material.NormalTexture == "assets/normal.png",
        "file-backed normal map retains a portable source path");
    Expect(material.OrmTexture.empty() && (material.ClearTextures & ClearOrmTexture) == 0,
        "generated ORM is inherited from the model");
    Expect(material.EmissiveTexture.empty() && (material.ClearTextures & ClearEmissiveTexture) != 0,
        "an empty emissive slot is captured as an explicit clear");

    // Exercise all override paths through the real runtime, not just the
    // serializer: replace embedded albedo, clear file-backed normal, retain
    // generated ORM, and keep emissive cleared.
    material.AlbedoTexture = "assets/override.png";
    material.NormalTexture.clear();
    material.ClearTextures |= ClearNormalTexture;
    material.Metallic = 0.75f;
    captured.Objects[0].Materials[0] = material;

    Scene rebuilt;
    std::string error;
    Expect(ApplyScene(captured, rebuilt, editorCamera, gameCamera,
        resources, loader, materials, error), "apply succeeds: " + error);
    Expect(rebuilt.Objects.size() == 1, "apply creates one object");
    if (rebuilt.Objects.empty()) return EXIT_FAILURE;
    Expect(rebuilt.Objects[0]->Physics.Enabled &&
        rebuilt.Objects[0]->Physics.Shape == PhysicsShape::Sphere &&
        rebuilt.Objects[0]->Physics.Motion == PhysicsMotion::Dynamic &&
        Near(rebuilt.Objects[0]->Physics.Radius, 0.8f) &&
        Near(rebuilt.Objects[0]->Physics.Mass, 3.0f) &&
        !rebuilt.Objects[0]->Physics.AllowSleeping,
        "apply restores runtime physics properties");
    const auto& appliedModel = rebuilt.Objects[0]->GetModel();
    Expect(appliedModel && appliedModel->Materials.size() == 1,
        "applied model contains its material");
    if (!appliedModel || appliedModel->Materials.empty()) return EXIT_FAILURE;
    const auto& applied = appliedModel->Materials[0];
    Expect(applied->AlbedoTexture && applied->AlbedoSource == assetRoot / "assets" / "override.png",
        "file override replaces the embedded albedo");
    Expect(!applied->NormalTexture && applied->NormalSource.empty(),
        "clear flag removes the imported normal map");
    Expect(applied->OrmTexture && applied->OrmTexture->Name == "generated-orm",
        "empty ORM path preserves the generated model texture");
    Expect(!applied->EmissiveTexture, "emissive remains explicitly cleared");
    Expect(Near(applied->Metallic, 0.75f), "scalar material overrides still apply");

    SceneData recaptured = CaptureScene(rebuilt, editorCamera, gameCamera);
    Expect(recaptured.Objects.size() == 1 && recaptured.Objects[0].Materials.size() == 1,
        "modified runtime material can be captured again");
    if (recaptured.Objects.empty() || recaptured.Objects[0].Materials.empty()) return EXIT_FAILURE;
    const SceneMaterialData& roundTrip = recaptured.Objects[0].Materials[0];
    Expect(roundTrip.AlbedoTexture == "assets/override.png" &&
        (roundTrip.ClearTextures & ClearAlbedoTexture) == 0,
        "file override survives recapture as a path");
    Expect((roundTrip.ClearTextures & ClearNormalTexture) != 0 && roundTrip.NormalTexture.empty(),
        "cleared normal survives recapture as a clear flag");
    Expect((roundTrip.ClearTextures & ClearOrmTexture) == 0,
        "inherited generated ORM does not turn into a clear after recapture");

    Scene second;
    Expect(ApplyScene(recaptured, second, editorCamera, gameCamera,
        resources, loader, materials, error), "second apply succeeds: " + error);
    if (!second.Objects.empty()) {
        const auto& secondMaterial = second.Objects[0]->GetModel()->Materials[0];
        Expect(secondMaterial->AlbedoTexture && secondMaterial->AlbedoSource ==
            assetRoot / "assets" / "override.png", "file override survives a second apply");
        Expect(!secondMaterial->NormalTexture, "normal clear survives a second apply");
        Expect(secondMaterial->OrmTexture && secondMaterial->OrmTexture->Name == "generated-orm",
            "generated ORM is reconstructed and inherited on a second apply");
    } else {
        Expect(false, "second apply creates an object");
    }

    Scene sentinel;
    sentinel.AddObject(std::make_shared<SceneObject>("sentinel", MakeImportedModel(resources)));
    SceneData invalid = recaptured;
    invalid.Objects[0].Name.clear();
    Expect(!ApplyScene(invalid, sentinel, editorCamera, gameCamera,
        resources, loader, materials, error) && !error.empty(),
        "invalid replacement scene reports an error");
    Expect(sentinel.Objects.size() == 1 && sentinel.Objects[0]->Name() == "sentinel",
        "failed apply leaves the current scene untouched");

    SceneData invalidPhysics = recaptured;
    invalidPhysics.Objects[0].Physics.Radius = 0.0f;
    Expect(!ApplyScene(invalidPhysics, sentinel, editorCamera, gameCamera,
        resources, loader, materials, error) && !error.empty(),
        "invalid physics replacement reports an error");
    Expect(sentinel.Objects.size() == 1 && sentinel.Objects[0]->Name() == "sentinel" &&
        !sentinel.Objects[0]->Physics.Enabled,
        "invalid physics leaves the current scene untouched");

    SetAssetRootOverride({});
    std::error_code ignored;
    std::filesystem::remove_all(assetRoot, ignored);
    if (failures == 0) std::cout << "All scene runtime tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
