#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "graphics/Texture.h"

namespace astra {

// Records loads and returns identifiable CPU textures for SceneRuntime tests.
class ResourceManager {
public:
    std::shared_ptr<Texture> MakeTexture(const std::string& name) {
        return std::make_shared<Texture>(name);
    }

    std::shared_ptr<Texture> LoadTexture(const std::filesystem::path& path, bool srgb) {
        Loads.push_back({path.lexically_normal().generic_string(), srgb});
        if (path.filename() == "missing.png") return nullptr;
        return MakeTexture(path.lexically_normal().generic_string());
    }

    std::vector<std::pair<std::string, bool>> Loads;
};

} // namespace astra
