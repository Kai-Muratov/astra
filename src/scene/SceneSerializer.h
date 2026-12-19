#pragma once

#include <filesystem>
#include <string>

#include "scene/SceneData.h"

namespace astra {

class SceneSerializer {
public:
    // Writes a temporary file and renames it over the destination so an
    // interrupted save cannot leave a half-written scene behind.
    static bool Save(const std::filesystem::path& path, const SceneData& scene,
        std::string& error);
    static bool Load(const std::filesystem::path& path, SceneData& scene,
        std::string& error);
};

} // namespace astra
