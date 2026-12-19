#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "scene/SceneData.h"

namespace astra {

struct GameExportRequest {
    std::filesystem::path ExecutablePath;
    std::filesystem::path ProjectRoot;
    std::filesystem::path OutputDirectory;
    SceneData Scene;
};

struct GameExportResult {
    bool Success = false;
    std::string Error;
    std::vector<std::string> Files;
    std::vector<std::string> Warnings;
};

class GameExporter {
public:
    static GameExportResult Export(const GameExportRequest& request);
};

} // namespace astra
