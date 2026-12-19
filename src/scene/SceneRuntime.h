#pragma once

#include <filesystem>
#include <string>

#include "scene/Scene.h"
#include "scene/SceneData.h"

namespace astra {

class MaterialSystem;
class ResourceManager;

std::string ProjectRelativePath(const std::filesystem::path& path);
std::filesystem::path ResolveProjectPath(const std::filesystem::path& path);

SceneData CaptureScene(const Scene& scene, const Camera& editorCamera,
    const Camera& gameCamera);

// Builds a complete replacement off to the side and commits only on success.
bool ApplyScene(const SceneData& data, Scene& scene, Camera& editorCamera,
    Camera& gameCamera, ResourceManager& resources, ModelLoader& modelLoader,
    MaterialSystem& materials, std::string& error);

} // namespace astra
