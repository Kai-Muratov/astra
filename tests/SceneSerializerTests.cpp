#include "scene/SceneSerializer.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

namespace {
int failures = 0;
void Expect(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}
bool Near(float a, float b) { return std::fabs(a - b) < 1.0e-5f; }
}

int main() {
    using namespace astra;
    const auto temporary = std::filesystem::temp_directory_path() /
        ("astra-scene-" + std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    const auto path = temporary / "nested" / "sample.astscene";

    SceneData source;
    source.ScriptPath = "scripts/game.lua";
    source.SkyboxPath = "assets/images/sky.png";
    source.SkyboxIntensity = 1.75f;
    source.SkyboxRotationDegrees = 42.0f;
    source.AmbientIntensity = 0.7f;
    source.Sun.Intensity = 4.5f;
    source.Sun.CastsShadow = false;
    source.PointLights.push_back({{1.0f, 2.0f, 3.0f}, {0.2f, 0.4f, 0.6f}, 9.0f, 12.0f});
    source.EditorCamera.Position = {4.0f, 5.0f, 6.0f};
    source.EditorCamera.Target = {1.0f, 2.0f, 3.0f};
    source.GameCamera.FieldOfViewDegrees = 72.0f;

    SceneObjectData object;
    object.Name = "hero";
    object.ModelPath = "assets/models/hero.fbx";
    object.Position = {1.0f, 2.0f, 3.0f};
    object.Rotation = Normalize({0.1f, 0.2f, 0.3f, 0.9f});
    object.Scale = {2.0f, 3.0f, 4.0f};
    object.Tint = {0.8f, 0.7f, 0.6f, 0.5f};
    object.Visible = false;
    object.CastsShadow = false;
    SceneMaterialData material;
    material.Name = "PBR";
    material.BaseColor = {0.1f, 0.2f, 0.3f, 0.4f};
    material.Metallic = 0.75f;
    material.Roughness = 0.25f;
    material.Emission = {1.0f, 0.5f, 0.25f};
    material.Mode = 2;
    material.ClearTextures = ClearNormalTexture | ClearEmissiveTexture;
    material.AlbedoTexture = "assets/images/albedo.png";
    material.OrmTexture = "assets/images/orm.png";
    object.Materials.push_back(material);
    source.Objects.push_back(object);

    std::string error;
    Expect(SceneSerializer::Save(path, source, error), "scene saves and creates parent directories");
    if (!error.empty()) std::cerr << error << '\n';
    SceneData loaded;
    Expect(SceneSerializer::Load(path, loaded, error), "scene loads: " + error);
    Expect(loaded.ScriptPath == source.ScriptPath && loaded.SkyboxPath == source.SkyboxPath,
        "script and skybox paths round-trip");
    Expect(Near(loaded.SkyboxIntensity, 1.75f) && Near(loaded.SkyboxRotationDegrees, 42.0f),
        "skybox settings round-trip");
    Expect(loaded.PointLights.size() == 1 && Near(loaded.PointLights[0].Range, 12.0f),
        "point lights round-trip");
    Expect(Near(loaded.EditorCamera.Position.x, 4.0f) && Near(loaded.GameCamera.FieldOfViewDegrees, 72.0f),
        "both cameras round-trip");
    Expect(loaded.Objects.size() == 1, "object count round-trips");
    if (!loaded.Objects.empty()) {
        const auto& result = loaded.Objects[0];
        Expect(result.Name == "hero" && result.ModelPath == object.ModelPath, "object identity and model path round-trip");
        Expect(Near(result.Position.y, 2.0f) && Near(result.Scale.z, 4.0f), "object transform round-trips");
        Expect(Near(result.Rotation.w, object.Rotation.w) && !result.Visible && !result.CastsShadow,
            "rotation and flags round-trip");
        Expect(result.Materials.size() == 1, "material overrides round-trip");
        if (!result.Materials.empty()) {
            Expect(Near(result.Materials[0].Metallic, 0.75f) && result.Materials[0].Mode == 2,
                "PBR factors and alpha mode round-trip");
            Expect(result.Materials[0].AlbedoTexture == material.AlbedoTexture,
                "material texture paths round-trip");
            Expect(result.Materials[0].ClearTextures == material.ClearTextures,
                "explicitly cleared texture slots round-trip independently of inherited maps");
        }
    }

    // Saving over an existing scene exercises atomic replacement.
    source.ScriptPath = "scripts/replaced.lua";
    Expect(SceneSerializer::Save(path, source, error) && SceneSerializer::Load(path, loaded, error) &&
        loaded.ScriptPath == "scripts/replaced.lua", "existing scene is replaced safely");

    const auto truncated = temporary / "truncated.astscene";
    std::filesystem::copy_file(path, truncated);
    std::filesystem::resize_file(truncated, 17);
    loaded.ScriptPath = "unchanged";
    Expect(!SceneSerializer::Load(truncated, loaded, error) && !error.empty() && loaded.ScriptPath == "unchanged",
        "truncated input fails without modifying the destination scene");

    const auto trailing = temporary / "trailing.astscene";
    std::filesystem::copy_file(path, trailing);
    std::ofstream(trailing, std::ios::binary | std::ios::app) << 'x';
    Expect(!SceneSerializer::Load(trailing, loaded, error), "trailing garbage is rejected");

    const auto invalid = temporary / "invalid.astscene";
    std::filesystem::copy_file(path, invalid);
    SceneData nonFinite = source;
    nonFinite.Sun.Intensity = std::numeric_limits<float>::quiet_NaN();
    Expect(!SceneSerializer::Save(invalid, nonFinite, error), "non-finite scene values are rejected on save");
    Expect(SceneSerializer::Load(invalid, loaded, error) && loaded.ScriptPath == source.ScriptPath,
        "failed save leaves the previous scene untouched");

    SceneData invalidFlags = source;
    invalidFlags.Objects[0].Materials[0].ClearTextures = 0x80u;
    Expect(!SceneSerializer::Save(invalid, invalidFlags, error),
        "unknown texture-clear flags are rejected on save");
    Expect(SceneSerializer::Load(invalid, loaded, error) && loaded.ScriptPath == source.ScriptPath,
        "invalid clear flags leave the previous scene untouched");

    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    if (failures == 0) std::cout << "All scene serializer tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
